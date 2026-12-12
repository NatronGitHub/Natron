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

#include "Global/Macros.h"

#include <atomic>
#include <chrono>
#include <functional>
#include <iostream>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QtGlobal>

#include "Engine/MemoryPressure.h"

NATRON_NAMESPACE_USING

// #2595: the node cache trims itself when the operating system says that memory is short (MemoryPressureMonitor),
// instead of emptying itself whenever the free RAM was below the "System RAM to keep free" preference. These tests
// drive the monitor with a fake source and their own clock, and check the level logic of each system's source.
namespace {
typedef MemoryPressureMonitor::Clock Clock;

// the level that the test sets
class FakeSource
    : public MemoryPressureSource
{
public:
    explicit FakeSource(std::shared_ptr<std::atomic<MemoryPressureLevelEnum> > level)
        : _level( std::move(level) )
    {
    }

    virtual MemoryPressureLevelEnum currentLevel() OVERRIDE FINAL
    {
        return *_level;
    }

    virtual const char* name() const OVERRIDE FINAL
    {
        return "test";
    }

private:
    const std::shared_ptr<std::atomic<MemoryPressureLevelEnum> > _level;
};

// a monitor on a fake source, which records the trims and the growth permissions
class MonitorTest
    : public testing::Test
{
protected:
    MonitorTest()
        : _level( std::make_shared<std::atomic<MemoryPressureLevelEnum> >(eMemoryPressureLevelNormal) )
        , _trims()
        , _growths(0)
        , _monitor( std::make_unique<FakeSource>(_level), [this](double keep) { _trims.push_back(keep); }, [this] { ++_growths; } )
    {
    }

    // a tick at t0 + seconds, at the given level
    void tickAt(double seconds,
                MemoryPressureLevelEnum level)
    {
        *_level = level;
        _monitor.tick( _t0 + std::chrono::duration_cast<Clock::duration>( std::chrono::duration<double>(seconds) ) );
    }

    std::shared_ptr<std::atomic<MemoryPressureLevelEnum> > _level;
    std::vector<double> _trims;
    int _growths;
    MemoryPressureMonitor _monitor;
    const Clock::time_point _t0 = Clock::now();
};
} // anonymous namespace

// No pressure, no trim: below its maximum size, the cache is never trimmed
TEST_F(MonitorTest, NormalPressureNeverTrims)
{
    for (int s = 0; s < 30; ++s) {
        tickAt(s, eMemoryPressureLevelNormal);
    }
    EXPECT_TRUE( _trims.empty() );
    EXPECT_EQ(0, _growths);
}

// Under a lasting warning, the cache is trimmed to 75 % once, then again only every kTrimInterval (5 s): in steps,
// never all at once
TEST_F(MonitorTest, WarnTrimsInStepsWithAnInterval)
{
    tickAt(0, eMemoryPressureLevelWarn);
    ASSERT_EQ( (std::size_t)1, _trims.size() );
    EXPECT_DOUBLE_EQ(MemoryPressureMonitor::kWarnKeep, _trims[0]);
    EXPECT_DOUBLE_EQ(0.75, MemoryPressureMonitor::kWarnKeep);
    for (int s = 1; s < 5; ++s) {
        tickAt(s, eMemoryPressureLevelWarn);
    }
    EXPECT_EQ( (std::size_t)1, _trims.size() ) << "trimmed again before the interval";
    tickAt(5, eMemoryPressureLevelWarn);
    ASSERT_EQ( (std::size_t)2, _trims.size() );
    EXPECT_DOUBLE_EQ(MemoryPressureMonitor::kWarnKeep, _trims[1]);
    tickAt(10, eMemoryPressureLevelWarn);
    EXPECT_EQ( (std::size_t)3, _trims.size() );
}

// A critical level trims to 25 %, at once after a warning trim, then waits for the interval like the warnings
TEST_F(MonitorTest, CriticalTrimsDeeperAndEscalatesAtOnce)
{
    tickAt(0, eMemoryPressureLevelWarn);
    tickAt(1, eMemoryPressureLevelCritical);
    ASSERT_EQ( (std::size_t)2, _trims.size() );
    EXPECT_DOUBLE_EQ(MemoryPressureMonitor::kCriticalKeep, _trims[1]);
    EXPECT_DOUBLE_EQ(0.25, MemoryPressureMonitor::kCriticalKeep);
    tickAt(2, eMemoryPressureLevelCritical);
    tickAt(3, eMemoryPressureLevelWarn);
    EXPECT_EQ( (std::size_t)2, _trims.size() );
    tickAt(6, eMemoryPressureLevelCritical);
    ASSERT_EQ( (std::size_t)3, _trims.size() );
    EXPECT_DOUBLE_EQ(MemoryPressureMonitor::kCriticalKeep, _trims[2]);
}

