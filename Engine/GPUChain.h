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

#ifndef NATRON_ENGINE_GPUCHAIN_H
#define NATRON_ENGINE_GPUCHAIN_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <optional>
#include <string>

#include "Engine/EngineFwd.h"
#include "Engine/GPUApiOrder.h"

NATRON_NAMESPACE_ENTER

/*
 * Chains of GPU renders: between two connected nodes that render with OpenGL, the image stays on the GPU. The render of
 * the second node (the consumer) says in RenderRoIArgs::gpuTarget how it takes its inputs; renderRoI() of the first one
 * (the producer) decides whether it keeps its output there (an Image with a GPU image and no pixels in RAM) or copies it
 * to RAM. What needs the pixels in RAM later calls OpenGLFrameLease::ensureRAM().
 */

/// Why an image isn't given on the GPU to the next node, when both plug-ins have a GPU render and at least one of the
/// nodes uses it: the reason= of the "GPU chain broken" lines (logGPUChainBroken())
enum class GPUChainBreak
{
    OtherAPI,         ///< the two nodes render with different GPU APIs
    APINotChainedYet, ///< both with CUDA, Metal or OpenCL, which Natron doesn't chain yet
    PlannedCPU,       ///< a node renders on the CPU: its GPU API order, a setting, a limit of the GPU...
    Declined,         ///< a node renders on the CPU: the plug-in has no GPU render for its present settings
    Failed,           ///< a node renders on the CPU: its GPU render failed
    NoContext,        ///< a node renders on the CPU: it got no OpenGL context (a render that may not wait for one)
    InputBusy,        ///< a node renders on the CPU: its OpenGL render needed an input that another thread was using
    ForceCaching,     ///< a node renders on the CPU, to be cached: "Force caching"
    SeveralReaders,   ///< a node renders on the CPU, to be cached: several nodes read it
    NotBetweenGPUNodes, ///< a node renders on the CPU: it uses the GPU only between nodes that do (GPUOnlyInChain.h)
    OtherTime,        ///< the image is read at another time than the render's (on the CPU, to be cached)
    HostMask,         ///< Natron applies the mask of a node, in RAM
    HostMix,          ///< Natron applies the mix of a node, in RAM
    HostChannels,     ///< Natron copies the channels that a node doesn't process, in RAM
    Planes,           ///< several planes
    Components,       ///< the image is converted to other components, in RAM
    Depth,            ///< the image is converted to another bit depth, in RAM
    PaintStroke,      ///< a paint stroke in progress: only a part of the image is rendered
    NoWait,           ///< a render that may not wait for an OpenGL context (e.g. on the main thread)
    Budget,           ///< the images kept on the device already take all the memory that they may
    Cached            ///< the image comes from the RAM cache
};

/// "other-api", "api-not-chained-yet", "planned-cpu"...
const char* gpuChainBreakName(GPUChainBreak reason);

/// How a render takes the image of one of its inputs (RenderRoIArgs::gpuTarget)
struct GPUTarget
{
    /// the node that reads the image, for the log
    std::string consumer;
    /// the GPU API that it renders with, not set if it renders on the CPU
    std::optional<GPUApi> api;
    /// why it takes this image in RAM, whatever the node that makes it does
    std::optional<GPUChainBreak> broken;
    /// the first step that Natron does in RAM after the consumer's render (EffectInstance::stepInRAMAfterRender()), which
    /// reads some of its inputs
    std::optional<GPUChainBreak> hostStep;
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_GPUCHAIN_H
