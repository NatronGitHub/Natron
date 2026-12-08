/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Engine/MemoryPressure.h"

#include <cstdlib>
#include <cstring>
#include <sstream>
#include <utility>

#if defined(__APPLE__)
#include <atomic>
#include <dispatch/dispatch.h>
#include <sys/sysctl.h>
#elif defined(__linux__)
#include <fstream>
#include <iterator>
#include <fcntl.h>
#include <poll.h>
#include <unistd.h>
#endif

#include "Engine/MemoryInfo.h"

NATRON_NAMESPACE_ENTER

FreeRAMPressureSource::FreeRAMPressureSource(std::function<U64()> freeRAM,
                                             std::function<U64()> ramToKeepFree,
                                             U64 totalRAM)
    : _freeRAM( std::move(freeRAM) )
    , _ramToKeepFree( std::move(ramToKeepFree) )
    , _totalRAM(totalRAM)
{
}

MemoryPressureLevelEnum
FreeRAMPressureSource::currentLevel()
{
    const U64 freeRAM = _freeRAM();
    const U64 toKeepFree = _ramToKeepFree();

    if (freeRAM <= toKeepFree) {
        return eMemoryPressureLevelWarn;
    }
    if (freeRAM <= toKeepFree + _totalRAM / 20) {
        return eMemoryPressureLevelSteady;
    }

    return eMemoryPressureLevelNormal;
}

std::optional<MemoryPressureLevelEnum>
parsePSIMemoryLevel(const std::string& procPressureMemory)
{
    // lines like "some avg10=0.00 avg60=0.00 avg300=0.00 total=0" (the kernel's psi_show(), percentages)
    const double kStalledPercent = 7.5;
    std::optional<double> some, full;
    std::istringstream lines(procPressureMemory);
    std::string line;

    while ( std::getline(lines, line) ) {
        std::istringstream fields(line);
        std::string kind, avg10;
        if ( !(fields >> kind >> avg10) || (avg10.compare(0, 6, "avg10=") != 0) ) {
            continue;
        }
        std::istringstream value( avg10.substr(6) );
        double percent = 0.;
        if ( !(value >> percent) ) {
            continue;
        }
        if (kind == "some") {
            some = percent;
        } else if (kind == "full") {
            full = percent;
        }
    }
    if (!some) {
        return std::nullopt;
    }
    if (full && *full >= kStalledPercent) {
        return eMemoryPressureLevelCritical;
    }

    return *some >= kStalledPercent ? eMemoryPressureLevelWarn : eMemoryPressureLevelNormal;
}

MemoryPressureLevelEnum
NotifiedPressure::level(MemoryPressureLevelEnum signalled,
                        bool trustNormal,
                        const std::function<MemoryPressureLevelEnum()>& freeRAMLevel)
{
    const bool rise = _last && (signalled >= eMemoryPressureLevelWarn) && (signalled > *_last);

    _last = signalled;
    if (rise) {
        return signalled;
    }
    if ( trustNormal && (signalled == eMemoryPressureLevelNormal) ) {
        return eMemoryPressureLevelNormal;
    }

    return freeRAMLevel();
}

MemoryPressureLevelEnum
psiTriggerLevel(std::chrono::steady_clock::time_point now,
                const std::optional<std::chrono::steady_clock::time_point>& lastSome,
                const std::optional<std::chrono::steady_clock::time_point>& lastFull,
                std::chrono::steady_clock::duration hold)
{
    if ( lastFull && (now - *lastFull < hold) ) {
        return eMemoryPressureLevelCritical;
    }
    if ( lastSome && (now - *lastSome < hold) ) {
        return eMemoryPressureLevelWarn;
    }

    return eMemoryPressureLevelNormal;
}

