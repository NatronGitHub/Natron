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

// In a project whose views have different sizes, JoinViews gives each view the image of its own input,
// so the region of definition of a view is that of its input. It was the union of the inputs (the
// default of EffectInstance::getRegionOfDefinition()), for every view: an OpenFX plug-in downstream read
// the same clip RoD for every view, with clipGetRegionOfDefinition of OfxImageEffectSuiteV1 ("bounds will
// be filled the RoD of the clip at the indicated time", ofxImageEffect.h) as with the view of
// FnOfxImageEffectPlaneSuiteV2 ("get the rod on the given clip at the given time for the given view",
// nuke/fnOfxExtensions.h), in its getRegionOfDefinition and render actions, while the images it fetched
// had the RoD of their view (kOfxImagePropRegionOfDefinition).
// OneView had the same bug: each view is the chosen view of its input, but its RoD was that of the
// input at the view being rendered.
// The views are two net.natron.test.ParamRoD generators of sizes 8 (Left) and 24 (Right); the test
// plug-in net.natron.test.ClipRoDView (Tests/OfxTestPlugin/NatronTestPluginClipRoDView.cpp) keeps the
// clip RoDs that it reads.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kClipRoDViewPluginID "net.natron.test.ClipRoDView"

NATRON_NAMESPACE_USING

namespace {
const int kSizes[2] = { 8, 24 }; // the size of the Left and Right views
const double kTime = 1.;

// the counter of net.natron.test.ClipRoDView (see its file), set to -2 before the action
std::string
counterName(const char* action,
            int actionView,
            const std::string& what)
{
    return std::string("ClipRoDView.") + action + '.' + std::to_string(actionView) + '.' + what;
}

void
resetCounters(const char* action,
              int actionView)
{
    NatronTestPlugin::setCounter(counterName(action, actionView, "v1"), -2);
    for (int v = 0; v < 2; ++v) {
        NatronTestPlugin::setCounter(counterName(action, actionView, "planeV2." + std::to_string(v)), -2);
    }
}

// the clip RoDs that the action read at actionView: that of its view without a view (V1), and that of
// each view with one (FnOfxImageEffectPlaneSuiteV2); sizes[v] is the size of the source at the view v
void
expectClipRoDs(const char* action,
               int actionView,
               const int (&sizes)[2] = kSizes)
{
    EXPECT_EQ( sizes[actionView], NatronTestPlugin::counter( counterName(action, actionView, "v1") ) ) << action << " view " << actionView;
    for (int v = 0; v < 2; ++v) {
        EXPECT_EQ( sizes[v], NatronTestPlugin::counter( counterName(action, actionView, "planeV2." + std::to_string(v)) ) )
            << action << " view " << actionView << ", RoD of view " << v;
    }
}

// the coordinates of a RoD (x1, y1, x2, y2), which gtest prints when a comparison fails
std::vector<double>
coords(const RectD& rod)
{
    return std::vector<double>{ rod.x1, rod.y1, rod.x2, rod.y2 };
}

// the RoD of a square of the given size
std::vector<double>
square(int size)
{
    return coords( RectD(0., 0., size, size) );
}

RectD
regionOfDefinition(const NodePtr& node,
                   U64 hash,
                   int view)
{
    RectD rod;
    bool isProjectFormat = false;

    EXPECT_EQ( eStatusOK, node->getEffectInstance()->getRegionOfDefinition_public(hash, kTime, RenderScale::identity, ViewIdx(view), &rod, &isProjectFormat) )
        << node->getScriptName_mt_safe() << " view " << view;

    return rod;
}
} // anonymous namespace

