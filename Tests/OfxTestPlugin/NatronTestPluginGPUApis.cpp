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

// The GPU APIs test plug-ins (Tests/GPURender_Test.cpp, Tests/OpenCLRender_Test.cpp): generators with an optional
// Source, RGBA float, that render with the CPU, OpenGL, OpenCL buffers, and Metal (buffers and textures) or CUDA when
// their part of the plug-in is built (NatronTestPluginGPUApis.h). The output is (v, v, v, a): v is the value of the
// API that rendered (kNatronTestGPUApis*), a the red of Source at the pixel (1 if Source isn't connected), so that the
// pixels of a tree say which API rendered each node and the one upstream of it.
// - net.natron.test.GPUApis: kOfxImageEffectPropCPURenderSupported "true";
// - net.natron.test.GPUApisNoCPU: kOfxImageEffectPropCPURenderSupported "false" (it can't render on the CPU);
// - net.natron.test.GPUApisNoCUDAStream: kOfxImageEffectPropCudaStreamSupported "false" (CUDA without a stream);
// - net.natron.test.GPUApisNoCPUNoGL: CPU "false" and no OpenGL (a plug-in that only renders with a buffer API);
// - net.natron.test.GPUApisNoCPUTiles: GPUApisNoCPUNoGL with kOfxImageEffectPropSupportsTiles 1 (the others render
//   their whole region of definition), so that with fetchWindow, a window of a larger cached Source gives it padded
//   rows (Tests/CUDARender_Test.cpp, Tests/OpenCLRender_Test.cpp);
// - net.natron.test.GPUApisCUDAOnly: CPU "false" and CUDA only, where it is built (Linux and Windows): the host offers
//   it only while it has a CUDA device (Tests/CUDARender_Test.cpp);
// - net.natron.test.GPUApisOtherOSOnly: CPU "false" and only the buffer API that Natron doesn't build on this OS: never
//   offered, its nodes from a project fail to render (Tests/OfxCPURenderSupport_Test.cpp);
// - net.natron.test.GPUApisDescribeRefused: refuses to be described (kOfxStatErrMissingHostFeature), as a plug-in that
//   can't work without a GPU API that the host lacks may do: the scan leaves it out, and the placeholder of its nodes
//   says why (Tests/OfxCPURenderSupport_Test.cpp);
// - net.natron.test.GPUApisInChain: as GPUApis, and renders on the GPU only between GPU effects
//   (kNatronOfxImageEffectPropGPUOnlyInChain 1, Tests/GPUOnlyInChain_Test.cpp), unless its parameter inChain is off,
//   which changes the property of the instance. Two more optional clips, whose images it doesn't fetch: Other and Mask,
//   a mask. Its parameter noGPU takes the GPU render support away from the instance. Counter
//   "<label>.hostHasInChain": 1 if the host took the property when it described the plug-in, else 0;
// - net.natron.test.GPUApisInChainNoCPU: GPUApisInChain with CPU "false".
// Each but GPUApisNoCPUNoGL, GPUApisNoCPUTiles, GPUApisCUDAOnly and GPUApisOtherOSOnly also declares the buffer API
// that Natron doesn't build on this OS (CUDA on macOS, Metal on the others), which it never renders with;
// GPUApisNoCPUNoGL and GPUApisNoCPUTiles declare only the APIs of this OS, as plug-ins built per OS often do.
// Parameters: failOpenGL, failOpenCL, failMetal, failCUDA (the render with that API returns kOfxStatGPURenderFailed),
// outOfMemory (a render with any GPU API returns kOfxStatGPUOutOfMemory: counter "<label>.outOfMemory.<api>"),
// threadedFetch (Source is fetched by thread 0 of 2 of the multi-thread suite, a spawned thread unless the host runs
// them on the calling thread: counter "GPUApis.fetchOnSpawnedThread"), lateFetch (no region of Source in
// getRegionsOfInterest: Natron renders Source during the render action, nested in it), fetchWindow (Source is fetched
// with the render window as its region, clipGetImage's optional bounds, at render scale 1: Natron gives that part of
// a larger cached image, whose rows are padded; not with threadedFetch, which fetches the whole Source), leftHalfOnly
// (a render with a buffer API writes only the left half of the render window, the columns x1 to (x1 + x2) / 2: the
// host clears the output, so that the pixels of the window that the plug-in does not write are 0), ignoreFetchFailure
// (a failed fetch of Source is counted, then the plug-in renders as without Source and returns kOfxStatOK, as a
// plug-in that treats a missing input as black may do), failAttach (kOfxActionOpenGLContextAttached returns
// kOfxStatFailed: counter "<label>.attach"), wide (without Source, an image wider than any OpenGL texture).
// Counters ("<label>.<api>", the label GPUApis, GPUApisNoCPU, GPUApisNoCUDAStream, GPUApisNoCPUNoGL,
// GPUApisNoCPUTiles, GPUApisCUDAOnly, GPUApisOtherOSOnly, GPUApisInChain or GPUApisInChainNoCPU, the API CPU, OpenGL, OpenCL, Metal, MetalTextures or
// CUDA): the render actions with that API; "<label>.failed.<api>": those that failed as asked; "<label>.fetchFailed".
// The OpenCL kernel is built with the host's OfxOpenCLProgramSuiteV1 when it has one, else with clBuildProgram; the
// OpenCL library is loaded at run time (no SDK).

