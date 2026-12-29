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

// When the region of definition action of a node upstream fails (kOfxStatFailed: "something wrong, but no
// error code appropriate, plugin to post message"), the render of the nodes downstream fails, and they are
// not rendered with a black input: a Read node whose file is missing, with "On missing frame: Error", made
// NatronRenderer write black frames and report a successful render (#1602). An empty region of definition,
// a mandatory input that is not connected, or a disabled node without input still give a black input.
// net.natron.test.Generator with "fail" plays the Read node, and net.natron.test.MultiPAR (which counts its
// renders) the Write node: a working generator on its input Source gives it a RoD, the input tested is B.
// net.natron.test.MaskIdentity plays a masked plug-in such as Merge, which only looks at its mask input in its
// identity action: it is the identity of Source where the RoD of the mask doesn't intersect the render window (#1656).
// RotoPaint, a built-in effect with its own RoD and identity action, fails the same way (#2165, #2194).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QTemporaryDir>

#include <ofxCore.h> // kOfxChangePluginEdited

#include "Engine/Bezier.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoItem.h"
#include "Engine/RotoStrokeItem.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
const double kTime = 1.;

bool
canRunTest()
{
    return NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginMultiPAR, kNatronTestPluginParamRoD,
                                                  kNatronTestPluginTimeBlur, kNatronTestPluginMaskIdentity,
                                                  kNatronTestPluginMaskIdentityNoTiles });
}

// The nodes of a test, destroyed with it
class Nodes
    : public NatronTest::NodeScope
{
public:
    // a net.natron.test.Generator, whose RoD and render fail if fail is true
    NodePtr generator(bool fail)
    {
        NodePtr node = create(kNatronTestPluginGenerator);

        if (node && fail) {
            KnobBoolPtr knob = std::dynamic_pointer_cast<KnobBool>( node->getKnobByName("fail") );
            if (!knob) {
                return NodePtr();
            }
            knob->setValue(true);
        }

        return node;
    }
};

bool
connect(const NodePtr& input,
        int inputNb,
        const NodePtr& output)
{
    return input && output && output->getApp()->getProject()->connectNodes(inputNb, input, output);
}

// The number of renders of MultiPAR (net.natron.test.MultiPAR) when rendering it at kTime, and whether the
// render worked. b is connected to its input B (if not null), a generator that works to its input Source.
// Each render is done twice: the second one uses the results of the actions cached by the first one.
void
renderMultiPAR(Nodes& nodes,
               const NodePtr& b,
               bool expectSuccess)
{
    NodePtr multiPAR = nodes.create(kNatronTestPluginMultiPAR);
    ASSERT_TRUE( connect(nodes.generator(false), 0, multiPAR) );
    if (b) {
        ASSERT_TRUE( connect(b, 1, multiPAR) );
    }
    for (int i = 0; i < 2; ++i) {
        const int renders = NatronTestPlugin::counter("MultiPAR.render");
        const bool rendered = bool( NatronTestPlugin::renderFrame(multiPAR, kTime) );
        EXPECT_EQ(expectSuccess, rendered) << "render " << i;
        EXPECT_EQ(expectSuccess ? 1 : 0, NatronTestPlugin::counter("MultiPAR.render") - renders) << "render " << i;
    }
}
} // anon namespace

// The input B fails: MultiPAR is not rendered (its RoD is the one of Source, so it would be), and its render
// fails
TEST(FailedRoDRender, FailedInputFailsTheRender)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    renderMultiPAR(nodes, nodes.generator(true), false);
}

// Through a Dot, whose RoD is the one of its input: the RoD of the Dot fails too
TEST(FailedRoDRender, FailedInputThroughDotFailsTheRender)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    NodePtr dot = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( connect(nodes.generator(true), 0, dot) );
    renderMultiPAR(nodes, dot, false);
}