// After a trim, the cache may grow again only once the level is normal: not while it is steady (Windows: neither low
// nor high memory), and only once per trim
TEST_F(MonitorTest, GrowsBackOnlyWhenNormal)
{
    tickAt(0, eMemoryPressureLevelWarn);
    tickAt(1, eMemoryPressureLevelSteady);
    tickAt(2, eMemoryPressureLevelSteady);
    EXPECT_EQ(0, _growths);
    EXPECT_EQ( (std::size_t)1, _trims.size() );
    tickAt(3, eMemoryPressureLevelNormal);
    EXPECT_EQ(1, _growths);
    tickAt(4, eMemoryPressureLevelNormal);
    EXPECT_EQ(1, _growths);
    // a warning soon after: the interval since the last trim still holds
    tickAt(4.5, eMemoryPressureLevelWarn);
    EXPECT_EQ( (std::size_t)1, _trims.size() );
    tickAt(5, eMemoryPressureLevelWarn);
    EXPECT_EQ( (std::size_t)2, _trims.size() );
    tickAt(6, eMemoryPressureLevelNormal);
    EXPECT_EQ(2, _growths);
}

// The thread reads the source about once a second, and stops at once
TEST_F(MonitorTest, ThreadReactsAndStops)
{
    *_level = eMemoryPressureLevelWarn;
    std::atomic<int> trims(0);
    MemoryPressureMonitor monitor( std::make_unique<FakeSource>(_level), [&trims](double) { ++trims; }, [] {} );
    monitor.start();
    const Clock::time_point deadline = Clock::now() + std::chrono::seconds(5);
    while ( (trims == 0) && (Clock::now() < deadline) ) {
        std::this_thread::sleep_for( std::chrono::milliseconds(10) );
    }
    const Clock::time_point stopStart = Clock::now();
    monitor.stop();
    EXPECT_EQ(1, trims.load());
    EXPECT_LT( Clock::now() - stopStart, std::chrono::milliseconds(500) );
}

// setSource() swaps the source, and lifts the cap of the last trim: the tests make the monitor see no pressure whatever
// the machine's memory
TEST_F(MonitorTest, SetSourceReplacesTheSource)
{
    tickAt(0, eMemoryPressureLevelWarn);
    ASSERT_EQ( (std::size_t)1, _trims.size() );
    auto quiet = std::make_shared<std::atomic<MemoryPressureLevelEnum> >(eMemoryPressureLevelNormal);
    std::unique_ptr<MemoryPressureSource> previous = _monitor.setSource( std::make_unique<FakeSource>(quiet) );
    EXPECT_TRUE( bool(previous) );
    EXPECT_EQ(1, _growths) << "the cap of the trim stayed";
    tickAt(1, eMemoryPressureLevelCritical); // sets the old source's level only
    EXPECT_EQ( (std::size_t)1, _trims.size() );
    EXPECT_EQ(1, _growths);
}

// The fallback where the system gives no signal: warn at or below the RAM to keep free, steady up to 5 % of the RAM
// above it, normal above
TEST(MemoryPressure, FreeRAMSourceLevels)
{
    const U64 total = 1000;
    U64 freeRAM = 0;
    FreeRAMPressureSource source([&freeRAM] { return freeRAM; }, [] { return U64(100); }, total);

    freeRAM = 50;
    EXPECT_EQ( eMemoryPressureLevelWarn, source.currentLevel() );
    freeRAM = 100;
    EXPECT_EQ( eMemoryPressureLevelWarn, source.currentLevel() );
    freeRAM = 101;
    EXPECT_EQ( eMemoryPressureLevelSteady, source.currentLevel() );
    freeRAM = 150;
    EXPECT_EQ( eMemoryPressureLevelSteady, source.currentLevel() );
    freeRAM = 151;
    EXPECT_EQ( eMemoryPressureLevelNormal, source.currentLevel() );
}

