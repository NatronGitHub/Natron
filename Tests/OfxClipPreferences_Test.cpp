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

// The defaults and host capabilities of kOfxImageEffectActionGetClipPreferences that a plug-in sees (OFX 1.5.1,
// ofxClipPreferences.rst and the outArgs of the action in ofxImageEffect.h): the fielding that a plug-in may set
// (kOfxImageEffectPropSetableFielding), and the default kOfxImageEffectFrameVarying.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <future>
#include <string>

#include <gtest/gtest.h>

#include <ofxImageEffect.h>
#include <ofxhImageEffect.h>

#include "Engine/Curve.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
// the field order of the clip of node (kOfxImageClipPropFieldOrder), or "" if there is no such clip
std::string
clipFieldOrder(const NodePtr& node,
               const std::string& clipName)
{
    OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( node->getEffectInstance().get() );
    OFX::Host::ImageEffect::ClipInstance* clip = ( effect && effect->effectInstance() ) ? effect->effectInstance()->getClip(clipName) : 0;

    return clip ? clip->getFieldOrder() : std::string();
}
} // anonymous namespace

// "kOfxImageEffectPropSetableFielding ... 1 - which means a plugin is able to change the output clip's fielding
// in the kOfxImageEffectActionGetClipPreferences action" (ofxImageEffect.h). Natron keeps the fielding that a
// plug-in sets: the output clip and the inputs downstream get it, so Natron says 1 (it said 0, #1385).
TEST(OfxClipPreferences, SetableFielding)
{
    ASSERT_TRUE(OFX::Host::ImageEffect::gImageEffectHost != NULL);
    EXPECT_EQ( 1, OFX::Host::ImageEffect::gImageEffectHost->getProperties().getIntProperty(kOfxImageEffectPropSetableFielding) );

    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginMultiPAR }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    NodePtr filter = nodes.create(kNatronTestPluginMultiPAR);
    ASSERT_TRUE( generator && filter );
    ASSERT_TRUE( filter->getApp()->getProject()->connectNodes(0, generator, filter) );
    // "The default value of the output clip's fielding is host dependent": none in Natron
    EXPECT_EQ( std::string(kOfxImageFieldNone), clipFieldOrder(generator, kOfxImageEffectOutputClipName) );
    EXPECT_EQ( std::string(kOfxImageFieldNone), clipFieldOrder(filter, kOfxImageEffectSimpleSourceClipName) );

    KnobBoolPtr fielded = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("fielded") );
    ASSERT_TRUE( bool(fielded) );
    fielded->setValue(true);
    EXPECT_EQ( eImageFieldingOrderUpper, generator->getEffectInstance()->getFieldingOrder() );
    EXPECT_EQ( std::string(kOfxImageFieldUpper), clipFieldOrder(generator, kOfxImageEffectOutputClipName) );
    EXPECT_EQ( std::string(kOfxImageFieldUpper), clipFieldOrder(filter, kOfxImageEffectSimpleSourceClipName) );

    // Natron renders full frames: the images of a fielded clip are still "an unfielded frame" (kOfxImagePropField),
    // the kOfxImageEffectPropFieldToRender of the render, not "a single field" (they were Upper)
    if ( NatronTestPlugin::requireTestPlugins({ kNatronTestPluginClipGetImage }) ) {
        NodePtr reader = nodes.create(kNatronTestPluginClipGetImage);
        ASSERT_TRUE( bool(reader) );
        ASSERT_TRUE( reader->getApp()->getProject()->connectNodes(0, generator, reader) );
        const int checks = NatronTestPlugin::counter("ClipGetImage.checks");
        const int wrongField = NatronTestPlugin::counter("ClipGetImage.wrongField");
        ASSERT_TRUE( bool( NatronTestPlugin::renderFrame(reader, 1.) ) );
        ASSERT_EQ( checks + 1, NatronTestPlugin::counter("ClipGetImage.checks") );
        EXPECT_EQ( wrongField, NatronTestPlugin::counter("ClipGetImage.wrongField") );
    }
}

// kOfxImageClipPropFieldOrder "must be one of" kOfxImageFieldNone, kOfxImageFieldLower or kOfxImageFieldUpper
// (ofxImageEffect.h): another value (kOfxImageFieldBoth, which openfx-misc's NoOp offers) is ignored with a
// warning. It aborted debug builds and threw std::invalid_argument out of getClipPreferences.
TEST(OfxClipPreferences, InvalidFieldOrderIgnored)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    KnobBoolPtr fieldBoth = std::dynamic_pointer_cast<KnobBool>( generator->getKnobByName("fieldBoth") );
    ASSERT_TRUE( bool(fieldBoth) );
    fieldBoth->setValue(true);
    EXPECT_EQ( eImageFieldingOrderNone, generator->getEffectInstance()->getFieldingOrder() );
    EXPECT_EQ( std::string(kOfxImageFieldNone), clipFieldOrder(generator, kOfxImageEffectOutputClipName) );
}