// A render on disk (through a DiskCache, which renders like a Write node): no frame is rendered
TEST(FailedRoDRender, FailedInputFailsTheRenderOnDisk)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    NodePtr multiPAR = nodes.create(kNatronTestPluginMultiPAR);
    NodePtr output = nodes.create(PLUGINID_NATRON_DISKCACHE);
    ASSERT_TRUE( connect(nodes.generator(false), 0, multiPAR) );
    ASSERT_TRUE( connect(nodes.generator(true), 1, multiPAR) );
    ASSERT_TRUE( connect(multiPAR, 0, output) );
    const int renders = NatronTestPlugin::counter("MultiPAR.render");
    NatronTestPlugin::renderSequence(output, 1, 3);
    EXPECT_EQ( renders, NatronTestPlugin::counter("MultiPAR.render") ) << "frames rendered with a black input";
}

// The RoD of an OFX effect fails when it asks for the RoD of an input whose RoD fails, as for a built-in effect (a
// Dot above): a plug-in that gets an empty RoD for that input may otherwise ignore it (e.g. Merge is then the identity
// of B, a plug-in without tiles support asks for an empty region of its input), and render without it
TEST(FailedRoDRender, FailedInputFailsTheRoDOfAnOfxEffect)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    NodePtr timeBlur = nodes.create(kNatronTestPluginTimeBlur);
    NodePtr generator = nodes.generator(true);
    ASSERT_TRUE( connect(generator, 0, timeBlur) );
    RectD rod;
    EXPECT_EQ( eStatusFailed, timeBlur->getEffectInstance()->getRegionOfDefinition_public(timeBlur->getHashValue(), kTime, RenderScale::identity, ViewIdx(0), &rod, 0) );
    // the RoD of TimeBlur works again when the generator does
    KnobBoolPtr fail = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("fail") );
    ASSERT_TRUE( bool(fail) );
    fail->setValue(false);
    EXPECT_EQ( eStatusOK, timeBlur->getEffectInstance()->getRegionOfDefinition_public(timeBlur->getHashValue(), kTime, RenderScale::identity, ViewIdx(0), &rod, 0) );
    EXPECT_FALSE( rod.isNull() );
}

// The plug-in itself learns that the RoD of its input failed: clipGetRegionOfDefinition, with or without a view, is
// "kOfxStatFailed - the region could not be determined" (ofxImageEffect.h) with an empty rectangle. It was kOfxStatOK with
// the empty rectangle, which is also the valid RoD of a disconnected input (still kOfxStatOK), so the plug-in couldn't
// tell them apart.
// net.natron.test.ClipRoDView (Tests/OfxTestPlugin/NatronTestPluginClipRoDView.cpp) keeps the x2 of the RoDs it reads,
// or -1 for a failure.
TEST(FailedRoDRender, FailedInputRoDIsAFailureForThePlugin)
{
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ "net.natron.test.ClipRoDView" }) ) {
        return;
    }
    Nodes nodes;
    NodePtr reader = nodes.create("net.natron.test.ClipRoDView");
    NodePtr generator = nodes.generator(true);
    ASSERT_TRUE( connect(generator, 0, reader) );
    const char* const read[] = { "ClipRoDView.rod.0.v1", "ClipRoDView.rod.0.planeV2.0" };
    for (const char* name : read) {
        NatronTestPlugin::setCounter(name, -2);
    }
    RectD rod;
    EXPECT_EQ( eStatusFailed, reader->getEffectInstance()->getRegionOfDefinition_public(reader->getHashValue(), kTime, RenderScale::identity, ViewIdx(0), &rod, 0) );
    for (const char* name : read) {
        EXPECT_EQ( -1, NatronTestPlugin::counter(name) ) << name;
    }

    // and kOfxStatOK with the RoD of the input when the generator works
    KnobBoolPtr fail = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("fail") );
    ASSERT_TRUE( bool(fail) );
    fail->setValue(false);
    RectD inputRoD;
    ASSERT_EQ( eStatusOK, generator->getEffectInstance()->getRegionOfDefinition_public(generator->getHashValue(), kTime, RenderScale::identity, ViewIdx(0), &inputRoD, 0) );
    ASSERT_GT(inputRoD.x2, 0.);
    EXPECT_EQ( eStatusOK, reader->getEffectInstance()->getRegionOfDefinition_public(reader->getHashValue(), kTime, RenderScale::identity, ViewIdx(0), &rod, 0) );
    for (const char* name : read) {
        EXPECT_EQ( (int)(inputRoD.x2 + 0.5), NatronTestPlugin::counter(name) ) << name;
    }

    // and still kOfxStatOK, with the empty rectangle, when the input is disconnected
    ASSERT_NE( -1, reader->disconnectInput(0) );
    for (const char* name : read) {
        NatronTestPlugin::setCounter(name, -2);
    }
    EXPECT_EQ( eStatusOK, reader->getEffectInstance()->getRegionOfDefinition_public(reader->getHashValue(), kTime, RenderScale::identity, ViewIdx(0), &rod, 0) );
    for (const char* name : read) {
        EXPECT_EQ( 0, NatronTestPlugin::counter(name) ) << name << ": disconnected";
    }
}

