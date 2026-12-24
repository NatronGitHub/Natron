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

#ifndef NATRON_ENGINE_GPURENDERCUDA_H
#define NATRON_ENGINE_GPURENDERCUDA_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <memory>

#include "Engine/GPURender.h"

NATRON_NAMESPACE_ENTER

#ifdef NATRON_HAVE_CUDA
/**
 * @brief The CUDA backend (Linux and Windows; nothing is built on macOS, which has no CUDA): openfx's
 * HostSupportCUDA (ofxhCUDADevice.h, ofxhCUDARender.h), with the driver loaded at run time.
 * - Devices: those CUDA enumerates (after CUDA_VISIBLE_DEVICES), MIG instances included, each stored in the
 *   Preferences by its UUID ("GPU-..."); no fallback match: a UUID that is gone is a warning; the other stored
 *   devices render, or the default device (the first in CUDA's order) when none of them is left.
 * - Queues: a frame's CUDA::Stream on the frame's device; the device's primary context is current during the actions
 *   (the session) and on the threads of the multi-thread suite (threadScope()).
 * - A sticky error (the device's context is unusable, e.g. after a faulty kernel) disables the device for the
 *   session (deviceFailed()).
 **/
std::unique_ptr<GPUBufferBackend> createCUDABackend();

/// The tests' fake driver: the loader of the CUDA driver functions for the next GPUApiBackend::probe() of the CUDA
/// backend (OFX::Host::CUDA::Hooks::getProcAddress); an empty function: the CUDA driver's
void setCUDAProcAddressForTests(const std::function<void* (const char* name)>& getProcAddress);
#endif

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_GPURENDERCUDA_H