// With the fallback, a cache that holds most of the RAM is trimmed in steps of 25 %, 5 s apart, until the free RAM is
// above the RAM to keep free; it was emptied at once before
TEST(MemoryPressure, FreeRAMFallbackTrimsInSteps)
{
    const U64 total = 1000;
    const U64 other = 200; // the RAM used by the system and the other programs
    double cacheSize = 700;
    std::vector<double> sizes;
    bool capped = false;
    const std::function<U64()> freeRAM = [&] { return total - other - U64(cacheSize); };
    const std::function<void(double)> trim = [&](double keep) {
        cacheSize *= keep;
        sizes.push_back(cacheSize);
        capped = true;
    };
    const std::function<void()> allowGrowth = [&] { capped = false; };
    MemoryPressureMonitor monitor( std::make_unique<FreeRAMPressureSource>(freeRAM, [] { return U64(300); }, total), trim, allowGrowth );
    const Clock::time_point t0 = Clock::now();
    for (int s = 0; s <= 30; ++s) {
        monitor.tick( t0 + std::chrono::seconds(s) );
    }
    // free RAM 100: trim to 525; free 275, still below 300: trim at 5 s to 393.75; free 407, above 300 + 50: normal
    ASSERT_EQ( (std::size_t)2, sizes.size() );
    EXPECT_DOUBLE_EQ(525., sizes[0]);
    EXPECT_DOUBLE_EQ(393.75, sizes[1]);
    EXPECT_FALSE(capped) << "free RAM above the RAM to keep free plus 5 %: the cache may grow again";
}

// Linux PSI: the 10 s averages of /proc/pressure/memory
TEST(MemoryPressure, ParsePSIMemoryLevel)
{
    EXPECT_EQ( eMemoryPressureLevelNormal,
               parsePSIMemoryLevel("some avg10=0.00 avg60=0.00 avg300=0.00 total=0\n"
                                   "full avg10=0.00 avg60=0.00 avg300=0.00 total=0\n") );
    EXPECT_EQ( eMemoryPressureLevelWarn,
               parsePSIMemoryLevel("some avg10=12.50 avg60=3.10 avg300=0.80 total=123456\n"
                                   "full avg10=1.20 avg60=0.40 avg300=0.10 total=23456\n") );
    EXPECT_EQ( eMemoryPressureLevelCritical,
               parsePSIMemoryLevel("some avg10=40.00 avg60=20.00 avg300=5.00 total=923456\n"
                                   "full avg10=9.00 avg60=4.00 avg300=1.00 total=523456\n") );
    // without a "full" line, the "some" line is enough
    EXPECT_EQ( eMemoryPressureLevelWarn, parsePSIMemoryLevel("some avg10=7.50 avg60=0.00 avg300=0.00 total=0\n") );
    EXPECT_FALSE( parsePSIMemoryLevel( std::string() ).has_value() );
    EXPECT_FALSE( parsePSIMemoryLevel("garbage\n").has_value() );
}

namespace {
// Drives a monitor for 90 s with the levels that a system signals (signalled(s) at second s) and the free RAM of the
// free-RAM rule (limit 100 of 1000, band up to 150), through NotifiedPressure; returns the trims and counts the growths
std::vector<double>
runSignalled(const std::function<MemoryPressureLevelEnum(int)>& signalled,
             bool trustNormal,
             U64 freeRAM,
             int* growths)
{
    std::shared_ptr<std::atomic<MemoryPressureLevelEnum> > level = std::make_shared<std::atomic<MemoryPressureLevelEnum> >(eMemoryPressureLevelNormal);
    FreeRAMPressureSource freeRAMRule([freeRAM] { return freeRAM; }, [] { return U64(100); }, 1000);
    const std::function<MemoryPressureLevelEnum()> freeRAMLevel = [&freeRAMRule] { return freeRAMRule.currentLevel(); };
    std::vector<double> trims;
    MemoryPressureMonitor monitor( std::make_unique<FakeSource>(level), [&trims](double keep) { trims.push_back(keep); }, [growths] { ++*growths; } );
    NotifiedPressure notified;
    const Clock::time_point t0 = Clock::now();
    for (int s = 0; s <= 90; ++s) {
        *level = notified.level(signalled(s), trustNormal, freeRAMLevel);
        monitor.tick( t0 + std::chrono::seconds(s) );
    }

    return trims;
}

// macOS: normal until 10 s, warn from 10 s, critical from 60 s, normal from 80 s
MemoryPressureLevelEnum
macOSNotifications(int s)
{
    return s >= 80 ? eMemoryPressureLevelNormal : s >= 60 ? eMemoryPressureLevelCritical : s >= 10 ? eMemoryPressureLevelWarn : eMemoryPressureLevelNormal;
}
} // anonymous namespace