// RotoPaint, a built-in effect with its own RoD: its RoD fails when the RoD of its input fails, as for a Dot. It was
// the RoD of its shapes (empty here) and a success, which was cached: a request with the same hash (a missing
// file that is back changes no hash) still found it after the input was fixed (#2165).
TEST(FailedRoDRender, FailedInputFailsTheRoDOfRotoPaint)
{
    if ( !canRunTest() || !NatronTest::requirePlugins({ PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    Nodes nodes;
    NodePtr rotoPaint = nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( bool(rotoPaint) );
    NodePtr generator = nodes.generator(true);
    ASSERT_TRUE( connect(generator, 0, rotoPaint) );
    const U64 failedHash = rotoPaint->getHashValue();
    RectD rod;
    EXPECT_EQ( eStatusFailed, rotoPaint->getEffectInstance()->getRegionOfDefinition_public(failedHash, kTime, RenderScale::identity, ViewIdx(0), &rod, 0) );
    // the RoD of RotoPaint works again when the generator does, also with the hash of the failed request
    KnobBoolPtr fail = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("fail") );
    ASSERT_TRUE( bool(fail) );
    fail->setValue(false);
    for (U64 hash : { failedHash, rotoPaint->getHashValue() }) {
        rod.clear();
        EXPECT_EQ( eStatusOK, rotoPaint->getEffectInstance()->getRegionOfDefinition_public(hash, kTime, RenderScale::identity, ViewIdx(0), &rod, 0) ) << "hash " << hash;
        EXPECT_FALSE( rod.isNull() ) << "hash " << hash;
    }
}

namespace {
// A small square shape in rotoPaint, so that it is not the identity of its input for lack of shapes
bool
addSquare(const NodePtr& rotoPaint)
{
    BezierPtr square = rotoPaint->getRotoContext()->makeBezier(10., 10., kRotoBezierBaseName, kTime, false);

    if (!square) {
        return false;
    }
    square->addControlPoint(20., 10., kTime);
    square->addControlPoint(20., 20., kTime);
    square->addControlPoint(10., 20., kTime);
    square->setCurveFinished(true);

    return true;
}
} // anon namespace

// The render through a RotoPaint whose input fails fails, with or without shapes (#2165). It already did when the RoD
// of RotoPaint was the RoD of its shapes: the request pass reaches the input through the identity of RotoPaint
// (without shapes) or its region of interest (with a shape). This checks that it still does.
TEST(FailedRoDRender, FailedInputFailsTheRenderThroughRotoPaint)
{
    if ( !canRunTest() || !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO }, "openfx-misc") ) {
        return;
    }
    Nodes nodes;
    for (bool withShape : { false, true }) {
        SCOPED_TRACE(withShape ? "with a shape" : "without shapes");
        NodePtr rotoPaint = nodes.create(PLUGINID_NATRON_ROTOPAINT);
        ASSERT_TRUE( bool(rotoPaint) );
        ASSERT_TRUE( connect(nodes.generator(true), 0, rotoPaint) );
        if (withShape) {
            ASSERT_TRUE( addSquare(rotoPaint) );
        }
        renderMultiPAR(nodes, rotoPaint, false);
    }
}