#include "NatronTestPluginGPUApis.h"

#include <cstdint>
#include <cstring>
#include <mutex>
#include <string>
#include <thread>

#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#ifdef __APPLE__
#define GL_SILENCE_DEPRECATION
#include <OpenGL/gl.h>
#else
#include <GL/gl.h>
#endif

#include <ofxCore.h>
#include <ofxGPURender.h>
#include <ofxImageEffect.h>
#include <ofxMultiThread.h>
#include <ofxNatron.h>
#include <ofxParam.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

OfxStatus (*natronTestGPUApisMetal)(const NatronTestGPUApisRender& render, bool textures) = nullptr;
NatronTestGPUApisRenderFn natronTestGPUApisCUDA = nullptr;
void (*natronTestGPUApisOnFetchThread)() = nullptr;
void (*natronTestGPUApisAutorelease)() = nullptr;

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;
const OfxParameterSuiteV1* gParamSuite = 0;
const OfxMultiThreadSuiteV1* gThreadSuite = 0;
const OfxOpenCLProgramSuiteV1* gProgramSuite = 0;

// ---- OpenCL, loaded at run time ----
#ifdef _WIN32
#define NATRON_CL_CALL __stdcall
#else
#define NATRON_CL_CALL
#endif
typedef std::int32_t cl_int;
typedef std::uint32_t cl_uint;
typedef void* cl_mem;
#define NATRON_CL_QUEUE_CONTEXT 0x1090
#define NATRON_CL_QUEUE_DEVICE 0x1091

struct OpenCLFunctions
{
    bool ok = false;
    void* (NATRON_CL_CALL* createKernel)(void*, const char*, cl_int*) = nullptr;
    cl_int (NATRON_CL_CALL* setKernelArg)(void*, cl_uint, size_t, const void*) = nullptr;
    cl_int (NATRON_CL_CALL* enqueueNDRangeKernel)(void*, void*, cl_uint, const size_t*, const size_t*, const size_t*, cl_uint, const void*, void*) = nullptr;
    cl_int (NATRON_CL_CALL* releaseKernel)(void*) = nullptr;
    cl_int (NATRON_CL_CALL* releaseProgram)(void*) = nullptr;
    cl_int (NATRON_CL_CALL* getCommandQueueInfo)(void*, cl_uint, size_t, void*, size_t*) = nullptr;
    void* (NATRON_CL_CALL* createProgramWithSource)(void*, cl_uint, const char**, const size_t*, cl_int*) = nullptr;
    cl_int (NATRON_CL_CALL* buildProgram)(void*, cl_uint, const void*, const char*, void*, void*) = nullptr;
};