// a stereo project, and back to the views the other tests expect (a single view) at the end, also
// if an assertion fails
class OfxClipRoDView
    : public testing::Test
{
protected:

    virtual void SetUp() OVERRIDE FINAL
    {
        _app = appPTR->getTopLevelInstance();
        ASSERT_TRUE( bool(_app) );
        _viewsList = std::dynamic_pointer_cast<KnobPath>( _app->getProject()->getKnobByName("viewsList") );
        ASSERT_TRUE( bool(_viewsList) );
        _savedViewsList = _viewsList->getValue();
        _app->getProject()->setupProjectForStereo();
    }

    virtual void TearDown() OVERRIDE FINAL
    {
        _nodes.reset(); // before the views change
        if (_viewsList) {
            _viewsList->setValue(_savedViewsList);
        }
    }

    // Left and Right generators of the sizes kSizes, joined by a JoinViews (returned)
    NodePtr joinViews()
    {
        NodePtr join = _nodes->create(PLUGINID_NATRON_JOINVIEWS);
        EXPECT_TRUE( bool(join) );
        if (!join) {
            return NodePtr();
        }
        const char* views[2] = { "Left", "Right" };
        EXPECT_EQ( 2, join->getNInputs() );
        for (int inputNb = 0; inputNb < join->getNInputs(); ++inputNb) {
            const std::string label = join->getInputLabel(inputNb);
            const int view = (label == views[0]) ? 0 : 1;
            EXPECT_EQ( std::string(views[view]), label );
            NodePtr generator = _nodes->create(kNatronTestPluginParamRoD);
            EXPECT_TRUE( bool(generator) );
            if (!generator) {
                return NodePtr();
            }
            KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( generator->getKnobByName("size") );
            EXPECT_TRUE( bool(size) );
            if (size) {
                size->setValue(kSizes[view]);
            }
            EXPECT_TRUE( join->connectInput(generator, inputNb) );
        }

        return join;
    }

    AppInstancePtr _app;
    KnobPathPtr _viewsList;
    std::string _savedViewsList;
    std::unique_ptr<NatronTest::NodeScope> _nodes = std::make_unique<NatronTest::NodeScope>();
};

// the region of definition of each view of a JoinViews is that of its input; a view whose input is
// disconnected is black, with an empty region of definition
TEST_F(OfxClipRoDView, JoinViewsRoDPerView)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginParamRoD }) ) {
        return;
    }
    ASSERT_EQ( 2, _app->getProject()->getProjectViewsCount() );
    NodePtr join = joinViews();
    ASSERT_TRUE( bool(join) );
    for (int view = 0; view < 2; ++view) {
        const RectD rod = regionOfDefinition(join, join->getEffectInstance()->getRenderHash(), view);
        EXPECT_EQ( square(kSizes[view]), coords(rod) ) << "view " << view;
    }

    // disconnect the input of the Right view
    int rightInput = -1;
    for (int inputNb = 0; inputNb < join->getNInputs(); ++inputNb) {
        if (join->getInputLabel(inputNb) == "Right") {
            rightInput = inputNb;
        }
    }
    ASSERT_GE(rightInput, 0);
    ASSERT_NE( -1, join->disconnectInput(rightInput) );
    EXPECT_TRUE( regionOfDefinition(join, join->getEffectInstance()->getRenderHash(), 1).isNull() );
    EXPECT_EQ( square(kSizes[0]), coords( regionOfDefinition(join, join->getEffectInstance()->getRenderHash(), 0) ) );
    // the Right view is black: with an empty RoD there is nothing to render (renderFrame() gives no image),
    // and the Left view still renders
    EXPECT_FALSE( bool( NatronTestPlugin::renderFrame(join, kTime, true, AbortableRenderInfoPtr(), nullptr, 1) ) );
    EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(join, kTime, true, AbortableRenderInfoPtr(), nullptr, 0) ) );
}

