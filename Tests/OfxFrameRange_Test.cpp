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

// The frame range of an OFX effect that the host asks for before the plug-in instance is initialized (#2439):
// OfxEffectInstance::getFrameRange() returned without setting its outputs, and getFrameRange_public() cached
// whatever they held, which later calls with the same hash returned. The plug-in
// (Tests/OfxTestPlugin/NatronTestPluginFrameRange.cpp) reads its Output clip's frame range in
// kOfxActionCreateInstance: it gets the default frame range of an effect without inputs, not unset values; once
// created, the frame range is its time domain.
//
// The default frame range of Natron's built-in nodes (EffectInstance::getFrameRange()) is the union of all their
// connected inputs: a JoinViews whose input 0 is not connected gets the range of its input 1 (it was infinite).
//
// The default time domain of an OFX effect (#3010): an effect that doesn't trap kOfxImageEffectActionGetTimeDomain
// gets "the union of all the frame ranges of the non optional input clips, infinite if there are no non optional
// input clips" (ofxImageEffect.h), whatever the order of the inputs. The effects are net.natron.test.Masked (General
// context: Source, optional Mask) and net.natron.test.ComponentsTransition (Transition context, where the action is
// never called: SourceFrom and SourceTo, optional Extra); their inputs are net.natron.test.FrameRange (10..20),
// net.natron.test.FrameRange30to40 and net.natron.test.AlphaGenerator (infinite: a generator without a time domain).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <limits>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

#define kNatronTestPluginFrameRange "net.natron.test.FrameRange"
#define kNatronTestPluginFrameRange30to40 "net.natron.test.FrameRange30to40"
#define kNatronTestPluginInfinite "net.natron.test.AlphaGenerator"
#define kNatronTestPluginMasked "net.natron.test.Masked"
#define kNatronTestPluginTransition "net.natron.test.ComponentsTransition"

NATRON_NAMESPACE_USING

TEST(OfxFrameRange, NotCachedBeforeInitialization)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginFrameRange }) ) {
        return;
    }
    const int reads = NatronTestPlugin::counter("FrameRange.readInCreate");
    const int defaults = NatronTestPlugin::counter("FrameRange.defaultInCreate");
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginFrameRange);
    ASSERT_TRUE( bool(node) );
    ASSERT_EQ( reads + 1, NatronTestPlugin::counter("FrameRange.readInCreate") );
    EXPECT_EQ( defaults + 1, NatronTestPlugin::counter("FrameRange.defaultInCreate") );

    EffectInstancePtr effect = node->getEffectInstance();
    double first = 0., last = 0.;
    effect->getFrameRange_public(effect->getRenderHash(), &first, &last);
    EXPECT_EQ(10., first);
    EXPECT_EQ(20., last);
}

namespace {
constexpr double kInfiniteFirst = std::numeric_limits<int>::min();
constexpr double kInfiniteLast = std::numeric_limits<int>::max();

// the frame range of node: first, last
std::pair<double, double>
frameRange(const NodePtr& node)
{
    EffectInstancePtr effect = node->getEffectInstance();
    std::pair<double, double> range(0., 0.);

    effect->getFrameRange_public(effect->getRenderHash(), &range.first, &range.second);

    return range;
}
} // anonymous namespace

TEST(OfxFrameRange, DefaultTimeDomainCountsOnlyNonOptionalInputs)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginMasked, kNatronTestPluginTransition, kNatronTestPluginFrameRange,
                                                 kNatronTestPluginFrameRange30to40, kNatronTestPluginInfinite }) ) {
        return;
    }
    const char* const k10to20 = kNatronTestPluginFrameRange;
    const char* const k30to40 = kNatronTestPluginFrameRange30to40;
    const char* const kInfinite = kNatronTestPluginInfinite;
    const char* const kMasked = kNatronTestPluginMasked;
    const char* const kTransition = kNatronTestPluginTransition;
    using Input = std::pair<const char*, const char*>; // input label, plug-in connected to it
    struct Case
    {
        const char* name;
        const char* effect;
        std::vector<Input> inputs;
        double first, last; // the expected frame range
    };
    const Case cases[] = {
        { "no input", kMasked, {}, kInfiniteFirst, kInfiniteLast },
        { "only the optional Mask", kMasked, { { "Mask", k30to40 } }, kInfiniteFirst, kInfiniteLast },
        { "the Source", kMasked, { { "Source", k10to20 } }, 10., 20. },
        { "the Source and the Mask", kMasked, { { "Source", k10to20 }, { "Mask", k30to40 } }, 10., 20. },
        { "two finite inputs", kTransition, { { "SourceFrom", k10to20 }, { "SourceTo", k30to40 } }, 10., 40. },
        { "finite, then infinite", kTransition, { { "SourceFrom", k10to20 }, { "SourceTo", kInfinite } }, kInfiniteFirst, kInfiniteLast },
        { "infinite, then finite", kTransition, { { "SourceFrom", kInfinite }, { "SourceTo", k10to20 } }, kInfiniteFirst, kInfiniteLast },
    };
    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        NatronTest::NodeScope nodes;
        NodePtr node = nodes.create(c.effect);
        ASSERT_TRUE( bool(node) );
        for (const Input& input : c.inputs) {
            const int inputNb = node->getInputNumberFromLabel(input.first);
            ASSERT_GE(inputNb, 0) << input.first;
            NodePtr upstream = nodes.create(input.second);
            ASSERT_TRUE( bool(upstream) );
            ASSERT_TRUE( node->connectInput(upstream, inputNb) );
        }
        EXPECT_EQ( std::make_pair(c.first, c.last), frameRange(node) );
    }
}

TEST(OfxFrameRange, BuiltInDefaultSkipsUnconnectedInputs)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginFrameRange }) ) {
        return;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    KnobPathPtr viewsList = std::dynamic_pointer_cast<KnobPath>( app->getProject()->getKnobByName("viewsList") );
    ASSERT_TRUE( bool(viewsList) );
    // a stereo project, and back to the views the other tests expect at the end, also if an assertion fails
    struct ViewsRestorer
    {
        KnobPathPtr knob;
        std::string saved;
        ~ViewsRestorer() { knob->setValue(saved); }
    } restorer = { viewsList, viewsList->getValue() };
    app->getProject()->setupProjectForStereo();
    {
        NatronTest::NodeScope nodes; // destroyed before the views change back
        NodePtr join = nodes.create(PLUGINID_NATRON_JOINVIEWS);
        ASSERT_TRUE( bool(join) );
        ASSERT_EQ( 2, join->getNInputs() );
        NodePtr source = nodes.create(kNatronTestPluginFrameRange);
        ASSERT_TRUE( bool(source) );
        ASSERT_TRUE( join->connectInput(source, 1) ); // input 0 stays unconnected
        EXPECT_EQ( std::make_pair(10., 20.), frameRange(join) );
    }
}