const OpenCLFunctions&
openCL()
{
    static OpenCLFunctions f;
    static std::once_flag once;

    std::call_once(once, [] {
#if defined(_WIN32)
        HMODULE lib = LoadLibraryExA("OpenCL.dll", NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto sym = [lib](const char* name) { return lib ? (void*)GetProcAddress(lib, name) : nullptr; };
#else
#if defined(__APPLE__)
        void* lib = dlopen("/System/Library/Frameworks/OpenCL.framework/OpenCL", RTLD_NOW | RTLD_LOCAL);
#else
        void* lib = dlopen("libOpenCL.so.1", RTLD_NOW | RTLD_LOCAL);
        if (!lib) {
            lib = dlopen("libOpenCL.so", RTLD_NOW | RTLD_LOCAL);
        }
#endif
        const auto sym = [lib](const char* name) { return lib ? dlsym(lib, name) : nullptr; };
#endif
        f.createKernel = (decltype(f.createKernel))sym("clCreateKernel");
        f.setKernelArg = (decltype(f.setKernelArg))sym("clSetKernelArg");
        f.enqueueNDRangeKernel = (decltype(f.enqueueNDRangeKernel))sym("clEnqueueNDRangeKernel");
        f.releaseKernel = (decltype(f.releaseKernel))sym("clReleaseKernel");
        f.releaseProgram = (decltype(f.releaseProgram))sym("clReleaseProgram");
        f.getCommandQueueInfo = (decltype(f.getCommandQueueInfo))sym("clGetCommandQueueInfo");
        f.createProgramWithSource = (decltype(f.createProgramWithSource))sym("clCreateProgramWithSource");
        f.buildProgram = (decltype(f.buildProgram))sym("clBuildProgram");
        f.ok = f.createKernel && f.setKernelArg && f.enqueueNDRangeKernel && f.releaseKernel && f.releaseProgram &&
               f.getCommandQueueInfo && f.createProgramWithSource && f.buildProgram;
    });

    return f;
}

const char* const kKernelSource =
    "__kernel void natronTestGPUApis(__global float4* out, int ox1, int oy1, int ostride,\n"
    "                                __global const float4* in, int hasIn, int ix1, int iy1, int ix2, int iy2,\n"
    "                                int istride, int rx1, int ry1, float value)\n"
    "{\n"
    "    const int x = (int)get_global_id(0) + rx1;\n"
    "    const int y = (int)get_global_id(1) + ry1;\n"
    "    float a = 1.0f;\n"
    "    if (hasIn) {\n"
    "        a = (x >= ix1 && x < ix2 && y >= iy1 && y < iy2) ? in[(y - iy1) * istride + (x - ix1)].x : 0.0f;\n"
    "    }\n"
    "    out[(y - oy1) * ostride + (x - ox1)] = (float4)(value, value, value, a);\n"
    "}\n";

OfxStatus
renderOpenCL(const NatronTestGPUApisRender& r,
             const OfxOpenCLProgramSuiteV1* programSuite)
{
    const OpenCLFunctions& cl = openCL();

    if (!cl.ok || !r.queue || !r.out.data) {
        return kOfxStatFailed;
    }
    void* program = nullptr;
    if (programSuite) {
        if ( (programSuite->compileProgram(kKernelSource, 0, &program) != kOfxStatOK) || !program ) {
            return kOfxStatFailed;
        }
    } else {
        void* context = nullptr;
        void* device = nullptr;
        if ( (cl.getCommandQueueInfo(r.queue, NATRON_CL_QUEUE_CONTEXT, sizeof(context), &context, nullptr) != 0) ||
             (cl.getCommandQueueInfo(r.queue, NATRON_CL_QUEUE_DEVICE, sizeof(device), &device, nullptr) != 0) ) {
            return kOfxStatFailed;
        }
        cl_int err = 0;
        const char* src = kKernelSource;
        program = cl.createProgramWithSource(context, 1, &src, nullptr, &err);
        if (!program || err) {
            return kOfxStatFailed;
        }
        if (cl.buildProgram(program, 1, &device, "", nullptr, nullptr) != 0) {
            cl.releaseProgram(program);

            return kOfxStatFailed;
        }
    }
    cl_int err = 0;
    void* kernel = cl.createKernel(program, "natronTestGPUApis", &err);
    OfxStatus stat = kOfxStatFailed;
    if (kernel && !err) {
        cl_mem out = (cl_mem)r.out.data;
        cl_mem in = r.in.data ? (cl_mem)r.in.data : out;
        const int hasIn = r.in.data ? 1 : 0;
        const int ostride = r.out.rowBytes / 16, istride = r.in.rowBytes / 16;
        cl_uint i = 0;
        bool ok = true;
        const auto arg = [&](size_t size, const void* value) {
            ok = ok && (cl.setKernelArg(kernel, i++, size, value) == 0);
        };
        arg(sizeof(cl_mem), &out);
        arg(sizeof(int), &r.out.bounds.x1);
        arg(sizeof(int), &r.out.bounds.y1);
        arg(sizeof(int), &ostride);
        arg(sizeof(cl_mem), &in);
        arg(sizeof(int), &hasIn);
        arg(sizeof(int), &r.in.bounds.x1);
        arg(sizeof(int), &r.in.bounds.y1);
        arg(sizeof(int), &r.in.bounds.x2);
        arg(sizeof(int), &r.in.bounds.y2);
        arg(sizeof(int), &istride);
        arg(sizeof(int), &r.renderWindow.x1);
        arg(sizeof(int), &r.renderWindow.y1);
        arg(sizeof(float), &r.value);
        const size_t global[2] = { (size_t)(r.renderWindow.x2 - r.renderWindow.x1), (size_t)(r.renderWindow.y2 - r.renderWindow.y1) };
        // (the plug-in "SHOULD NOT" wait for its kernels: the host does, ofxGPURender.h)
        if ( ok && ( (global[0] == 0) || (global[1] == 0) ||
                     (cl.enqueueNDRangeKernel(r.queue, kernel, 2, nullptr, global, nullptr, 0, nullptr, nullptr) == 0) ) ) {
            stat = kOfxStatOK;
        }
        cl.releaseKernel(kernel);
    }
    cl.releaseProgram(program);

    return stat;
}

// ---- the plug-in ----
OfxImageClipHandle
getClip(OfxImageEffectHandle effect,
        const char* name)
{
    OfxImageClipHandle clip = 0;

    gEffectSuite->clipGetHandle(effect, name, &clip, 0);

    return clip;
}

bool
boolParam(OfxImageEffectHandle effect,
          const char* name)
{
    OfxParamSetHandle params = 0;
    OfxParamHandle param = 0;
    int value = 0;

    if ( (gEffectSuite->getParamSet(effect, &params) == kOfxStatOK) &&
         (gParamSuite->paramGetHandle(params, name, &param, 0) == kOfxStatOK) ) {
        gParamSuite->paramGetValue(param, &value);
    }

    return value != 0;
}

NatronTestGPUApisImage
imageOf(OfxPropertySetHandle image)
{
    NatronTestGPUApisImage ret;

    if (image) {
        gPropSuite->propGetPointer(image, kOfxImagePropData, 0, &ret.data);
        gPropSuite->propGetIntN(image, kOfxImagePropBounds, 4, &ret.bounds.x1);
        gPropSuite->propGetInt(image, kOfxImagePropRowBytes, 0, &ret.rowBytes);
    }

    return ret;
}

struct ThreadedFetch
{
    OfxImageClipHandle clip;
    OfxTime time;
    OfxPropertySetHandle image;
    std::thread::id actionThread;
    bool gpu; // the fetch of a GPU render action (natronTestGPUApisAutorelease)
};

// thread 0 fetches; with 2 threads it is a spawned one (the host runs the last one on the calling thread)
void
threadedFetch(unsigned int threadIndex,
              unsigned int /*threadMax*/,
              void* customArg)
{
    ThreadedFetch* f = (ThreadedFetch*)customArg;

    if (threadIndex != 0) {
        return;
    }
    natronTestSetCounter( "GPUApis.fetchOnSpawnedThread", std::this_thread::get_id() != f->actionThread ? 1 : 0 );
    if (natronTestGPUApisOnFetchThread && f->gpu) {
        natronTestGPUApisOnFetchThread();
    }
    if (natronTestGPUApisAutorelease && f->gpu) {
        natronTestGPUApisAutorelease();
    }

    if (gEffectSuite->clipGetImage(f->clip, f->time, 0, &f->image) != kOfxStatOK) {
        f->image = 0;
    }
}

// the Source image of the render (on a thread of the multi-thread suite if threadedFetch; of the render window only if
// fetchWindow), null if not connected; gpu: in a GPU render action
OfxStatus
fetchSource(OfxImageEffectHandle effect,
            OfxTime time,
            const OfxRectI& window,
            bool gpu,
            OfxPropertySetHandle* image)
{
    *image = 0;
    OfxImageClipHandle source = getClip(effect, kOfxImageEffectSimpleSourceClipName);
    int connected = 0;
    OfxPropertySetHandle clipProps = 0;
    if ( !source || (gEffectSuite->clipGetPropertySet(source, &clipProps) != kOfxStatOK) ) {
        return kOfxStatOK;
    }
    gPropSuite->propGetInt(clipProps, kOfxImageClipPropConnected, 0, &connected);
    if (!connected) {
        return kOfxStatOK;
    }
    if ( boolParam(effect, "threadedFetch") && gThreadSuite ) {
        ThreadedFetch f = { source, time, 0, std::this_thread::get_id(), gpu };
        if (gThreadSuite->multiThread(threadedFetch, 2, &f) != kOfxStatOK) {
            return kOfxStatFailed;
        }
        *image = f.image;
    } else {
        const OfxRectD region = { (double)window.x1, (double)window.y1, (double)window.x2, (double)window.y2 };
        const OfxRectD* bounds = boolParam(effect, "fetchWindow") ? &region : nullptr;
        if (gEffectSuite->clipGetImage(source, time, bounds, image) != kOfxStatOK) {
            *image = 0;
        }
    }

    return *image ? kOfxStatOK : kOfxStatErrMemory;
}

// the red of a CPU image at (x, y), 0 outside it
float
redAt(const NatronTestGPUApisImage& image,
      int x,
      int y)
{
    if ( !image.data || (x < image.bounds.x1) || (x >= image.bounds.x2) || (y < image.bounds.y1) || (y >= image.bounds.y2) ) {
        return 0.f;
    }

    return ( (const float*)( (const char*)image.data + (std::ptrdiff_t)(y - image.bounds.y1) * image.rowBytes ) )[4 * (x - image.bounds.x1)];
}

OfxStatus
render(const std::string& label,
       OfxImageEffectHandle effect,
       OfxPropertySetHandle inArgs)
{
    OfxTime time = 0.;
    OfxRectI window = {0, 0, 0, 0};
    int openGL = 0, openCL = 0, metal = 0, metalTextures = 0, cuda = 0;
    void* queue = nullptr;

    gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, &window.x1);
    gPropSuite->propGetInt(inArgs, kOfxImageEffectPropOpenGLEnabled, 0, &openGL);
    gPropSuite->propGetInt(inArgs, kOfxImageEffectPropOpenCLEnabled, 0, &openCL);
    gPropSuite->propGetInt(inArgs, kOfxImageEffectPropMetalEnabled, 0, &metal);
    gPropSuite->propGetInt(inArgs, kOfxImageEffectPropMetalTextureEnabled, 0, &metalTextures);
    gPropSuite->propGetInt(inArgs, kOfxImageEffectPropCudaEnabled, 0, &cuda);

    const char* api = openGL ? "OpenGL" : openCL ? "OpenCL" : metalTextures ? "MetalTextures" : metal ? "Metal" : cuda ? "CUDA" : "CPU";
    natronTestIncrementCounter(label + "." + api);
    const char* failParam = openGL ? "failOpenGL" : openCL ? "failOpenCL" : (metal || metalTextures) ? "failMetal" : cuda ? "failCUDA" : nullptr;
    if (failParam && natronTestGPUApisAutorelease) {
        natronTestGPUApisAutorelease();
    }
    if ( failParam && boolParam(effect, failParam) ) {
        natronTestIncrementCounter(label + ".failed." + api);

        return kOfxStatGPURenderFailed;
    }
    if ( failParam && boolParam(effect, "outOfMemory") ) {
        natronTestIncrementCounter(label + ".outOfMemory." + api);

        return kOfxStatGPUOutOfMemory;
    }

    OfxPropertySetHandle source = 0;
    OfxStatus stat = fetchSource(effect, time, window, failParam != nullptr, &source);
    if (stat != kOfxStatOK) {
        natronTestIncrementCounter(label + ".fetchFailed");
        if ( !boolParam(effect, "ignoreFetchFailure") ) {
            return stat;
        }
        source = 0;
    }

    NatronTestGPUApisRender r;
    r.in = imageOf(source);
    r.renderWindow = window;
    if (openGL) {
        // a CPU image in an OpenGL render (clipGetImage): its red at the bottom-left of the render window, into the
        // framebuffer the host bound
        const float a = source ? redAt(r.in, window.x1, window.y1) : 1.f;
        glClearColor(kNatronTestGPUApisOpenGL, kNatronTestGPUApisOpenGL, kNatronTestGPUApisOpenGL, a);
        glClear(GL_COLOR_BUFFER_BIT);
        glFinish();
        stat = kOfxStatOK;
    } else if (!openCL && !metal && !metalTextures && !cuda) {
        // the CPU
        OfxPropertySetHandle output = 0;
        stat = gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectOutputClipName), time, 0, &output);
        if (stat == kOfxStatOK) {
            r.out = imageOf(output);
            for (int y = window.y1; y < window.y2; ++y) {
                for (int x = window.x1; x < window.x2; ++x) {
                    if ( (x < r.out.bounds.x1) || (x >= r.out.bounds.x2) || (y < r.out.bounds.y1) || (y >= r.out.bounds.y2) ) {
                        continue;
                    }
                    float* pix = (float*)( (char*)r.out.data + (std::ptrdiff_t)(y - r.out.bounds.y1) * r.out.rowBytes ) + 4 * (x - r.out.bounds.x1);
                    pix[0] = pix[1] = pix[2] = kNatronTestGPUApisCPU;
                    pix[3] = source ? redAt(r.in, x, y) : 1.f;
                }
            }
            gEffectSuite->clipReleaseImage(output);
        }
    } else {
        // a buffer API: the output and Source are the API's images
        OfxPropertySetHandle output = 0;
        stat = gEffectSuite->clipGetImage(getClip(effect, kOfxImageEffectOutputClipName), time, 0, &output);
        if (stat == kOfxStatOK) {
            r.out = imageOf(output);
            if ( boolParam(effect, "leftHalfOnly") ) {
                r.renderWindow.x2 = r.renderWindow.x1 + (r.renderWindow.x2 - r.renderWindow.x1) / 2;
            }
            if (openCL) {
                gPropSuite->propGetPointer(inArgs, kOfxImageEffectPropOpenCLCommandQueue, 0, &queue);
                r.queue = queue;
                r.value = kNatronTestGPUApisOpenCL;
                stat = renderOpenCL(r, gProgramSuite);
            } else if (metal || metalTextures) {
                gPropSuite->propGetPointer(inArgs, kOfxImageEffectPropMetalCommandQueue, 0, &queue);
                r.queue = queue;
                r.value = metalTextures ? kNatronTestGPUApisMetalTextures : kNatronTestGPUApisMetal;
                stat = natronTestGPUApisMetal ? natronTestGPUApisMetal(r, metalTextures != 0) : kOfxStatFailed;
            } else {
                gPropSuite->propGetPointer(inArgs, kOfxImageEffectPropCudaStream, 0, &queue);
                r.queue = queue;
                r.value = kNatronTestGPUApisCUDA;
                stat = natronTestGPUApisCUDA ? natronTestGPUApisCUDA(r) : kOfxStatFailed;
            }
            gEffectSuite->clipReleaseImage(output);
        }
    }
    if (source) {
        gEffectSuite->clipReleaseImage(source);
    }

    return stat;
}