// what an OpenFX plug-in reads with clipGetRegionOfDefinition in its getRegionOfDefinition and render
// actions, at each view
TEST_F(OfxClipRoDView, ClipRoDOfEachView)
{
    // what the renders print: in background mode, a persistent message is only printed
    NatronTestPlugin::PrintedMessages printed;
    if ( !NatronTestPlugin::requireTestPlugins({ kClipRoDViewPluginID, kNatronTestPluginParamRoD }) ) {
        return;
    }
    ASSERT_EQ( 2, _app->getProject()->getProjectViewsCount() );
    NodePtr join = joinViews();
    ASSERT_TRUE( bool(join) );
    NodePtr reader = _nodes->create(kClipRoDViewPluginID);
    ASSERT_TRUE( bool(reader) );
    ASSERT_TRUE( reader->connectInput(join, 0) );

    for (int view = 0; view < 2; ++view) {
        resetCounters("rod", view);
        // a hash per view that no other call used, so that the action isn't answered from the actions cache
        const RectD rod = regionOfDefinition(reader, 0x2335000 + view, view);
        EXPECT_EQ( square(kSizes[view]), coords(rod) ) << "view " << view;
        expectClipRoDs("rod", view);
    }
    for (int view = 0; view < 2; ++view) {
        resetCounters("render", view);
        EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(reader, kTime, true, AbortableRenderInfoPtr(), nullptr, view) ) ) << "view " << view;
        expectClipRoDs("render", view);
    }
    // the test plug-ins write their output: a node whose output contained NaN values (uninitialised memory,
    // #2571) would have a persistent warning
    EXPECT_FALSE( printed.hasPersistentMessage(reader) );
    for (int inputNb = 0; inputNb < join->getNInputs(); ++inputNb) {
        NodePtr generator = join->getInput(inputNb);
        ASSERT_TRUE( bool(generator) ) << "input " << inputNb;
        EXPECT_FALSE( printed.hasPersistentMessage(generator) ) << "input " << inputNb;
    }
}

// every view of OneView is the chosen view of its input, with the RoD of that view, also for a view of
// another size; a disconnected OneView is black, with an empty RoD
TEST_F(OfxClipRoDView, OneViewRoDOfTheChosenView)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kClipRoDViewPluginID, kNatronTestPluginParamRoD }) ) {
        return;
    }
    ASSERT_EQ( 2, _app->getProject()->getProjectViewsCount() );
    NodePtr join = joinViews();
    ASSERT_TRUE( bool(join) );
    NodePtr oneView = _nodes->create(PLUGINID_NATRON_ONEVIEW);
    ASSERT_TRUE( bool(oneView) );
    KnobChoicePtr viewKnob = std::dynamic_pointer_cast<KnobChoice>( oneView->getKnobByName("view") );
    ASSERT_TRUE( bool(viewKnob) );
    EXPECT_TRUE( regionOfDefinition(oneView, oneView->getEffectInstance()->getRenderHash(), 0).isNull() ); // disconnected
    ASSERT_TRUE( oneView->connectInput(join, 0) );
    NodePtr reader = _nodes->create(kClipRoDViewPluginID);
    ASSERT_TRUE( bool(reader) );
    ASSERT_TRUE( reader->connectInput(oneView, 0) );

    for (int chosen = 0; chosen < 2; ++chosen) {
        viewKnob->setValue(chosen);
        const int sizes[2] = { kSizes[chosen], kSizes[chosen] }; // every view is the chosen view
        for (int view = 0; view < 2; ++view) {
            EXPECT_EQ( square(kSizes[chosen]), coords( regionOfDefinition(oneView, oneView->getEffectInstance()->getRenderHash(), view) ) )
                << "view " << view << " of the view " << chosen;
            resetCounters("rod", view);
            // a hash per call that no other call used, so that the action isn't answered from the actions cache
            EXPECT_EQ( square(kSizes[chosen]), coords( regionOfDefinition(reader, 0x2335100 + 2 * chosen + view, view) ) )
                << "view " << view << " of the view " << chosen;
            expectClipRoDs("rod", view, sizes);
            resetCounters("render", view);
            EXPECT_TRUE( bool( NatronTestPlugin::renderFrame(reader, kTime, true, AbortableRenderInfoPtr(), nullptr, view) ) )
                << "view " << view << " of the view " << chosen;
            expectClipRoDs("render", view, sizes);
        }
    }
}
