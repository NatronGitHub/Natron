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

#include "GPUOnlyInChain.h"

#include <array>
#include <map>
#include <optional>

#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPURender.h"
#include "Engine/Node.h"

NATRON_NAMESPACE_ENTER

std::vector<GPUApiSet>
gpuOnlyInChainApis(const std::vector<GPUChainNode>& nodes)
{
    const std::size_t n = nodes.size();
    std::vector<std::vector<int> > readers(n);
    std::vector<std::size_t> inputsLeft(n);
    std::vector<int> order; // the inputs of a node before it
    order.reserve(n);
    for (std::size_t i = 0; i < n; ++i) {
        inputsLeft[i] = nodes[i].inputs.size();
        for (const GPUChainNode::Input& input : nodes[i].inputs) {
            readers[input.node].push_back( static_cast<int>(i) );
        }
        if (inputsLeft[i] == 0) {
            order.push_back( static_cast<int>(i) );
        }
    }

    // the APIs of each node that is placed; those of an onlyInChain node that have an image input
    std::vector<GPUApiSet> apis(n, 0);
    for (std::size_t k = 0; k < order.size(); ++k) {
        const int i = order[k];
        const GPUChainNode& node = nodes[i];
        GPUApiSet images = 0;
        for (const GPUChainNode::Input& input : node.inputs) {
            if (input.isImage) {
                images |= apis[input.node];
            }
        }
        apis[i] = node.onlyInChain ? (node.apis & images) : node.apis;
        for (int reader : readers[i]) {
            if (--inputsLeft[reader] == 0) {
                order.push_back(reader);
            }
        }
    }

    // then only those that also have a reader: the readers of a node come after it in order
    for (std::vector<int>::const_reverse_iterator it = order.rbegin(); it != order.rend(); ++it) {
        if (nodes[*it].onlyInChain) {
            GPUApiSet read = 0;
            for (int reader : readers[*it]) {
                read |= apis[reader];
            }
            apis[*it] &= read;
        }
    }

    return apis;
}

bool
mustBeCached(const Node& node,
             const ParallelRenderArgs& args)
{
    return node.isForceCachingEnabled() || (args.visitsCount > 1);
}

GPUApiSet
usableGPUApis(const EffectInstance& effect,
              GPUApi* first)
{
    const NodePtr node = effect.getNode();
    const ParallelRenderArgsPtr args = effect.getParallelRenderArgsTLS();
    if (!node || !args) {
        return 0;
    }
    const bool canCPU = effect.canRenderOnCPU();
    if ( canCPU && mustBeCached(*node, *args) ) {
        return 0;
    }
    std::array<GPUApiLevels, kGPUApiCount> levels;
    for (GPUApi api : gpuApis()) {
        GPUApiLevels& l = levels[static_cast<int>(api)];
        l = node->getGPUApiLevels(api);
        if (api == GPUApi::OpenGL) {
            l.device = !node->hasOpenGLContextAttachFailed();
        } else {
            const GPUApiBackend* backend = appPTR->getGPUBackend(api);
            l.device = backend && backend->hasFrameDevice();
        }
    }
    GPUApiSet ret = 0;
    while ( const std::optional<GPUApi> api = chooseGPUApi(args->gpuApiOrder, levels, ret, canCPU).api ) {
        if (!ret && first) {
            *first = *api;
        }
        ret |= gpuApiBit(*api);
    }

    return ret;
}

namespace {
/// A frame and view of a node in a request
struct RequestEntry
{
    double time;
    FrameViewRequest* request;
    bool canRenderOnCPU;
    GPUApi firstApi; ///< the first API that it may use, if any (usableGPUApis())
};
} // anon namespace

const FrameViewRequest*
skipIdentities(const FrameRequestMap& request,
               const FrameViewInput& input)
{
    const FrameViewInput* at = &input;
    std::size_t identities = 0;
    for (;;) {
        const FrameRequestMap::const_iterator node = request.find(at->node);
        if ( node == request.end() ) {
            return nullptr;
        }
        const NodeFrameViewRequestData::const_iterator found = node->second->frames.find( FrameViewPair{at->time, at->view} );
        if ( found == node->second->frames.end() ) {
            return nullptr;
        }
        if (!found->second.globalData.isIdentity) {
            return &found->second;
        }
        // (the count: only against a broken graph, a node that is the identity of itself at two times in turn)
        if ( found->second.inputs.empty() || (++identities > 100000) ) {
            return nullptr;
        }
        at = &found->second.inputs.front();
    }
}

void
applyGPUOnlyInChain(const FrameRequestMap& request)
{
    std::vector<bool> nodeOnlyInChain;
    nodeOnlyInChain.reserve( request.size() );
    bool any = false;
    for (const FrameRequestMap::value_type& r : request) {
        nodeOnlyInChain.push_back( r.first->isGPUOnlyInChain() );
        any = any || nodeOnlyInChain.back();
    }
    if (!any) {
        return;
    }

    std::vector<GPUChainNode> nodes;
    std::vector<RequestEntry> entries;
    std::map<const FrameViewRequest*, int> indices;
    std::size_t r = 0;
    for (const FrameRequestMap::value_type& nodeRequest : request) {
        const bool onlyInChain = nodeOnlyInChain[r++];
        const EffectInstancePtr effect = nodeRequest.first->getEffectInstance();
        if (!effect) {
            continue; // destroyed during the render (Node::destroyNode())
        }
        GPUChainNode node;
        node.onlyInChain = onlyInChain;
        GPUApi first = GPUApi::OpenGL;
        node.apis = usableGPUApis(*effect, &first);
        if (!onlyInChain && node.apis) {
            node.apis = gpuApiBit(first);
        }
        const bool canCPU = effect->canRenderOnCPU();
        for (NodeFrameViewRequestData::value_type& frame : nodeRequest.second->frames) {
            if (frame.second.globalData.isIdentity) {
                continue;
            }
            indices[&frame.second] = static_cast<int>( nodes.size() );
            nodes.push_back(node);
            entries.push_back( RequestEntry{frame.first.time, &frame.second, canCPU, first} );
        }
    }

    std::vector<int> timesRead(nodes.size(), 0);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        for (const FrameViewInput& input : entries[i].request->inputs) {
            const std::map<const FrameViewRequest*, int>::const_iterator found = indices.find( skipIdentities(request, input) );
            if ( found == indices.end() ) {
                continue;
            }
            const RequestEntry& upstream = entries[found->second];
            if ( (upstream.time != entries[i].time) && upstream.canRenderOnCPU ) {
                // asked at another time than its reader's: on the CPU, to be cached (renderRoI())
                nodes[found->second].apis = 0;
            }
            timesRead[found->second] += input.severalInputs ? 2 : 1;
            nodes[i].inputs.push_back( GPUChainNode::Input{found->second, input.isImage} );
        }
    }
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if ( nodes[i].onlyInChain && (timesRead[i] > 1) ) {
            // read several times through a Dot or a disabled node, which visitsCount doesn't know: on the CPU,
            // where the image can be cached, instead of one GPU render per reader
            nodes[i].apis = 0;
        }
    }

    const std::vector<GPUApiSet> apis = gpuOnlyInChainApis(nodes);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        if (!nodes[i].onlyInChain) {
            continue;
        }
        GPUOnlyInChain& answer = entries[i].request->gpuOnlyInChain;
        answer.applies = true;
        answer.apis = apis[i];
        if (nodes[i].apis && !apis[i]) {
            answer.refused = entries[i].firstApi;
        }
    }
}

NATRON_NAMESPACE_EXIT
