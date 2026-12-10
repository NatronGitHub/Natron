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

#ifndef NATRON_ENGINE_GPURENDERMETAL_H
#define NATRON_ENGINE_GPURENDERMETAL_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include "Engine/GPURender.h"

NATRON_NAMESPACE_ENTER

#ifdef NATRON_HAVE_METAL
/**
 * @brief Metal as a GPU API (GPURender.h), macOS only, on openfx HostSupport's Metal component: its devices are those of
 * MTLCopyAllDevices() (the system default device first), identified by "metal:<registryID>:<name>", each a HostSupport
 * Metal Device created on first use, with its unbounded pool of command queues; its renders are HostSupport's Metal
 * RenderSession, with Metal buffers, or Metal textures when the plug-in only has those or when "Prefer Metal textures"
 * is on (Settings::isMetalTexturesPreferred()), and an Objective-C autorelease pool on each thread that renders.
 * The component's headers are plain C++: this file is too.
 **/
std::unique_ptr<GPUBufferBackend> createMetalBackend();

/// The largest Metal texture (16384 x 16384 on the GPUs of the Macs, as HostSupport's): a larger output, or a larger
/// input rendered before the action (GPURenderGeometry::maxInputSize), renders with Metal buffers, if the plug-in has
/// them
constexpr int kMetalMaxTextureSize = 16384;

/// The key of a Metal device in the Preferences: "metal:<registryID, hexadecimal>:<name>"
std::string metalDeviceKey(unsigned long long registryID, const std::string& name);

/// The fallback of a stored key whose registryID isn't found (registryID is "global to all tasks", MTLDevice.h, but
/// isn't documented as kept across a restart): the device of the same name
bool metalKeyMatchesByName(const std::string& deviceName, const std::string& key);
#endif

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_GPURENDERMETAL_H