// The smear node of a stroke, the first node of the RotoPaint tree, whose input is the input of RotoPaint: its RoD
// fails too, instead of being the RoD of the stroke (#2165)
TEST(FailedRoDRender, FailedInputFailsTheRoDOfRotoSmear)
{
    if ( !canRunTest() || !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    Nodes nodes;
    NodePtr rotoPaint = nodes.create(PLUGINID_NATRON_ROTOPAINT);
    ASSERT_TRUE( bool(rotoPaint) );
    NodePtr generator = nodes.generator(true);
    ASSERT_TRUE( connect(generator, 0, rotoPaint) );
    RotoStrokeItemPtr stroke = rotoPaint->getRotoContext()->makeStroke(eRotoStrokeTypeSmear, "Smear", false);
    ASSERT_TRUE( bool(stroke) );
    NodePtr smear = stroke->getEffectNode();
    ASSERT_TRUE( bool(smear) );
    ASSERT_EQ( generator, smear->getInput(0) );
    const U64 failedHash = smear->getHashValue();
    RectD rod;
    EXPECT_EQ( eStatusFailed, smear->getEffectInstance()->getRegionOfDefinition_public(failedHash, kTime, RenderScale::identity, ViewIdx(0), &rod, 0) );
    KnobBoolPtr fail = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("fail") );
    ASSERT_TRUE( bool(fail) );
    fail->setValue(false);
    for (U64 hash : { failedHash, smear->getHashValue() }) {
        rod.clear();
        EXPECT_EQ( eStatusOK, smear->getEffectInstance()->getRegionOfDefinition_public(hash, kTime, RenderScale::identity, ViewIdx(0), &rod, 0) ) << "hash " << hash;
        EXPECT_FALSE( rod.isNull() ) << "hash " << hash;
    }
}

// A failing Mask input of RotoPaint fails the render (#2194), as for an OFX effect (FailedMaskFailsTheRender above,
// #1656). RotoPaint was the identity of its input Bg where the RoD of the mask, empty when it failed, did not
// intersect the render window: the render worked as if the mask were black. Without shapes, RotoPaint is still the
// identity of Bg, whose output doesn't depend on the mask; and a disabled mask is not used.
TEST(FailedRoDRender, FailedMaskFailsTheRenderOfRotoPaint)
{
    if ( !canRunTest() || !NatronTest::requirePlugins({ PLUGINID_OFX_MERGE, PLUGINID_OFX_ROTO }, "openfx-misc") ) {
        return;
    }
    const int kRotoPaintMaskInput = 10; // ROTOPAINT_MASK_INPUT_INDEX
    Nodes nodes;
    for (int withShape = 0; withShape < 2; ++withShape) {
        for (int maskFails = 0; maskFails < 2; ++maskFails) {
            for (int maskEnabled = 0; maskEnabled < 2; ++maskEnabled) {
                SCOPED_TRACE( std::string(withShape ? "with a shape, " : "without shapes, ") +
                              (maskEnabled ? "enabled " : "disabled ") + (maskFails ? "failing mask" : "working mask") );
                NodePtr rotoPaint = nodes.create(PLUGINID_NATRON_ROTOPAINT);
                ASSERT_TRUE( bool(rotoPaint) );
                ASSERT_TRUE( connect(nodes.generator(false), 0, rotoPaint) );
                ASSERT_TRUE( connect(nodes.generator(maskFails), kRotoPaintMaskInput, rotoPaint) );
                ASSERT_TRUE( rotoPaint->isMaskEnabled(kRotoPaintMaskInput) );
                if (!maskEnabled) {
                    KnobBoolPtr enabled = std::dynamic_pointer_cast<KnobBool>( rotoPaint->getKnobByName(kEnableMaskKnobName "_Mask") );
                    ASSERT_TRUE( bool(enabled) );
                    enabled->setValue(false);
                    ASSERT_FALSE( rotoPaint->isMaskEnabled(kRotoPaintMaskInput) );
                }
                if (withShape) {
                    ASSERT_TRUE( addSquare(rotoPaint) );
                }
                const bool expectSuccess = !(withShape && maskEnabled && maskFails);
                EXPECT_EQ( expectSuccess, bool( NatronTestPlugin::renderFrame(rotoPaint, kTime) ) );
            }
        }
    }
}

