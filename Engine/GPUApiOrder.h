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

#ifndef NATRON_ENGINE_GPUAPIORDER_H
#define NATRON_ENGINE_GPUAPIORDER_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <array>
#include <string>
#include <vector>

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/// The GPU APIs, in the default order in which a node tries them when its plug-in supports several (GPUApiOrder)
enum class GPUApi
{
    Metal = 0,
    CUDA,
    OpenCL,
    OpenGL
};

constexpr int kGPUApiCount = 4;

/// a set of GPUApi, bit (1 << api)
typedef unsigned int GPUApiSet;

inline GPUApiSet
gpuApiBit(GPUApi api)
{
    return 1u << static_cast<unsigned int>(api);
}

/// "Metal", "CUDA", "OpenCL", "OpenGL"
const char* gpuApiName(GPUApi api);

/// all the APIs, in their default order
const std::array<GPUApi, kGPUApiCount>& gpuApis();

/// the names of the APIs of apis, in their order (gpuApis()), for a message: "CUDA", "Metal or OpenCL",
/// "Metal, CUDA or OpenGL"; "" if none
std::string gpuApiNames(GPUApiSet apis);

/**
 * @brief The GPU API order of a node: the APIs in the order in which it tries them, and those that it may use
 * (GPUApiList::order()).
 *
 * It is stored as a readable list, the same on every OS: "OpenCL,OpenGL,CPU,CUDA,Metal" (the functions of the
 * GPUApiList namespace), in the Preferences (gpuAPIOrder), per plug-in (pluginGPUAPIOrder) and per node (gpuAPIOrder).
 **/
struct GPUApiOrder
{
    /// all the APIs, those that may be used first
    std::array<GPUApi, kGPUApiCount> apis = { { GPUApi::Metal, GPUApi::CUDA, GPUApi::OpenCL, GPUApi::OpenGL } };
    /// the number of APIs that may be used
    int used = kGPUApiCount;

    /// whether api may be used
    bool allows(GPUApi api) const;
};

/// Where the GPU API order of a node comes from, the most specific first: the first one that is set replaces the others
enum class GPUApiOrderLevel
{
    Node,
    Plugin,
    Preferences
};

/// The stored form of a GPUApiOrder
namespace GPUApiList {
/// the entry of the CPU, "CPU"
extern const char* const kCPU;

/// the default list: gpuApis(), then the CPU
std::string defaultList();

/**
 * @brief The entries of a stored list, completed: every API and the CPU, once each (the first time counts), with their
 * usual case. An entry that isn't known (an API of another version of Natron) is kept in its place. The CPU, if it is
 * missing, comes after the last entry, and an API that is missing comes last: a list names the APIs that may be used. An empty list is the default one.
 **/
std::vector<std::string> entries(const std::string& list);

/// entries joined with commas
std::string join(const std::vector<std::string>& entries);

/**
 * @brief The order of a stored list (entries(), without those that aren't known), for a node whose plug-in can render on
 * the CPU or not (EffectInstance::canRenderOnCPU()): the APIs below the CPU are not used if it can. If it can't, the CPU
 * is skipped: the APIs above it, then those below it. An API that list doesn't name is not used in both cases.
 **/
GPUApiOrder order(const std::string& list, bool canRenderOnCPU);

/// What is wrong in a list given by a script, "" if nothing: an entry that isn't known, a repeated one, no CPU. An
/// empty list is accepted (the default, or the list of the level above).
std::string error(const std::string& list);

/// The list of a plug-in in the lines "<plug-in ID>=<list>" of the setting pluginGPUAPIOrder, "" if it has none
std::string ofPlugin(const std::string& lines, const std::string& pluginID);

/// lines with list for pluginID (empty: without its line)
std::string withPlugin(const std::string& lines, const std::string& pluginID, const std::string& list);

/// error() for the lines of pluginGPUAPIOrder
std::string pluginsError(const std::string& lines);
} // namespace GPUApiList

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_GPUAPIORDER_H