void
defineBool(OfxParamSetHandle params,
           const char* name,
           bool defaultValue = false)
{
    OfxPropertySetHandle props = 0;

    if (gParamSuite->paramDefine(params, kOfxParamTypeBoolean, name, &props) == kOfxStatOK) {
        gPropSuite->propSetInt(props, kOfxParamPropDefault, 0, defaultValue ? 1 : 0);
        gPropSuite->propSetInt(props, kOfxParamPropAnimates, 0, 0);
    }
}

// what a plug-in of the bundle declares besides the defaults
struct Variant
{
    bool cpu = true;        ///< kOfxImageEffectPropCPURenderSupported
    bool cudaStream = true; ///< kOfxImageEffectPropCudaStreamSupported (with CUDA)
    bool openGL = true;     ///< kOfxImageEffectPropOpenGLRenderSupported "true"
    bool openCL = true;     ///< kOfxImageEffectPropOpenCLRenderSupported "true"
    bool metal = true;      ///< kOfxImageEffectPropMetalRenderSupported and MetalTextureSupported "true" (with Metal)
    bool cuda = true;       ///< kOfxImageEffectPropCudaRenderSupported "true" (with CUDA)
    bool otherOsApi = true; ///< the buffer API that Natron doesn't build on this OS, declared "true"
    bool tiles = false;     ///< kOfxImageEffectPropSupportsTiles 1
    bool inChain = false;   ///< kNatronOfxImageEffectPropGPUOnlyInChain 1, with the clips and parameters of GPUApisInChain
};