// #2595: macOS stays at the warning level long after it notifies it (for hours, with much of the RAM available), and
// trimming every 5 s while it did emptied the cache. Each notification of a higher level trims once, then the
// free-RAM rule decides until macOS notifies the normal level
TEST(MemoryPressure, NotificationsTrimOnceThenTheFreeRAMRuleDecides)
{
    int growths = 0;
    // plenty of free RAM: the cache grows again after each trim
    std::vector<double> trims = runSignalled(macOSNotifications, true, 500, &growths);
    ASSERT_EQ( (std::size_t)2, trims.size() );
    EXPECT_DOUBLE_EQ(MemoryPressureMonitor::kWarnKeep, trims[0]);
    EXPECT_DOUBLE_EQ(MemoryPressureMonitor::kCriticalKeep, trims[1]);
    EXPECT_EQ(2, growths);

    // free RAM in the band above the limit: no growth until macOS notifies the normal level
    growths = 0;
    trims = runSignalled(macOSNotifications, true, 120, &growths);
    EXPECT_EQ( (std::size_t)2, trims.size() );
    EXPECT_EQ(1, growths);

    // free RAM under the limit: the free-RAM rule trims too, every 5 s
    growths = 0;
    trims = runSignalled(macOSNotifications, true, 50, &growths);
    EXPECT_LT( (std::size_t)2, trims.size() );
    EXPECT_EQ(1, growths);
}

// The level when Natron starts may come from long before (macOS often sits at warn): it doesn't trim, the free-RAM
// rule decides. And a level that goes down (critical to warn, the pressure easing) doesn't trim either
TEST(MemoryPressure, NotificationsTrimOnlyWhenTheLevelRises)
{
    int growths = 0;
    std::vector<double> trims = runSignalled([](int) { return eMemoryPressureLevelWarn; }, true, 500, &growths);
    EXPECT_TRUE( trims.empty() ) << "the starting level trimmed";

    trims = runSignalled([](int s) { return s >= 10 ? eMemoryPressureLevelWarn : eMemoryPressureLevelCritical; }, true, 500, &growths);
    EXPECT_TRUE( trims.empty() ) << "critical to warn trimmed";
}

// Windows: the low memory notification comes late (the system's threshold, tens of MB), so the free-RAM rule guards
// between its signals, and the end of the signal is not taken as plenty of memory (trustNormal false)
TEST(MemoryPressure, WindowsLowMemoryTrimsOnceAndTheFreeRAMRuleGuards)
{
    const auto lowMemory = [](int s) { return (s >= 10 && s < 40) ? eMemoryPressureLevelWarn : eMemoryPressureLevelNormal; };
    int growths = 0;
    std::vector<double> trims = runSignalled(lowMemory, false, 500, &growths);
    ASSERT_EQ( (std::size_t)1, trims.size() );
    EXPECT_EQ(1, growths);

    // little free RAM: the free-RAM rule keeps trimming, low memory signalled or not, and the cache doesn't grow back
    growths = 0;
    trims = runSignalled(lowMemory, false, 50, &growths);
    EXPECT_LE( (std::size_t)17, trims.size() ); // every 5 s over 90 s
    EXPECT_EQ(0, growths);
}

namespace {
// Linux PSI under a "some" stall from 10 s to 70 s, whose trigger fires every eventPeriod seconds, seen by polls a little
// more than a second apart (as the monitor's thread sees it), through psiTriggerLevel() with the given hold and
// NotifiedPressure, with plenty of free RAM; returns the number of trims
std::size_t
psiStallTrims(double eventPeriod,
              std::chrono::steady_clock::duration hold)
{
    typedef std::chrono::steady_clock SteadyClock;
    const SteadyClock::time_point t0 = SteadyClock::now();
    const auto at = [t0](double seconds) {
        return t0 + std::chrono::duration_cast<SteadyClock::duration>( std::chrono::duration<double>(seconds) );
    };
    FreeRAMPressureSource freeRAMRule([] { return U64(500); }, [] { return U64(100); }, 1000);
    const std::function<MemoryPressureLevelEnum()> freeRAMLevel = [&freeRAMRule] { return freeRAMRule.currentLevel(); };
    std::shared_ptr<std::atomic<MemoryPressureLevelEnum> > level = std::make_shared<std::atomic<MemoryPressureLevelEnum> >(eMemoryPressureLevelNormal);
    std::size_t trims = 0;
    MemoryPressureMonitor monitor( std::make_unique<FakeSource>(level), [&trims](double) { ++trims; }, [] {} );
    NotifiedPressure notified;
    std::optional<SteadyClock::time_point> lastSome;
    double nextEvent = 10.;
    for (int i = 0; i <= 90; ++i) {
        const double poll = i * 1.001;
        // the events fired since the previous poll
        while ( (nextEvent <= poll) && (nextEvent < 70.) ) {
            lastSome = at(poll);
            nextEvent += eventPeriod;
        }
        *level = notified.level(psiTriggerLevel(at(poll), lastSome, std::nullopt, hold), false, freeRAMLevel);
        monitor.tick( at(poll) );
    }

    return trims;
}
} // anonymous namespace