// The number of renders of MaskIdentity (net.natron.test.MaskIdentity) when rendering it at kTime, and whether the
// render worked: a generator that works on its input Source, mask on its input Mask. Each render is done twice, as
// in renderMultiPAR().
namespace {
void
renderMaskIdentity(Nodes& nodes,
                   const NodePtr& mask,
                   bool expectSuccess,
                   int expectedRenders,
                   const char* pluginID = kNatronTestPluginMaskIdentity)
{
    NodePtr maskIdentity = nodes.create(pluginID);
    ASSERT_TRUE( connect(nodes.generator(false), 0, maskIdentity) );
    ASSERT_TRUE( connect(mask, 1, maskIdentity) );
    for (int i = 0; i < 2; ++i) {
        const int renders = NatronTestPlugin::counter("MaskIdentity.render");
        const bool rendered = bool( NatronTestPlugin::renderFrame(maskIdentity, kTime) );
        EXPECT_EQ(expectSuccess, rendered) << "render " << i;
        EXPECT_EQ(expectedRenders, NatronTestPlugin::counter("MaskIdentity.render") - renders) << "render " << i;
    }
}
} // anon namespace

// A failing mask, which the plug-in only looks at in its identity action, fails the render. Before #1656, the
// plug-in got an empty RoD for the mask, so it was the identity of Source, and the render worked as if the mask
// were black
TEST(FailedRoDRender, FailedMaskFailsTheRender)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    renderMaskIdentity(nodes, nodes.generator(true), false, 0);
}

// The same without tiles support: the default region of interest of the mask is its (empty) RoD
TEST(FailedRoDRender, FailedMaskWithoutTilesFailsTheRender)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    renderMaskIdentity(nodes, nodes.generator(true), false, 0, kNatronTestPluginMaskIdentityNoTiles);
}

// What still works: a working mask (MaskIdentity is rendered), and an empty mask (MaskIdentity is the identity of
// Source, and the render works)
TEST(FailedRoDRender, WorkingMaskRenders)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    renderMaskIdentity(nodes, nodes.generator(false), true, 1);
    renderMaskIdentity(nodes, nodes.generator(false), true, 1, kNatronTestPluginMaskIdentityNoTiles);
}

TEST(FailedRoDRender, EmptyRoDMaskIsIdentity)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    NodePtr empty = nodes.create(kNatronTestPluginParamRoD);
    ASSERT_TRUE( bool(empty) );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( empty->getKnobByName("size") );
    ASSERT_TRUE( bool(size) );
    size->setValue(0.);
    renderMaskIdentity(nodes, empty, true, 0);
}

TEST(FailedRoDRender, WorkingInputRenders)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    renderMultiPAR(nodes, nodes.generator(false), true);
}

TEST(FailedRoDRender, EmptyRoDInputRenders)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    NodePtr empty = nodes.create(kNatronTestPluginParamRoD);
    ASSERT_TRUE( bool(empty) );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( empty->getKnobByName("size") );
    ASSERT_TRUE( bool(size) );
    size->setValue(0.);
    renderMultiPAR(nodes, empty, true);
}

