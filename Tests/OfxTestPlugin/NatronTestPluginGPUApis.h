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

#ifndef NATRON_TESTS_OFXTESTPLUGIN_NATRONTESTPLUGINGPUAPIS_H
#define NATRON_TESTS_OFXTESTPLUGIN_NATRONTESTPLUGINGPUAPIS_H

// The GPU APIs test plug-ins (NatronTestPluginGPUApis.cpp): what a render with one API gets, so that the files of the
// APIs that need an SDK or another language (Metal: a .mm file on macOS; CUDA: the driver API, loaded at run time) add
// their render to the plug-in (natronTestGPUApisMetal, natronTestGPUApisCUDA, set by a static initializer of their
// file). Without one, the plug-in doesn't declare that API.

#include <ofxCore.h>
#include <ofxGPURender.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

// The output value of each API (red, green and blue; alpha is the red of Source at the pixel, 1 if not connected),
// so that a test reads from the pixels which API rendered each node of a tree
#define kNatronTestGPUApisCPU 0.125f
#define kNatronTestGPUApisOpenGL 0.25f
#define kNatronTestGPUApisOpenCL 0.375f
#define kNatronTestGPUApisMetal 0.5f
#define kNatronTestGPUApisMetalTextures 0.625f
#define kNatronTestGPUApisCUDA 0.75f

// The width of the image with the parameter "wide": more than the largest texture of any OpenGL renderer
#define kNatronTestGPUApisWide 70000.

// The images of a GPU render action, RGBA float: data is the API's (a cl_mem, an id<MTLBuffer> or id<MTLTexture>, a
// CUDA device pointer), rowBytes as the image's kOfxImagePropRowBytes. in.data is null when Source isn't connected.
struct NatronTestGPUApisImage
{
    void* data = nullptr;
    OfxRectI bounds = {0, 0, 0, 0};
    int rowBytes = 0;
};

struct NatronTestGPUApisRender
{
    NatronTestGPUApisImage out;
    NatronTestGPUApisImage in;
    OfxRectI renderWindow = {0, 0, 0, 0};
    float value = 0.f;     // the value of the API (red, green, blue)
    void* queue = nullptr; // the API's queue or stream from the render arguments, if any
};

// a render with the API: fills out's render window with (value, value, value, the red of in at the pixel or 1)
typedef OfxStatus (*NatronTestGPUApisRenderFn)(const NatronTestGPUApisRender& render);

// The OpenCL render of the GPU APIs plug-ins, for the other test plug-ins of the bundle that render with OpenCL
// buffers: in an OpenCL render action whose arguments are inArgs, fills the render window of the output image with
// (value, value, value, 1), with the property, image effect and OpenCL program suites of the calling plug-in
// (programSuite may be null: the kernel is then built with clBuildProgram). Every render action of the bundle writes
// its output, as natronTestFillOutput() does on the CPU.
OfxStatus natronTestGPUApisFillOpenCLOutput(const OfxPropertySuiteV1* propSuite,
                                            const OfxImageEffectSuiteV1* effectSuite,
                                            const OfxOpenCLProgramSuiteV1* programSuite, OfxImageEffectHandle effect,
                                            OfxPropertySetHandle inArgs, float value);

// set by NatronTestPluginGPUApisMetal.mm (macOS): Metal buffers, and Metal textures (textures true)
extern OfxStatus (*natronTestGPUApisMetal)(const NatronTestGPUApisRender& render, bool textures);
// set by the CUDA part (NatronTestPluginGPUApisCUDA.cpp, Linux and Windows)
extern NatronTestGPUApisRenderFn natronTestGPUApisCUDA;
// called first on the thread of the multi-thread suite that fetches Source (threadedFetch) in a GPU render action, if
// set (by the CUDA part: it records the device whose context is current on that thread; a CPU render has none)
extern void (*natronTestGPUApisOnFetchThread)();
// set by NatronTestPluginGPUApisMetal.mm (macOS): autoreleases an object on the calling thread, outside any pool of the
// plug-in (counters "GPUApis.autoreleased" and "GPUApis.autoreleaseDrained"); called at the start of each GPU render
// action and on the thread that fetches Source (threadedFetch), so that a test sees whether the host's autorelease
// pools release what a GPU render autoreleases before the render ends
extern void (*natronTestGPUApisAutorelease)();

#endif // NATRON_TESTS_OFXTESTPLUGIN_NATRONTESTPLUGINGPUAPIS_H
