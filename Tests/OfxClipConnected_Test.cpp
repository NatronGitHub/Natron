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

// kOfxImageClipPropConnected of the output clip: "Any clip that is not optional will always be connected during a
// render action" (OFX 1.5.1 ofxImageEffect.h), and the output clip is never optional. Natron reported whether a node
// reads the output, so a node with no output (its preview, a render from Python) rendered with an unconnected output.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <ofxImageEffect.h>

#include "Engine/AppManager.h"
#include "Engine/OfxClipInstance.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/OfxImageEffectInstance.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

TEST(OfxClipConnected, OutputWithoutDownstreamNode)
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
    ASSERT_FALSE( node->hasOutputConnected() );

    // as the plug-in reads it
    int connected = -1;
    EXPECT_EQ( kOfxStatOK, NatronTestPlugin::propertySuite()->propGetInt( clip->getPropHandle(), kOfxImageClipPropConnected, 0, &connected ) );
    EXPECT_EQ(1, connected);

    node->destroyNode(true, false);
}