// the parameters inChain and noGPU, on the properties of the instance. A new instance with inChain on (the default) keeps
// the value that it has from its descriptor
OfxStatus
setInChainProperties(OfxImageEffectHandle effect,
                     bool newInstance)
{
    OfxPropertySetHandle props;
    const OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);

    if (stat != kOfxStatOK) {
        return stat;
    }
    const bool inChain = boolParam(effect, "inChain");
    if (!newInstance || !inChain) {
        gPropSuite->propSetInt(props, kNatronOfxImageEffectPropGPUOnlyInChain, 0, inChain ? 1 : 0);
    }
    const char* const support = boolParam(effect, "noGPU") ? "false" : "true";
    gPropSuite->propSetString(props, kOfxImageEffectPropOpenGLRenderSupported, 0, support);
    gPropSuite->propSetString(props, kOfxImageEffectPropOpenCLRenderSupported, 0, support);
    if (natronTestGPUApisMetal) {
        gPropSuite->propSetString(props, kOfxImageEffectPropMetalRenderSupported, 0, support);
        gPropSuite->propSetString(props, kOfxImageEffectPropMetalTextureSupported, 0, support);
    }
    if (natronTestGPUApisCUDA) {
        gPropSuite->propSetString(props, kOfxImageEffectPropCudaRenderSupported, 0, support);
    }

    return kOfxStatOK;
}

