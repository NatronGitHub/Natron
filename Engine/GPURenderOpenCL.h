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

#ifndef NATRON_ENGINE_GPURENDEROPENCL_H
#define NATRON_ENGINE_GPURENDEROPENCL_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>

#include "Engine/GPURender.h"

NATRON_NAMESPACE_ENTER

#ifdef NATRON_HAVE_OPENCL
/**
 * @brief OpenCL as a GPU API (GPURender.h), on openfx HostSupport's OpenCL component: its devices are those of every
 * platform (the CPU ones greyed unless NATRON_OPENCL_ALLOW_CPU_DEVICE=1), identified by "opencl:<platform>:<device>",
 * one OpenCL context per device, created on first use, and its renders HostSupport's OpenCL RenderSession (buffers,
 * or OpenCL Images for a plug-in that only has those). The programs of OfxOpenCLProgramSuiteV1 are cached in the
 * per-user cache location ("OpenCL"), emptied by Clear all caches.
 **/
class OpenCLBackendBase
    : public GPUBufferBackend
{
public:
    OpenCLBackendBase()
        : GPUBufferBackend(GPUApi::OpenCL)
    {
    }

    /// OfxOpenCLProgramSuiteV1::compileProgram, for the OpenCL render of the calling thread
    virtual OfxStatus compileProgram(const char* source, int optional, void* result) = 0;
};

std::unique_ptr<GPUBufferBackend> createOpenCLBackend();

/// for the tests: gives the OpenCL functions by name from the next AppManager::reprobeGPUApi(GPUApi::OpenCL) on
/// (OFX::Host::OpenCL::Hooks::getProcAddress); an empty function: the OpenCL loader's
void setOpenCLProcAddressForTests(const std::function<void* (const char* name)>& getProcAddress);
#endif

/// OfxOpenCLProgramSuiteV1::compileProgram (OfxHost::compileOpenCLProgram()): kOfxStatFailed (or kOfxStatReplyDefault
/// if optional) outside an OpenCL render, or in a build without OpenCL
OfxStatus compileOpenCLProgram(const char* source, int optional, void* result);

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_GPURENDEROPENCL_H
