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

#ifndef Engine_MemoryPressure_h
#define Engine_MemoryPressure_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include <chrono>
#include <condition_variable>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <thread>

#include "Global/GlobalDefines.h"

NATRON_NAMESPACE_ENTER

// How short of memory the system is, as the operating system tells it
enum MemoryPressureLevelEnum
{
    eMemoryPressureLevelNormal = 0, // no pressure: the node cache may grow up to its maximum size
    eMemoryPressureLevelSteady, // no trim, and the node cache doesn't grow back (the free-RAM rule's 5 % band)
    eMemoryPressureLevelWarn, // macOS warning, Linux PSI "some" stall, Windows low memory, free RAM below the limit
    eMemoryPressureLevelCritical // macOS critical, Linux PSI "full" stall
};

// Where the monitor reads the pressure: one source per operating system (createSystemMemoryPressureSource()), a fake
// one in the tests
class MemoryPressureSource
{
public:
    MemoryPressureSource() = default;
    MemoryPressureSource(const MemoryPressureSource&) = delete;
    MemoryPressureSource& operator=(const MemoryPressureSource&) = delete;
    virtual ~MemoryPressureSource() = default;

    // the pressure now, without waiting; called about once a second by the monitor's thread
    virtual MemoryPressureLevelEnum currentLevel() = 0;

    // what the source reads, for the logs
    virtual const char* name() const = 0;
};

// The free-RAM rule: the fallback where the system gives no signal (BSD, Linux without PSI), and between the system's
// signals elsewhere (NotifiedPressure). Warn while the free RAM is at most the "System RAM to keep free" preference,
// steady up to 5 % of the RAM above it (so that a trim doesn't let the cache grow back at once), normal above
class FreeRAMPressureSource
    : public MemoryPressureSource
{
public:
    // freeRAM and ramToKeepFree are in bytes, read at each call
    FreeRAMPressureSource(std::function<U64()> freeRAM,
                          std::function<U64()> ramToKeepFree,
                          U64 totalRAM);

    virtual MemoryPressureLevelEnum currentLevel() OVERRIDE FINAL;

    virtual const char* name() const OVERRIDE FINAL
    {
        return "free RAM";
    }

private:
    const std::function<U64()> _freeRAM;
    const std::function<U64()> _ramToKeepFree;
    const U64 _totalRAM;
};

// The source of this system: the macOS memory pressure notifications (a DISPATCH_SOURCE_TYPE_MEMORYPRESSURE dispatch
// source), Linux PSI (/proc/pressure/memory triggers, else its 10 s averages), the Windows low memory notification,
// each with the free-RAM rule between its signals (NotifiedPressure); the free-RAM rule alone elsewhere, or when the
// environment variable NATRON_MEMORY_PRESSURE_SOURCE is "freeram" (the render soak test uses it to stress the evictions)
std::unique_ptr<MemoryPressureSource> createSystemMemoryPressureSource(std::function<U64()> ramToKeepFree);

// The level of a source that the system signals (macOS notifications, Windows low memory, Linux PSI). The systems
// keep signalling a warning long after the memory became short (macOS stays at warn for hours, with much of the RAM
// available), so each rise of the signalled level to warn or critical trims once, and the free-RAM rule decides the
// rest of the time: the cache grows again while the "System RAM to keep free" preference is respected (plus the 5 %
// band), and is trimmed again when the free RAM goes under it. Where the system also tells that memory is plenty
// (trustNormal: macOS), a signalled normal level is normal. The first level read is only the starting point: it may
// come from before Natron started, and it doesn't trim.
class NotifiedPressure
{
public:
    MemoryPressureLevelEnum level(MemoryPressureLevelEnum signalled,
                                  bool trustNormal,
                                  const std::function<MemoryPressureLevelEnum()>& freeRAMLevel);

private:
    std::optional<MemoryPressureLevelEnum> _last; // the level signalled at the previous call
};

// The level of the Linux PSI triggers: critical while the "full" trigger fired less than hold ago, warn while the
// "some" trigger did, normal otherwise
MemoryPressureLevelEnum psiTriggerLevel(std::chrono::steady_clock::time_point now,
                                        const std::optional<std::chrono::steady_clock::time_point>& lastSome,
                                        const std::optional<std::chrono::steady_clock::time_point>& lastFull,
                                        std::chrono::steady_clock::duration hold);

// How long the PSI source holds a level after its trigger fired: two trigger windows (2 s). A trigger fires at most
// once per window, every 2 s or a little more while a stall lasts, and the monitor sees it at its next poll, a second
// apart: with a hold of one window, the level fell to normal between two events, and each event was a new rise that
// trimmed again
constexpr std::chrono::seconds kPSITriggerHold{4};

// The level from the text of Linux's /proc/pressure/memory, from its 10 s averages ("some avg10=..." and
// "full avg10=..."): critical when the tasks were all stalled ("full") 7.5 % of the time or more, warn when some were,
// normal otherwise; none if the text has no "some" line
std::optional<MemoryPressureLevelEnum> parsePSIMemoryLevel(const std::string& procPressureMemory);

// Reads the pressure about once a second and trims the in-memory node cache when the system is short of memory:
// - warn: to kWarnKeep of its size, critical: to kCriticalKeep;
// - at most one trim every kTrimInterval, except a critical trim right after a warn trim;
// - after a trim, the cache keeps its trimmed size (trim() caps it) until the level is normal again (allowGrowth()).
// The maximum size of the cache (the "Maximum amount of RAM memory used for caching" preference) is the only other
// limit.
class MemoryPressureMonitor
{
public:
    typedef std::chrono::steady_clock Clock;

    static constexpr double kWarnKeep = 0.75;
    static constexpr double kCriticalKeep = 0.25;
    static constexpr std::chrono::seconds kTrimInterval{5};
    static constexpr std::chrono::milliseconds kPollPeriod{1000};

    // trim(keepFraction): trim the cache to that part of its size and cap it there; allowGrowth(): remove the cap
    MemoryPressureMonitor(std::unique_ptr<MemoryPressureSource> source,
                          std::function<void(double keepFraction)> trim,
                          std::function<void()> allowGrowth);

    MemoryPressureMonitor(const MemoryPressureMonitor&) = delete;
    MemoryPressureMonitor& operator=(const MemoryPressureMonitor&) = delete;

    // stops the thread
    ~MemoryPressureMonitor();

    // starts the thread, which calls tick() every kPollPeriod
    void start();

    void stop();

    // reads the source once and reacts, as if at the time now (the tests give their own times)
    void tick(Clock::time_point now);

    // replaces the source (the tests use a fake one) and returns the previous one; the cache may grow again, and the
    // next trim doesn't wait for an interval
    std::unique_ptr<MemoryPressureSource> setSource(std::unique_ptr<MemoryPressureSource> source);

private:
    void run();

    std::mutex _mutex; // protects all below, and the calls of tick()
    std::unique_ptr<MemoryPressureSource> _source;
    const std::function<void(double)> _trim;
    const std::function<void()> _allowGrowth;
    std::optional<Clock::time_point> _lastTrim;
    MemoryPressureLevelEnum _lastTrimLevel = eMemoryPressureLevelNormal;
    bool _capped = false;

    std::mutex _threadMutex; // protects _stopRequested and the thread
    std::condition_variable _stopCondition;
    bool _stopRequested = false;
    std::thread _thread;
};

NATRON_NAMESPACE_EXIT

#endif // ifndef Engine_MemoryPressure_h