OfxStatus
pluginMain(const char* label,
           const Variant& variant,
           const char* action,
           OfxImageEffectHandle effect,
           OfxPropertySetHandle inArgs,
           OfxPropertySetHandle outArgs)
{
    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }
        gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
        gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);
        gParamSuite = (const OfxParameterSuiteV1*)gHost->fetchSuite(gHost->host, kOfxParameterSuite, 1);
        gThreadSuite = (const OfxMultiThreadSuiteV1*)gHost->fetchSuite(gHost->host, kOfxMultiThreadSuite, 1);
        gProgramSuite = (const OfxOpenCLProgramSuiteV1*)gHost->fetchSuite(gHost->host, kOfxOpenCLProgramSuite, 1);

        return (gPropSuite && gEffectSuite && gParamSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, label);
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGeneral);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPropSupportsTiles, 0, variant.tiles ? 1 : 0);
        gPropSuite->propSetString(props, kOfxImageEffectPropCPURenderSupported, 0, variant.cpu ? "true" : "false");
        gPropSuite->propSetString(props, kOfxImageEffectPropOpenGLRenderSupported, 0, variant.openGL ? "true" : "false");
        gPropSuite->propSetString(props, kOfxImageEffectPropOpenCLRenderSupported, 0, variant.openCL ? "true" : "false");
        if (natronTestGPUApisMetal && variant.metal) {
            gPropSuite->propSetString(props, kOfxImageEffectPropMetalRenderSupported, 0, "true");
            gPropSuite->propSetString(props, kOfxImageEffectPropMetalTextureSupported, 0, "true");
        }
        if (natronTestGPUApisCUDA && variant.cuda) {
            gPropSuite->propSetString(props, kOfxImageEffectPropCudaRenderSupported, 0, "true");
            gPropSuite->propSetString(props, kOfxImageEffectPropCudaStreamSupported, 0, variant.cudaStream ? "true" : "false");
        }
        if (variant.otherOsApi) {
            // the API of the other OSes, which Natron doesn't build on this one and so never renders with: the node
            // keeps its checkbox (Tests/GPURender_Test.cpp)
#ifdef __APPLE__
            gPropSuite->propSetString(props, kOfxImageEffectPropCudaRenderSupported, 0, "true");
#else
            gPropSuite->propSetString(props, kOfxImageEffectPropMetalRenderSupported, 0, "true");
#endif
        }
        if (variant.inChain) {
            const OfxStatus taken = gPropSuite->propSetInt(props, kNatronOfxImageEffectPropGPUOnlyInChain, 0, 1);
            natronTestSetCounter(std::string(label) + ".hostHasInChain", taken == kOfxStatOK ? 1 : 0);
        }

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        stat = gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
        if (variant.inChain) {
            for (const char* name : { "Other", "Mask" }) {
                stat = gEffectSuite->clipDefine(effect, name, &props);
                if (stat != kOfxStatOK) {
                    return stat;
                }
                const bool mask = std::strcmp(name, "Mask") == 0;
                gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, mask ? kOfxImageComponentAlpha : kOfxImageComponentRGBA);
                gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
                gPropSuite->propSetInt(props, kOfxImageClipPropIsMask, 0, mask ? 1 : 0);
            }
        }
        OfxParamSetHandle params = 0;
        if (gEffectSuite->getParamSet(effect, &params) == kOfxStatOK) {
            defineBool(params, "failOpenGL");
            defineBool(params, "failOpenCL");
            defineBool(params, "failMetal");
            defineBool(params, "failCUDA");
            defineBool(params, "outOfMemory");
            defineBool(params, "threadedFetch");
            defineBool(params, "lateFetch");
            defineBool(params, "fetchWindow");
            defineBool(params, "leftHalfOnly");
            defineBool(params, "ignoreFetchFailure");
            defineBool(params, "failAttach");
            defineBool(params, "wide");
            if (variant.inChain) {
                defineBool(params, "inChain", true);
                defineBool(params, "noGPU");
            }
        }

        return kOfxStatOK;
    }
    if ( variant.inChain && ( (std::strcmp(action, kOfxActionInstanceChanged) == 0) || (std::strcmp(action, kOfxActionCreateInstance) == 0) ) ) {
        return setInChainProperties( effect, std::strcmp(action, kOfxActionCreateInstance) == 0 );
    }
    if ( (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) && outArgs ) {
        // Source's, else 64x64
        OfxImageClipHandle source = getClip(effect, kOfxImageEffectSimpleSourceClipName);
        OfxPropertySetHandle clipProps = 0;
        int connected = 0;
        if ( source && (gEffectSuite->clipGetPropertySet(source, &clipProps) == kOfxStatOK) ) {
            gPropSuite->propGetInt(clipProps, kOfxImageClipPropConnected, 0, &connected);
        }
        if (connected) {
            return kOfxStatReplyDefault;
        }
        const double rod[4] = { 0., 0., boolParam(effect, "wide") ? kNatronTestGPUApisWide : 64., 64. };
        gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, rod);

        return kOfxStatOK;
    }
    if ( (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) && outArgs ) {
        if ( !boolParam(effect, "lateFetch") ) {
            return kOfxStatReplyDefault;
        }
        const OfxRectD empty = { 0., 0., 0., 0. };
        gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropRoI_" kOfxImageEffectSimpleSourceClipName, 4, &empty.x1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        return render(label, effect, inArgs);
    }
    if (std::strcmp(action, kOfxActionOpenGLContextAttached) == 0) {
        natronTestIncrementCounter(std::string(label) + ".attach");

        return boolParam(effect, "failAttach") ? kOfxStatFailed : kOfxStatOK;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
gpuApisMain(const char* action,
            const void* handle,
            OfxPropertySetHandle inArgs,
            OfxPropertySetHandle outArgs)
{
    return pluginMain("GPUApis", Variant(), action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
gpuApisNoCPUMain(const char* action,
                 const void* handle,
                 OfxPropertySetHandle inArgs,
                 OfxPropertySetHandle outArgs)
{
    Variant v;
    v.cpu = false;

    return pluginMain("GPUApisNoCPU", v, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
gpuApisNoCUDAStreamMain(const char* action,
                        const void* handle,
                        OfxPropertySetHandle inArgs,
                        OfxPropertySetHandle outArgs)
{
    Variant v;
    v.cudaStream = false;

    return pluginMain("GPUApisNoCUDAStream", v, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
gpuApisNoCPUNoGLMain(const char* action,
                     const void* handle,
                     OfxPropertySetHandle inArgs,
                     OfxPropertySetHandle outArgs)
{
    Variant v;
    v.cpu = false;
    v.openGL = false;
    v.otherOsApi = false;

    return pluginMain("GPUApisNoCPUNoGL", v, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
gpuApisNoCPUTilesMain(const char* action,
                      const void* handle,
                      OfxPropertySetHandle inArgs,
                      OfxPropertySetHandle outArgs)
{
    Variant v;
    v.cpu = false;
    v.openGL = false;
    v.otherOsApi = false;
    v.tiles = true;

    return pluginMain("GPUApisNoCPUTiles", v, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
gpuApisCUDAOnlyMain(const char* action,
                    const void* handle,
                    OfxPropertySetHandle inArgs,
                    OfxPropertySetHandle outArgs)
{
    Variant v;
    v.cpu = false;
    v.openGL = false;
    v.openCL = false;
    v.metal = false;
    v.otherOsApi = false;

    return pluginMain("GPUApisCUDAOnly", v, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
gpuApisOtherOSOnlyMain(const char* action,
                       const void* handle,
                       OfxPropertySetHandle inArgs,
                       OfxPropertySetHandle outArgs)
{
    Variant v;
    v.cpu = false;
    v.openGL = false;
    v.openCL = false;
    v.metal = false;
    v.cuda = false;

    return pluginMain("GPUApisOtherOSOnly", v, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
gpuApisDescribeRefusedMain(const char* action,
                           const void* /*handle*/,
                           OfxPropertySetHandle /*inArgs*/,
                           OfxPropertySetHandle /*outArgs*/)
{
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        return kOfxStatErrMissingHostFeature;
    }

    return kOfxStatReplyDefault;
}

OfxStatus
gpuApisInChainMain(const char* action,
                   const void* handle,
                   OfxPropertySetHandle inArgs,
                   OfxPropertySetHandle outArgs)
{
    Variant v;
    v.inChain = true;

    return pluginMain("GPUApisInChain", v, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

OfxStatus
gpuApisInChainNoCPUMain(const char* action,
                        const void* handle,
                        OfxPropertySetHandle inArgs,
                        OfxPropertySetHandle outArgs)
{
    Variant v;
    v.inChain = true;
    v.cpu = false;

    return pluginMain("GPUApisInChainNoCPU", v, action, (OfxImageEffectHandle)handle, inArgs, outArgs);
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugins[] = {
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApis", 1, 0, setHost, gpuApisMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisNoCPU", 1, 0, setHost, gpuApisNoCPUMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisNoCUDAStream", 1, 0, setHost, gpuApisNoCUDAStreamMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisNoCPUNoGL", 1, 0, setHost, gpuApisNoCPUNoGLMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisCUDAOnly", 1, 0, setHost, gpuApisCUDAOnlyMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisOtherOSOnly", 1, 0, setHost, gpuApisOtherOSOnlyMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisDescribeRefused", 1, 0, setHost, gpuApisDescribeRefusedMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisNoCPUTiles", 1, 0, setHost, gpuApisNoCPUTilesMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisInChain", 1, 0, setHost, gpuApisInChainMain },
    { kOfxImageEffectPluginApi, 1, "net.natron.test.GPUApisInChainNoCPU", 1, 0, setHost, gpuApisInChainNoCPUMain },
};
NatronTestPluginRegistrar gRegistrars[] = {
    NatronTestPluginRegistrar(&gPlugins[0]), NatronTestPluginRegistrar(&gPlugins[1]), NatronTestPluginRegistrar(&gPlugins[2]),
    NatronTestPluginRegistrar(&gPlugins[3]), NatronTestPluginRegistrar(&gPlugins[4]), NatronTestPluginRegistrar(&gPlugins[5]),
    NatronTestPluginRegistrar(&gPlugins[6]), NatronTestPluginRegistrar(&gPlugins[7]),
    NatronTestPluginRegistrar(&gPlugins[8]), NatronTestPluginRegistrar(&gPlugins[9]),
};
} // anonymous namespace

OfxStatus
natronTestGPUApisFillOpenCLOutput(const OfxPropertySuiteV1* propSuite,
                                  const OfxImageEffectSuiteV1* effectSuite,
                                  const OfxOpenCLProgramSuiteV1* programSuite,
                                  OfxImageEffectHandle effect,
                                  OfxPropertySetHandle inArgs,
                                  float value)
{
    OfxTime time = 0.;
    NatronTestGPUApisRender r;

    propSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
    propSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, &r.renderWindow.x1);
    propSuite->propGetPointer(inArgs, kOfxImageEffectPropOpenCLCommandQueue, 0, &r.queue);
    OfxImageClipHandle clip = 0;
    OfxPropertySetHandle output = 0;
    if ( (effectSuite->clipGetHandle(effect, kOfxImageEffectOutputClipName, &clip, 0) != kOfxStatOK) ||
         (effectSuite->clipGetImage(clip, time, 0, &output) != kOfxStatOK) ) {
        return kOfxStatFailed;
    }
    propSuite->propGetPointer(output, kOfxImagePropData, 0, &r.out.data);
    propSuite->propGetIntN(output, kOfxImagePropBounds, 4, &r.out.bounds.x1);
    propSuite->propGetInt(output, kOfxImagePropRowBytes, 0, &r.out.rowBytes);
    r.value = value;
    const OfxStatus stat = renderOpenCL(r, programSuite);
    effectSuite->clipReleaseImage(output);

    return stat;
}