namespace {
// a source whose levels come from the system's signals, with the free-RAM rule between them (NotifiedPressure)
class SignalledPressureSource
    : public MemoryPressureSource
{
public:
    explicit SignalledPressureSource(std::unique_ptr<MemoryPressureSource> freeRAM)
        : _freeRAM( std::move(freeRAM) )
    {
    }

protected:
    MemoryPressureLevelEnum levelFromSignal(MemoryPressureLevelEnum signalled,
                                            bool trustNormal)
    {
        return _notified.level( signalled, trustNormal, [this] { return _freeRAM->currentLevel(); } );
    }

private:
    const std::unique_ptr<MemoryPressureSource> _freeRAM;
    NotifiedPressure _notified;
};

#if defined(__APPLE__)
// The memory pressure notifications of the system (DISPATCH_SOURCE_TYPE_MEMORYPRESSURE, the ones that
// `memory_pressure` reports), whose last level the monitor reads once a second. It starts from
// kern.memorystatus_vm_pressure_level, which has the same values (DISPATCH_MEMORYPRESSURE_*)
class MacOSPressureSource
    : public SignalledPressureSource
{
    struct State
    {
        dispatch_source_t source;
        std::atomic<unsigned long> level{DISPATCH_MEMORYPRESSURE_NORMAL};
    };

public:
    // none if the system gives no notifications
    static std::unique_ptr<MemoryPressureSource> create(std::unique_ptr<MemoryPressureSource> freeRAM)
    {
        dispatch_source_t source = dispatch_source_create( DISPATCH_SOURCE_TYPE_MEMORYPRESSURE, 0,
                                                           DISPATCH_MEMORYPRESSURE_NORMAL | DISPATCH_MEMORYPRESSURE_WARN | DISPATCH_MEMORYPRESSURE_CRITICAL,
                                                           dispatch_get_global_queue(QOS_CLASS_UTILITY, 0) );
        if (!source) {
            return std::unique_ptr<MemoryPressureSource>();
        }
        State* state = new State;
        state->source = source;
        int level = 0;
        std::size_t size = sizeof(level);
        if ( (sysctlbyname("kern.memorystatus_vm_pressure_level", &level, &size, NULL, 0) == 0) && (size == sizeof(level)) ) {
            state->level = (unsigned long)level;
        }
        dispatch_set_context(source, state);
        // the finalizer runs once the source is released and its handler is done
        dispatch_set_finalizer_f( source, [](void* context) { delete static_cast<State*>(context); } );
        dispatch_source_set_event_handler_f( source, [](void* context) {
            State* s = static_cast<State*>(context);
            s->level = dispatch_source_get_data(s->source);
        } );
        dispatch_resume(source);

        return std::unique_ptr<MemoryPressureSource>( new MacOSPressureSource( source, state, std::move(freeRAM) ) );
    }

    virtual ~MacOSPressureSource() OVERRIDE
    {
        dispatch_source_cancel(_source);
        dispatch_release(_source);
    }

    virtual const char* name() const OVERRIDE FINAL
    {
        return "macOS memory pressure notifications";
    }

    virtual MemoryPressureLevelEnum currentLevel() OVERRIDE FINAL
    {
        const unsigned long level = _state->level;
        MemoryPressureLevelEnum signalled = eMemoryPressureLevelNormal;
        if (level & DISPATCH_MEMORYPRESSURE_CRITICAL) {
            signalled = eMemoryPressureLevelCritical;
        } else if (level & DISPATCH_MEMORYPRESSURE_WARN) {
            signalled = eMemoryPressureLevelWarn;
        }

        return levelFromSignal(signalled, true);
    }

private:
    MacOSPressureSource(dispatch_source_t source,
                        State* state,
                        std::unique_ptr<MemoryPressureSource> freeRAM)
        : SignalledPressureSource( std::move(freeRAM) )
        , _source(source)
        , _state(state)
    {
    }

    dispatch_source_t _source;
    State* _state; // owned by _source
};

#elif defined(__linux__)
const char kPSIMemory[] = "/proc/pressure/memory";
// a stall of 150 ms in a window of 2 s (7.5 %): a process without CAP_SYS_RESOURCE may only use windows that are
// multiples of 2 s, since Linux 6.5 (before, it can't create triggers and reads the averages instead)
const char kPSISomeTrigger[] = "some 150000 2000000";
const char kPSIFullTrigger[] = "full 150000 2000000";

// a file descriptor whose poll() reports POLLPRI when the trigger fires, or -1
int
openPSITrigger(const char* trigger)
{
    const int fd = ::open(kPSIMemory, O_RDWR | O_NONBLOCK | O_CLOEXEC);

    if (fd < 0) {
        return -1;
    }
    if (::write( fd, trigger, std::strlen(trigger) + 1 ) < 0) {
        ::close(fd);

        return -1;
    }

    return fd;
}

std::optional<MemoryPressureLevelEnum>
readPSIAverages()
{
    std::ifstream file(kPSIMemory);
    const std::string text( (std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>() );

    return parsePSIMemoryLevel(text);
}

// PSI triggers (psiTriggerLevel())
class PSITriggerSource
    : public SignalledPressureSource
{
public:
    PSITriggerSource(int someFd,
                     int fullFd,
                     std::unique_ptr<MemoryPressureSource> freeRAM)
        : SignalledPressureSource( std::move(freeRAM) )
        , _someFd(someFd)
        , _fullFd(fullFd)
    {
    }

    virtual ~PSITriggerSource() OVERRIDE
    {
        ::close(_someFd);
        ::close(_fullFd);
    }

    virtual const char* name() const OVERRIDE FINAL
    {
        return "Linux PSI triggers";
    }

    virtual MemoryPressureLevelEnum currentLevel() OVERRIDE FINAL
    {
        const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
        struct pollfd fds[2] = {
            { _fullFd, POLLPRI, 0 }, { _someFd, POLLPRI, 0 }
        };

        if (::poll(fds, 2, 0) > 0) {
            if (fds[0].revents & POLLPRI) {
                _lastFull = now;
            }
            if (fds[1].revents & POLLPRI) {
                _lastSome = now;
            }
        }

        return levelFromSignal(psiTriggerLevel(now, _lastSome, _lastFull, kPSITriggerHold), false);
    }

private:
    const int _someFd;
    const int _fullFd;
    std::optional<std::chrono::steady_clock::time_point> _lastSome, _lastFull;
};

// the 10 s averages of PSI, where triggers can't be created
class PSIAverageSource
    : public SignalledPressureSource
{
public:
    using SignalledPressureSource::SignalledPressureSource;

    virtual const char* name() const OVERRIDE FINAL
    {
        return "Linux PSI averages";
    }

    virtual MemoryPressureLevelEnum currentLevel() OVERRIDE FINAL
    {
        return levelFromSignal(readPSIAverages().value_or(eMemoryPressureLevelNormal), false);
    }
};

#elif defined(_WIN32)
// Windows: LowMemoryResourceNotification, signaled while the memory is low (the system's threshold, tens of MB: the
// free-RAM rule guards the rest of the time)
class WindowsPressureSource
    : public SignalledPressureSource
{
public:
    WindowsPressureSource(HANDLE low,
                          std::unique_ptr<MemoryPressureSource> freeRAM)
        : SignalledPressureSource( std::move(freeRAM) )
        , _low(low)
    {
    }

    virtual ~WindowsPressureSource() OVERRIDE
    {
        CloseHandle(_low);
    }

    virtual const char* name() const OVERRIDE FINAL
    {
        return "Windows low memory notification";
    }

    virtual MemoryPressureLevelEnum currentLevel() OVERRIDE FINAL
    {
        BOOL state = FALSE;
        const bool low = QueryMemoryResourceNotification(_low, &state) && state;

        return levelFromSignal(low ? eMemoryPressureLevelWarn : eMemoryPressureLevelNormal, false);
    }

private:
    const HANDLE _low;
};
#endif // if defined(__APPLE__)

// the free-RAM rule, on the free RAM of this computer
std::unique_ptr<MemoryPressureSource>
createFreeRAMPressureSource(std::function<U64()> ramToKeepFree)
{
    return std::make_unique<FreeRAMPressureSource>( [] { return U64( getAmountFreePhysicalRAM() ); },
                                                    std::move(ramToKeepFree), getSystemTotalRAM() );
}
} // anon namespace

std::unique_ptr<MemoryPressureSource>
createSystemMemoryPressureSource(std::function<U64()> ramToKeepFree)
{
    const char* forced = std::getenv("NATRON_MEMORY_PRESSURE_SOURCE");
    if ( forced && (std::strcmp(forced, "freeram") == 0) ) {
        return createFreeRAMPressureSource( std::move(ramToKeepFree) );
    }
#if defined(__APPLE__)
    if ( std::unique_ptr<MemoryPressureSource> source = MacOSPressureSource::create( createFreeRAMPressureSource(ramToKeepFree) ) ) {
        return source;
    }
#elif defined(__linux__)
    const int someFd = openPSITrigger(kPSISomeTrigger);
    const int fullFd = someFd < 0 ? -1 : openPSITrigger(kPSIFullTrigger);
    if (fullFd >= 0) {
        return std::make_unique<PSITriggerSource>( someFd, fullFd, createFreeRAMPressureSource(ramToKeepFree) );
    }
    if (someFd >= 0) {
        ::close(someFd);
    }
    // PSI is absent (before Linux 4.20, or disabled: psi=0, the default of the RHEL and Rocky kernels) when the file
    // can't be read
    if ( readPSIAverages() ) {
        return std::make_unique<PSIAverageSource>( createFreeRAMPressureSource(ramToKeepFree) );
    }
#elif defined(_WIN32)
    if ( const HANDLE low = CreateMemoryResourceNotification(LowMemoryResourceNotification) ) {
        return std::make_unique<WindowsPressureSource>( low, createFreeRAMPressureSource(ramToKeepFree) );
    }
#endif

    return createFreeRAMPressureSource( std::move(ramToKeepFree) );
}

MemoryPressureMonitor::MemoryPressureMonitor(std::unique_ptr<MemoryPressureSource> source,
                                             std::function<void(double keepFraction)> trim,
                                             std::function<void()> allowGrowth)
    : _source( std::move(source) )
    , _trim( std::move(trim) )
    , _allowGrowth( std::move(allowGrowth) )
{
}

MemoryPressureMonitor::~MemoryPressureMonitor()
{
    stop();
}

void
MemoryPressureMonitor::start()
{
    std::lock_guard<std::mutex> lock(_threadMutex);

    if ( _thread.joinable() ) {
        return;
    }
    _stopRequested = false;
    _thread = std::thread(&MemoryPressureMonitor::run, this);
}

void
MemoryPressureMonitor::stop()
{
    std::thread thread;
    {
        std::lock_guard<std::mutex> lock(_threadMutex);
        _stopRequested = true;
        thread = std::move(_thread);
    }
    _stopCondition.notify_all();
    if ( thread.joinable() ) {
        thread.join();
    }
}

void
MemoryPressureMonitor::run()
{
    std::unique_lock<std::mutex> lock(_threadMutex);

    while (!_stopRequested) {
        lock.unlock();
        tick( Clock::now() );
        lock.lock();
        _stopCondition.wait_for(lock, kPollPeriod, [this] { return _stopRequested; });
    }
}

void
MemoryPressureMonitor::tick(Clock::time_point now)
{
    std::lock_guard<std::mutex> lock(_mutex);

    if (!_source) {
        return;
    }
    const MemoryPressureLevelEnum level = _source->currentLevel();
    switch (level) {
    case eMemoryPressureLevelNormal:
        if (_capped) {
            _capped = false;
            _allowGrowth();
        }
        break;
    case eMemoryPressureLevelSteady:
        break;
    case eMemoryPressureLevelWarn:
    case eMemoryPressureLevelCritical: {
        const bool escalation = (level == eMemoryPressureLevelCritical) && (_lastTrimLevel != eMemoryPressureLevelCritical);
        if ( _lastTrim && (now - *_lastTrim < kTrimInterval) && !escalation ) {
            break;
        }
        _trim(level == eMemoryPressureLevelCritical ? kCriticalKeep : kWarnKeep);
        _lastTrim = now;
        _lastTrimLevel = level;
        _capped = true;
        break;
    }
    }
}

std::unique_ptr<MemoryPressureSource>
MemoryPressureMonitor::setSource(std::unique_ptr<MemoryPressureSource> source)
{
    std::lock_guard<std::mutex> lock(_mutex);

    std::swap(_source, source);
    // the new source starts afresh: no cap, no interval since the last trim
    if (_capped) {
        _capped = false;
        _allowGrowth();
    }
    _lastTrim.reset();
    _lastTrimLevel = eMemoryPressureLevelNormal;

    return source;
}

NATRON_NAMESPACE_EXIT
