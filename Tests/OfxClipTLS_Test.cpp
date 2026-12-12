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

// The clip thread storage of an OFX action (OfxClipInstance::setClipTLS(), around each action): the end of the action
// pops what its start pushed, from the storage it pushed it on. If the storage of the thread is cleaned up during the
// action (AppTLS::cleanupTLSForThread()), the end of the action found no storage: an assertion failed
// (https://github.com/NatronGitHub/Natron/issues/2124), and the release builds went on without popping. Both ends now
// say which thread (with the id that the debuggers show) and which clip, the end of the action whether the storage was
// removed or a lookup failed, and the render soak test fails on these lines.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <thread>

#include <gtest/gtest.h>

#include "Engine/AppManager.h"
#include "Engine/DebuggerBacktrace.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"
#include "Engine/TLSHolder.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

// The storage of the thread is cleaned up between the start and the end of an action on it: the end pops from the
// storage that the start pushed on, and both the cleanup and the end of the action report it.
TEST(OfxClipTLS, CleanupDuringAnActionIsReported)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    ASSERT_TRUE(node);
    OfxEffectInstancePtr effect = std::dynamic_pointer_cast<OfxEffectInstance>( node->getEffectInstance() );
    ASSERT_TRUE(effect);
    OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>( effect->effectInstance()->getClip(kOfxImageEffectOutputClipName) );
    ASSERT_TRUE(clip);

    int depthInAction = -1;
    int depthAfter = -1;
    bool popped = false;
    std::string output;
    unsigned long long nativeId = 0;
    std::thread thread([&]() {
        nativeId = DebuggerBacktrace::nativeThreadId();
        OfxClipInstance::ClipDataTLSPtr tls = clip->setClipTLS( ViewIdx(0), 0, ImagePlaneDesc::getNoneComponents() );
        depthInAction = OfxClipInstance::clipTLSDepthOnThisThread();
        testing::internal::CaptureStderr();
        appPTR->getAppTLS()->cleanupTLSForThread(); // in the middle of the action
        clip->invalidateClipTLS(tls); // the end of the action
        output = testing::internal::GetCapturedStderr();
        depthAfter = OfxClipInstance::clipTLSDepthOnThisThread();
        popped = tls->view.empty() && tls->mipmapLevel.empty() && tls->renderData.empty();
        appPTR->getAppTLS()->cleanupTLSForThread();
    });
    thread.join();

    EXPECT_EQ(1, depthInAction);
    EXPECT_EQ(0, depthAfter);
    EXPECT_TRUE(popped) << "the end of the action did not pop what its start pushed";
    EXPECT_NE( std::string::npos, output.find("AppTLS::cleanupTLSForThread():") ) << output;
    EXPECT_NE( std::string::npos, output.find("OfxClipInstance::invalidateClipTLS():") ) << output;
    EXPECT_NE( std::string::npos, output.find("the thread now has none") ) << output; // removed, not replaced
    EXPECT_NE( std::string::npos, output.find("a second lookup finds the same") ) << output; // removed, not missed
    // both lines name the thread as the debuggers do
    const std::string native = "(native thread " + std::to_string(nativeId) + ")";
    const std::size_t first = output.find(native);
    EXPECT_NE(std::string::npos, first) << output;
    EXPECT_NE( std::string::npos, output.find(native, first + 1) ) << output;
    // and the thread that set the storage
    EXPECT_NE( std::string::npos, output.find("(set by native thread " + std::to_string(nativeId) + ")") ) << output;

    node->destroyNode(true, false);
}

// A balanced action reports nothing.
TEST(OfxClipTLS, ActionWithoutCleanupReportsNothing)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator }) ) {
        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    ASSERT_TRUE(node);
    OfxEffectInstancePtr effect = std::dynamic_pointer_cast<OfxEffectInstance>( node->getEffectInstance() );
    ASSERT_TRUE(effect);
    OfxClipInstance* clip = dynamic_cast<OfxClipInstance*>( effect->effectInstance()->getClip(kOfxImageEffectOutputClipName) );
    ASSERT_TRUE(clip);

    std::string output;
    int depthAfter = -1;
    std::thread thread([&]() {
        testing::internal::CaptureStderr();
        {
            OfxClipInstance::ClipDataTLSPtr outer = clip->setClipTLS( ViewIdx(0), 0, ImagePlaneDesc::getNoneComponents() );
            OfxClipInstance::ClipDataTLSPtr inner = clip->setClipTLS( ViewIdx(0), 1, ImagePlaneDesc::getNoneComponents() );
            EXPECT_EQ(outer, inner); // the same storage, two levels
            clip->invalidateClipTLS(inner);
            clip->invalidateClipTLS(outer);
        }
        depthAfter = OfxClipInstance::clipTLSDepthOnThisThread();
        appPTR->getAppTLS()->cleanupTLSForThread();
        output = testing::internal::GetCapturedStderr();
    });
    thread.join();

    EXPECT_EQ(0, depthAfter);
    EXPECT_EQ( std::string::npos, output.find("AppTLS::cleanupTLSForThread():") ) << output;
    EXPECT_EQ( std::string::npos, output.find("OfxClipInstance::invalidateClipTLS():") ) << output;

    node->destroyNode(true, false);
}