// TimeBlur's input Source is mandatory and not connected; the Dot downstream has the RoD of TimeBlur
TEST(FailedRoDRender, DisconnectedMandatoryInputRenders)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    NodePtr dot = nodes.create(PLUGINID_NATRON_DOT);
    ASSERT_TRUE( connect(nodes.create(kNatronTestPluginTimeBlur), 0, dot) );
    renderMultiPAR(nodes, dot, true);
}

TEST(FailedRoDRender, DisabledNodeWithoutInputRenders)
{
    if ( !canRunTest() ) {
        return;
    }
    Nodes nodes;
    NodePtr disabled = nodes.create(kNatronTestPluginTimeBlur);
    ASSERT_TRUE( bool(disabled) );
    disabled->setNodeDisabled(true);
    renderMultiPAR(nodes, disabled, true);
}

// A failed RoD is not kept in the actions cache (#1602, #1649), but it is remembered for the time of the request
// that found it: in a chain of nodes under a failing generator, the generator is asked once per request. Each
// MultiPAR replies default to the RoD action, and an OFX effect that replies default asks for the RoD of its
// Source twice (in HostSupport's default RoD, then in OfxEffectInstance::getRegionOfDefinition()), so the
// generator was asked 2^kChain times. A plain chain of filters (most colour filters reply default) under a
// missing Read is that case: a project with a missing file upstream of a few dozen nodes did not load.
// The generator fails through the counter Generator.failRoD, not its "fail" parameter, so that the hashes don't
// change when it works again: the last request then shows that neither the actions cache nor the remembered
// failures hide an input that works again with the same hash (a missing file that is back).
TEST(FailedRoDRender, FailedInputIsNotAskedOncePerPath)
{
    if ( !canRunTest() ) {
        return;
    }
    const int kChain = 12;
    // set before the nodes are made, so that no RoD of the generator gets into the actions cache, and reset
    // whatever happens, so that the other tests get a working generator
    struct FailRoDReset
    {
        ~FailRoDReset() { NatronTestPlugin::setCounter("Generator.failRoD", 0); }
    } failRoDReset;
    NatronTestPlugin::setCounter("Generator.failRoD", 1);
    Nodes nodes;
    NodePtr generator = nodes.generator(false);
    ASSERT_TRUE( bool(generator) );
    NodePtr last = generator;
    for (int i = 0; i < kChain; ++i) {
        NodePtr multiPAR = nodes.create(kNatronTestPluginMultiPAR);
        ASSERT_TRUE( connect(last, 0, multiPAR) );
        last = multiPAR;
    }
    const U64 hash = last->getHashValue();
    // twice: the failure is not remembered after the request, so the generator is asked again by the second one
    for (int i = 0; i < 2; ++i) {
        const int calls = NatronTestPlugin::counter("Generator.regionOfDefinition");
        RectD rod;
        EXPECT_EQ( eStatusFailed, last->getEffectInstance()->getRegionOfDefinition_public(hash, kTime, RenderScale::identity, ViewIdx(0), &rod, 0) ) << "request " << i;
        EXPECT_EQ(1, NatronTestPlugin::counter("Generator.regionOfDefinition") - calls) << "request " << i << " (" << (1 << kChain) << " if the failure is not remembered)";
    }
    // the generator works again, with the same hash (the missing file is back): the next request finds it
    NatronTestPlugin::setCounter("Generator.failRoD", 0);
    EXPECT_EQ( hash, last->getHashValue() );
    RectD rod;
    EXPECT_EQ( eStatusOK, last->getEffectInstance()->getRegionOfDefinition_public(hash, kTime, RenderScale::identity, ViewIdx(0), &rod, 0) );
    EXPECT_FALSE( rod.isNull() );
}

