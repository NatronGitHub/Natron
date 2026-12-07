/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2026 The Natron developers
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

// The regions of interest of an OFX effect are those of its input clips only, in the generator context
// too (in the standard contexts: the TuttleOFX reader context, a Natron extension enabled by
// OFX_EXTENSIONS_TUTTLE, keeps an Output entry): "outArgs has a set of 4 dimensional double properties, one for each of the input clips to the
// effect" (ofxImageEffect.h, kOfxImageEffectActionGetRegionsOfInterest, upstream main and OFX 1.5.1).
// HostSupport used to add the Output clip in the generator context, which put the effect itself in its
// own RoI map (https://github.com/NatronGitHub/openfx/issues/483).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/ParallelRenderArgs.h"
#include "Engine/Project.h"

#include "OfxTestPlugin.h"

NATRON_NAMESPACE_USING

namespace {
// the regions of interest of node for its region of definition at frame 1, scale 1
RoIMap
regionsOfInterest(const NodePtr& node)
{
    const EffectInstancePtr effect = node->getEffectInstance();
    RectD rod;
    RoIMap rois;

    if ( effect->getRegionOfDefinition_public(node->getHashValue(), 1., RenderScale::identity, ViewIdx(0), &rod, nullptr) == eStatusFailed ) {
        ADD_FAILURE() << "getRegionOfDefinition failed";

        return rois;
    }
    effect->getRegionsOfInterest_public(1., RenderScale::identity, rod, rod, ViewIdx(0), &rois);

    return rois;
}
}

// A generator with no input has no region of interest: none for its output, i.e. for itself. A
// general-context effect connected to it has one for its input (the call does return the input RoIs), and
// none for itself either.
TEST(OfxRegionsOfInterest, InputClipsOnly)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNatronTestPluginMultiPAR }) ) {
        return;
    }
    NodePtr generator = NatronTestPlugin::createNode(kNatronTestPluginGenerator);
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginMultiPAR);
    ASSERT_TRUE( generator && node );

    const RoIMap generatorRoIs = regionsOfInterest(generator);
    EXPECT_EQ( 0u, generatorRoIs.count( generator->getEffectInstance() ) ) << "the generator has a RoI for its output";
    EXPECT_TRUE( generatorRoIs.empty() );

    ASSERT_EQ(0, node->getInputNumberFromLabel(kOfxImageEffectSimpleSourceClipName));
    ASSERT_TRUE( node->getApp()->getProject()->connectNodes(0, generator, node) );
    const RoIMap nodeRoIs = regionsOfInterest(node);
    EXPECT_EQ( 0u, nodeRoIs.count( node->getEffectInstance() ) ) << "the effect has a RoI for its output";
    EXPECT_EQ( 1u, nodeRoIs.count( generator->getEffectInstance() ) );
    EXPECT_EQ( 1u, nodeRoIs.size() );

    node->destroyNode(true, false);
    generator->destroyNode(true, false);
}