// "kOfxImageEffectFrameVarying ... default is 0" (ofxImageEffect.h, the outArgs of
// kOfxImageEffectActionGetClipPreferences), and an effect is frame varying if it "will generate a different image
// from frame to frame, even if no parameters or input image changes" (kOfxImageEffectFrameVarying). An animated
// parameter doesn't make the default 1 (it did, #1385); Natron still renders each frame of an animated node.
TEST(OfxClipPreferences, FrameVaryingDefault)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.frameVaryingDefault") );

    // "par" is a clip preferences slave parameter: animating it calls kOfxImageEffectActionGetClipPreferences again
    KnobDoublePtr par = std::dynamic_pointer_cast<KnobDouble>( generator->getKnobByName("par") );
    ASSERT_TRUE( bool(par) );
    NatronTestPlugin::setCounter("Generator.frameVaryingDefault", -1);
    par->setValueAtTime(1., 1., ViewSpec::all(), 0);
    par->setValueAtTime(10., 1., ViewSpec::all(), 0);
    ASSERT_TRUE( par->isAnimated(0) );
    generator->getEffectInstance()->refreshMetadata_public(false);
    EXPECT_EQ( 0, NatronTestPlugin::counter("Generator.frameVaryingDefault") );
    EXPECT_FALSE( generator->getEffectInstance()->isFrameVarying() );
    // the animation is still seen where it matters: the node renders a new image at each frame
    EXPECT_TRUE( generator->getEffectInstance()->isFrameVaryingOrAnimated_Recursive() );
}

// The frame-varying default is 0, so the animation of a node comes from its parameters, including those linked
// to an animated parameter of another node: their keyframes are the master's, whether the master was animated
// before the link or after it.
TEST(OfxClipPreferences, LinkedAnimationIsSeen)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr master = nodes.create(kNatronTestPluginGenerator);
    NodePtr linked = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( master && linked );
    KnobDoublePtr masterPar = std::dynamic_pointer_cast<KnobDouble>( master->getKnobByName("par") );
    KnobDoublePtr linkedPar = std::dynamic_pointer_cast<KnobDouble>( linked->getKnobByName("par") );
    ASSERT_TRUE( masterPar && linkedPar );
    ASSERT_TRUE( linkedPar->slaveTo(0, masterPar, 0) );
    EXPECT_FALSE( linked->getEffectInstance()->isFrameVaryingOrAnimated_Recursive() );

    masterPar->setValueAtTime(1., 1., ViewSpec::all(), 0);
    masterPar->setValueAtTime(10., 1., ViewSpec::all(), 0);
    ASSERT_TRUE( linkedPar->isAnimated(0) );
    EXPECT_TRUE( linked->getEffectInstance()->isFrameVaryingOrAnimated_Recursive() );
    // also from a render thread, where the check runs (a build with assertions checks the thread of each call)
    EffectInstancePtr effect = linked->getEffectInstance();
    std::future<bool> fromThread = std::async(std::launch::async, [effect]() {
        return effect->isFrameVaryingOrAnimated_Recursive();
    });
    EXPECT_TRUE( fromThread.get() );

    // linked to a master that is already animated
    NodePtr linkedLater = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(linkedLater) );
    KnobDoublePtr laterPar = std::dynamic_pointer_cast<KnobDouble>( linkedLater->getKnobByName("par") );
    ASSERT_TRUE( bool(laterPar) );
    EXPECT_FALSE( linkedLater->getEffectInstance()->isFrameVaryingOrAnimated_Recursive() );
    ASSERT_TRUE( laterPar->slaveTo(0, masterPar, 0) );
    ASSERT_TRUE( laterPar->isAnimated(0) );
    EXPECT_TRUE( linkedLater->getEffectInstance()->isFrameVaryingOrAnimated_Recursive() );
}

// A curve set at once (KnobI::cloneCurve(): pasted animation, an undone curve edit, a tracker solve) animates the
// node too: the frame-varying default is 0, so the holder's animation flag is the only signal (#1385).
TEST(OfxClipPreferences, ClonedCurveIsSeen)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginGenerator);
    ASSERT_TRUE( bool(generator) );
    KnobDoublePtr par = std::dynamic_pointer_cast<KnobDouble>( generator->getKnobByName("par") );
    ASSERT_TRUE( bool(par) );
    EXPECT_FALSE( generator->getEffectInstance()->isFrameVaryingOrAnimated_Recursive() );

    Curve curve;
    curve.addKeyFrame( KeyFrame(1., 1.) );
    curve.addKeyFrame( KeyFrame(10., 2.) );
    par->cloneCurve(ViewSpec::all(), 0, curve);
    ASSERT_TRUE( par->isAnimated(0) );
    EXPECT_TRUE( generator->getEffectInstance()->isFrameVaryingOrAnimated_Recursive() );
}