// While a project loads, a failing input is asked for its RoD a number of times that doesn't depend on the size of the
// project. After the load, Natron calls the "instance changed" action of each OFX effect on its connected clips, and
// an effect that reads the RoD of its Source there (net.natron.test.ProjectLoad, as writers do) asked for the RoD of the
// whole chain upstream: the failure was only remembered for one request, so that each effect of a chain of n effects
// below a Read node whose file is missing asked it again, and walked the n nodes above it, O(n^2) in total (about 3 min
// for a large project, #1850). The failures are remembered for the whole load instead. The calls are counted, not
// timed, so that a slow machine can't make the test fail.
TEST(FailedRoDRender, ProjectLoadAsksAFailedInputOnce)
{
    const char* const projectLoadID = "net.natron.test.ProjectLoad";
    if ( !canRunTest() || !NatronTestPlugin::requireTestPlugins({ projectLoadID }) ) {
        return;
    }
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    const QString path = dir.path() + QLatin1Char('/');
    // declared after dir, so that the project is reset before the directory it was saved to is removed
    const NatronTest::SmallProjectScope smallProject("FailedRoDRender");
    const ProjectPtr& project = smallProject.project;

    // the RoD requests that the failing generator got while a project with a chain of length effects below it loaded
    const auto rodRequestsOfLoad = [&project, &path, projectLoadID](int length) {
        const QString name = QString::fromUtf8("failed%1.ntp").arg(length);
        {
            Nodes nodes;
            NodePtr last = nodes.generator(true);
            EXPECT_TRUE( bool(last) );
            for (int i = 0; last && i < length; ++i) {
                NodePtr effect = nodes.create(projectLoadID);
                const bool connected = connect(last, 0, effect);
                EXPECT_TRUE(connected);
                last = connected ? effect : NodePtr();
            }
            EXPECT_TRUE( project->saveProject(path, name, 0) );
        }
        const int actionsBefore = NatronTestPlugin::counter("ProjectLoad.clip.Source." kOfxChangePluginEdited);
        const int before = NatronTestPlugin::counter("Generator.regionOfDefinition");
        EXPECT_TRUE( project->loadProject(path, name) );
        const int count = NatronTestPlugin::counter("Generator.regionOfDefinition") - before;
        // the effects read their Source in the action
        EXPECT_EQ( length, NatronTestPlugin::counter("ProjectLoad.clip.Source." kOfxChangePluginEdited) - actionsBefore );
        EXPECT_EQ( length + 1, (int)project->getNodes().size() );
        std::cerr << "FailedRoDRender: loading " << length << " effects below a failing generator asked its RoD "
                  << count << " times" << std::endl;
        // the failure is forgotten after the load: the next request asks again (the missing file may be back)
        const NodesList loaded = project->getNodes();
        for (NodesList::const_iterator it = loaded.begin(); it != loaded.end(); ++it) {
            if ( (*it)->getPluginID() == kNatronTestPluginGenerator ) {
                const int afterLoad = NatronTestPlugin::counter("Generator.regionOfDefinition");
                const EffectInstancePtr generator = (*it)->getEffectInstance();
                RectD rod;
                EXPECT_EQ( eStatusFailed, generator->getRegionOfDefinition_public(generator->getHash(), kTime, RenderScale::identity,
                                                                                  ViewIdx(0), &rod, 0) );
                EXPECT_EQ( 1, NatronTestPlugin::counter("Generator.regionOfDefinition") - afterLoad ) << "after the load";
            }
        }
        project->reset(false, true);

        return count;
    };
    const int shortLength = 10;
    const int longLength = NatronTest::kGrowthSizeRatio * shortLength;
    const int shortCount = rodRequestsOfLoad(shortLength);
    const int longCount = rodRequestsOfLoad(longLength);
    EXPECT_GT(shortCount, 0);
    // once per effect if the failures are forgotten after each request
    EXPECT_EQ(shortCount, longCount) << "RoD requests of the loads of " << shortLength << " and " << longLength
                                     << " effects";
}
