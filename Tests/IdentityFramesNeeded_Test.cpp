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

// A node whose identity answer and frames needed disagree, as those of a plug-in with a bug: the host follows the
// identity answer. "If the effect does not need to process any pixels, it should set the value of the kOfxPropName to
// the clip that the host should us as the output instead, and the kOfxPropTime property on outArgs to be the time at
// which the frame should be fetched from a clip" (kOfxImageEffectActionIsIdentity, ofxImageEffect.h, OFX 1.5.1 and
// main); the frames needed are what its render action would read (kOfxImageEffectActionGetFramesNeeded), and the
// render action of an identity is not called. In Natron 2.3, FrameBlend of openfx-misc with a range of one frame, which
// gave the time asked as its identity time and the frame of its range as the frame needed, rendered wrong images while
// the timeline was scrubbed (https://github.com/NatronGitHub/Natron/issues/254). The renders of 2.6 follow the identity
// time in both cases tested here, with and without a request pass, at several times in turn as a scrub renders them:
// the image is that of the input at the identity time, and the render action is never called. (The overlays upstream
// of such a node follow the identity time too: Tests/gui/test_overlay_time_identity.py.)
// net.natron.test.IdentityFrames (Tests/OfxTestPlugin/NatronTestPluginIdentityFrames.cpp) is an identity at
// t + identityOffset that needs the frame neededFrame; its input is net.natron.test.ParamRoD, whose size, animated,
// tells the time of the image.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <gtest/gtest.h>

#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// the size of the generator at each frame (a key at each frame from -6 to 12): the width of its image tells its time
int
sizeAt(double frame)
{
    return 10 + 2 * ( (int)frame + 5 );
}

void
checkRenders(const NodePtr& identityNode,
             double identityOffset,
             double neededFrame)
{
    KnobDoublePtr offset = std::dynamic_pointer_cast<KnobDouble>( identityNode->getKnobByName("identityOffset") );
    KnobDoublePtr needed = std::dynamic_pointer_cast<KnobDouble>( identityNode->getKnobByName("neededFrame") );
    ASSERT_TRUE(offset && needed);
    offset->setValue(identityOffset);
    needed->setValue(neededFrame);
    const int renders = NatronTestPlugin::counter("IdentityFrames.render");
    // as a scrub: forward, back, and forward again, so that the cache and the actions cache are used too
    const double times[] = { 1., 10., 3., 10., 1., 5. };
    for (int requestPass = 1; requestPass >= 0; --requestPass) {
        for (double time : times) {
            const double identityTime = time + identityOffset;
            SCOPED_TRACE( std::string(requestPass ? "with" : "without") + " a request pass, frame " + std::to_string(time) +
                          ", identity at " + std::to_string(identityTime) + ", needs " + std::to_string(neededFrame) );
            ImagePtr image = NatronTestPlugin::renderFrame(identityNode, time, true, AbortableRenderInfoPtr(), nullptr, 0,
                                                           (bool)requestPass);
            ASSERT_TRUE( bool(image) );
            const RectI bounds = image->getBounds();
            EXPECT_EQ( sizeAt(identityTime), bounds.width() ) << "the image of the input at " << identityTime
                                                              << " is " << sizeAt(identityTime) << " wide";
            EXPECT_EQ( sizeAt(identityTime), bounds.height() );
        }
    }
    EXPECT_EQ( renders, NatronTestPlugin::counter("IdentityFrames.render") ) << "the render action of an identity was called";
}
} // anonymous namespace

TEST(IdentityFramesNeeded, RendersFollowTheIdentityTime)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginIdentityFrames, kNatronTestPluginParamRoD }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr generator = nodes.create(kNatronTestPluginParamRoD);
    NodePtr identityNode = nodes.create(kNatronTestPluginIdentityFrames);
    ASSERT_TRUE(generator && identityNode);
    ASSERT_TRUE( identityNode->connectInput(generator, 0) );
    KnobDoublePtr size = std::dynamic_pointer_cast<KnobDouble>( generator->getKnobByName("size") );
    ASSERT_TRUE( bool(size) );
    for (int frame = -6; frame <= 12; ++frame) {
        size->setValueAtTime(frame, sizeAt(frame), ViewSpec::all(), 0);
    }
    appPTR->clearAllCaches();

    {
        // FrameBlend's bug: an identity at the time asked, which needs another frame
        SCOPED_TRACE("identity at the time asked, needs frame -5");
        checkRenders(identityNode, 0., -5.);
    }
    {
        // an identity at another time than the frame it needs
        SCOPED_TRACE("identity 2 frames before, needs frame 7");
        checkRenders(identityNode, -2., 7.);
    }
    appPTR->clearAllCaches();
}
