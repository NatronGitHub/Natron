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

#ifndef NATRON_ENGINE_GPUONLYINCHAIN_H
#define NATRON_ENGINE_GPUONLYINCHAIN_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include "Engine/EngineFwd.h"
#include "Engine/GPUApiOrder.h"
#include "Engine/ParallelRenderArgs.h"

NATRON_NAMESPACE_ENTER

/**
 * @file
 * @brief Renders on the GPU only between nodes that render there (kNatronOfxImageEffectPropGPUOnlyInChain, ofxNatron.h).
 *
 * The images go through RAM between a node on the CPU and one on the GPU, and, except with OpenGL (GPUChain.h), between two
 * nodes on the GPU. A plug-in whose CPU render
 * costs less than these copies (a merge, a crop) sets the property: its node then renders with a GPU API only if one of
 * its image inputs and one of its readers render with this API, directly or through other such nodes.
 * ParallelRenderArgsSetter::updateNodesRequest() applies the rule to a frame after its request pass, and renderRoI()
 * reads the answer (FrameViewRequest::gpuOnlyInChain).
 * See Documentation/source/maintainers/rendering.rst, "GPU only between GPU nodes".
 */

/// A node at a time and view in the graph that gpuOnlyInChainApis() solves
struct GPUChainNode
{
    struct Input
    {
        int node;     ///< the index of the node read
        bool isImage; ///< false if the image is only read as a mask
    };

    /// The rule applies to it: else it is placed, and its API is known
    bool onlyInChain = false;
    /// The APIs that it may use if onlyInChain, else the one that it renders with (none: the CPU)
    GPUApiSet apis = 0;
    std::vector<Input> inputs;
};

/**
 * @brief For each node, the APIs that satisfy the rule if it is onlyInChain (none: it renders on the CPU), else its apis.
 * Two passes, each visiting a connection once, for all the APIs together: from the sources, the nodes with an image
 * input that renders with the API, directly or through such nodes; then, among them, from the root, those with a reader
 * that does. The result doesn't depend on the order of nodes. The nodes of a cycle, which a graph doesn't have, and those
 * downstream of it get none.
 **/
std::vector<GPUApiSet> gpuOnlyInChainApis(const std::vector<GPUChainNode>& nodes);

/// The image of a render of node is for several renders of its readers, or its caching is forced: it must be cached, which
/// GPU renders aren't, so the node renders on the CPU if it can. So does one asked at another time than its reader's
bool mustBeCached(const Node& node, const ParallelRenderArgs& args);

/**
 * @brief The APIs that a render of effect may use if it is asked at the time of its reader, whatever the nodes around it:
 * in its GPU API order, supported by the instance, enabled, and none if it must be cached (GPU renders aren't) and can
 * render on the CPU. *first (if not null): the first of them in the order. Known before the render: not what depends on
 * it (the size of the image, the planes asked, a device lost in this frame).
 **/
GPUApiSet usableGPUApis(const EffectInstance& effect, GPUApi* first = nullptr);

/// The frame and view of request that input gives its image from: itself, or the first one upstream that isn't an identity
/// (a disabled node, a Dot). Null if there is none.
const FrameViewRequest* skipIdentities(const FrameRequestMap& request, const FrameViewInput& input);

/// Applies the rule to the frames and views of request, on the thread whose render args the nodes have. Does nothing if it
/// applies to none of its nodes (Node::isGPUOnlyInChain()).
void applyGPUOnlyInChain(const FrameRequestMap& request);

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_GPUONLYINCHAIN_H