// #2595: Linux PSI triggers. Each trigger fires at most once per 2 s window, seen by a poll once a second: the level
// stays for a while after the last event of its kind (kPSITriggerHold). A "full" event used to hold the level at
// critical for as long as "some" events kept coming, and the cache was cut to 25 % every 5 s
TEST(MemoryPressure, PSITriggerLevelHoldsEachLevel)
{
    typedef std::chrono::steady_clock SteadyClock;
    const SteadyClock::time_point t0 = SteadyClock::now();
    const auto at = [t0](double seconds) {
        return t0 + std::chrono::duration_cast<SteadyClock::duration>( std::chrono::duration<double>(seconds) );
    };
    const std::chrono::seconds hold(2);
    const std::optional<SteadyClock::time_point> never;

    EXPECT_EQ( eMemoryPressureLevelNormal, psiTriggerLevel(at(10.), never, never, hold) );
    EXPECT_EQ( eMemoryPressureLevelWarn, psiTriggerLevel(at(1.5), at(0.), never, hold) );
    EXPECT_EQ( eMemoryPressureLevelNormal, psiTriggerLevel(at(2.), at(0.), never, hold) );
    EXPECT_EQ( eMemoryPressureLevelCritical, psiTriggerLevel(at(1.), at(1.), at(0.), hold) );
    // full at 0, then some at 1.1, 3.1, 5.1: warn once the full event is older than the hold
    for (double some : {1.1, 3.1, 5.1}) {
        EXPECT_EQ( eMemoryPressureLevelWarn, psiTriggerLevel(at(some + 1.), at(some), at(0.), hold) ) << "at " << some + 1. << " s";
    }
}

// #2595: a lasting stall (an event every 2 s or a little more, for a minute) trims once, then the free-RAM rule decides.
// With a hold of one trigger window (2 s), polls 3 s apart between two events saw normal for one poll, and the next
// event trimmed again (up to every 5 s)
TEST(MemoryPressure, PSIStallTrimsOnce)
{
    for (double period : {2.0, 2.2, 2.5}) {
        EXPECT_EQ( (std::size_t)1, psiStallTrims(period, kPSITriggerHold) ) << "events every " << period << " s";
    }
    EXPECT_LT( (std::size_t)1, psiStallTrims( 2.2, std::chrono::seconds(2) ) ) << "the hold of one window did not trim again";
}


// The source of this system gives a level without waiting, whatever it is
TEST(MemoryPressure, SystemSourceGivesALevel)
{
    std::unique_ptr<MemoryPressureSource> source = createSystemMemoryPressureSource([] { return U64(0); });
    ASSERT_TRUE( bool(source) );
    const Clock::time_point start = Clock::now();
    const MemoryPressureLevelEnum level = source->currentLevel();
    EXPECT_LT( Clock::now() - start, std::chrono::milliseconds(500) );
    EXPECT_GE( (int)level, (int)eMemoryPressureLevelNormal );
    EXPECT_LE( (int)level, (int)eMemoryPressureLevelCritical );
    // which source this system gave (the CI logs say which path ran: macOS notifications, PSI triggers or averages,
    // Windows notifications, the free-RAM rule)
    RecordProperty( "source", source->name() );
    std::cout << "memory pressure source: " << source->name() << std::endl;
}

// The render soak test forces the free-RAM rule (NATRON_MEMORY_PRESSURE_SOURCE=freeram) to stress the evictions with a
// "System RAM to keep free" setting on every system
TEST(MemoryPressure, TheEnvironmentCanForceTheFreeRAMRule)
{
    const QByteArray previous = qgetenv("NATRON_MEMORY_PRESSURE_SOURCE");
    qputenv("NATRON_MEMORY_PRESSURE_SOURCE", "freeram");
    std::unique_ptr<MemoryPressureSource> source = createSystemMemoryPressureSource([] { return U64(0); });
    if ( previous.isNull() ) {
        qunsetenv("NATRON_MEMORY_PRESSURE_SOURCE");
    } else {
        qputenv("NATRON_MEMORY_PRESSURE_SOURCE", previous);
    }
    ASSERT_TRUE( bool(source) );
    EXPECT_TRUE( dynamic_cast<FreeRAMPressureSource*>( source.get() ) != NULL );
}
