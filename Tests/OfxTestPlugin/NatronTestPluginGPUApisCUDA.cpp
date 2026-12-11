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

// The CUDA render of the GPU APIs test plug-ins (NatronTestPluginGPUApis.h), Linux and Windows only
// (NATRON_TEST_PLUGIN_CUDA). It needs no CUDA toolkit: it loads the CUDA driver API at run time, from
// NATRON_TEST_CUDA_LIBRARY if set (the tests' fake driver, Tests/FakeCUDA/NatronFakeCUDA.h, the library the host
// loads too), else from the CUDA driver (libcuda.so.1, nvcuda.dll). Its "kernel" is made of driver calls on device
// memory, so that it runs on a real GPU too: a memset of red, green and blue (cuMemsetD2D32Async with a pixel pitch),
// and a copy of Source's red into alpha (cuMemcpy2DAsync from device to device). It is enqueued on the render's stream
// when the host gives one ("the plug-in SHOULD NOT wait for final asynchronous operations to complete before
// returning from the render action"), else on the legacy default stream, and waited for ("the plug-in SHOULD ensure
// that any asynchronous operations it enqueues have completed before returning from the render action",
// kOfxImageEffectPropCudaStream, ofxGPURender.h).
// Counters: GPUApisCUDA.streamRenders (the CUDA renders that got a stream), GPUApisCUDA.device (the ordinal of the
// device whose context is current in the render action, cuCtxGetDevice; -1 if none was), GPUApisCUDA.fetchThreadDevice
// (the same, on the thread of the multi-thread suite that fetches Source, with threadedFetch).

#ifdef NATRON_TEST_PLUGIN_CUDA

#include <algorithm>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <mutex>

#if defined(_WIN32)
#include <windows.h>
#else
#include <dlfcn.h>
#endif

#include <ofxCore.h>
#include <ofxGPURender.h>

#include "NatronTestPluginGPUApis.h"
#include "NatronTestPluginRegistry.h"

namespace {
#if defined(_WIN32)
#define TEST_CUDAAPI __stdcall
#else
#define TEST_CUDAAPI
#endif

typedef unsigned long long CUdeviceptr;
// CUDA_MEMCPY2D (cuda.h, 64-bit)
struct Copy2D
{
    size_t srcXInBytes, srcY;
    int srcMemoryType;
    const void* srcHost;
    CUdeviceptr srcDevice;
    void* srcArray;
    size_t srcPitch;
    size_t dstXInBytes, dstY;
    int dstMemoryType;
    void* dstHost;
    CUdeviceptr dstDevice;
    void* dstArray;
    size_t dstPitch;
    size_t WidthInBytes, Height;
};
static_assert(sizeof(Copy2D) == 128, "CUDA_MEMCPY2D is 128 bytes on 64-bit platforms");
const int kMemoryTypeDevice = 2;
const size_t kPixel = 16; // RGBA float

struct Driver
{
    int (TEST_CUDAAPI * ctxGetDevice)(int*) = nullptr;
    int (TEST_CUDAAPI * memsetD2D32Async)(CUdeviceptr, size_t, unsigned, size_t, size_t, void*) = nullptr;
    int (TEST_CUDAAPI * memcpy2DAsync)(const Copy2D*, void*) = nullptr;
    int (TEST_CUDAAPI * streamSynchronize)(void*) = nullptr;
    bool ok = false;
};

void*
loadLibrary(const char* path)
{
#if defined(_WIN32)
    return (void*)LoadLibraryA(path);
#else
    return dlopen(path, RTLD_NOW | RTLD_LOCAL);
#endif
}

void*
symbol(void* library,
       const char* name)
{
#if defined(_WIN32)
    return (void*)GetProcAddress( (HMODULE)library, name );
#else
    return dlsym(library, name);
#endif
}

// the driver functions, loaded once
const Driver&
driver()
{
    static Driver d;
    static std::once_flag once;

    std::call_once(once, [] {
        typedef void* (*GetProc)(const char*);
        GetProc fake = nullptr;
        void* library = nullptr;
        const char* fakePath = std::getenv("NATRON_TEST_CUDA_LIBRARY");
        if ( fakePath && *fakePath ) {
            library = loadLibrary(fakePath);
            fake = library ? (GetProc)symbol(library, "natronFakeCudaGetProcAddress") : nullptr;
            if (!fake) {
                return;
            }
        } else {
#if defined(_WIN32)
            library = loadLibrary("nvcuda.dll");
#else
            library = loadLibrary("libcuda.so.1");
#endif
            if (!library) {
                return;
            }
        }
        const auto get = [&](const char* name) {
            return fake ? fake(name) : symbol(library, name);
        };
        d.ctxGetDevice = (int (TEST_CUDAAPI*)(int*))get("cuCtxGetDevice");
        d.memsetD2D32Async = (int (TEST_CUDAAPI*)(CUdeviceptr, size_t, unsigned, size_t, size_t, void*))get("cuMemsetD2D32Async");
        d.memcpy2DAsync = (int (TEST_CUDAAPI*)(const Copy2D*, void*))get("cuMemcpy2DAsync_v2");
        d.streamSynchronize = (int (TEST_CUDAAPI*)(void*))get("cuStreamSynchronize");
        d.ok = d.ctxGetDevice && d.memsetD2D32Async && d.memcpy2DAsync && d.streamSynchronize;
    });

    return d;
}

unsigned
bitsOf(float value)
{
    unsigned bits;

    std::memcpy( &bits, &value, sizeof(bits) );

    return bits;
}

// the device address of pixel (x, y) of image (rows bottom up)
CUdeviceptr
pixelAt(const NatronTestGPUApisImage& image,
        int x,
        int y)
{
    return (CUdeviceptr)(std::uintptr_t)image.data + (CUdeviceptr)(y - image.bounds.y1) * (CUdeviceptr)image.rowBytes +
           (CUdeviceptr)(x - image.bounds.x1) * kPixel;
}

// the device of the context current on this thread, -1 if none
int
currentDevice()
{
    const Driver& cu = driver();
    int device = -1;

    if ( !cu.ok || (cu.ctxGetDevice(&device) != 0) ) {
        return -1;
    }

    return device;
}

OfxStatus
renderCUDA(const NatronTestGPUApisRender& r)
{
    const Driver& cu = driver();
    void* const stream = r.queue;

    if (stream) {
        natronTestIncrementCounter("GPUApisCUDA.streamRenders");
    }
    const int device = currentDevice();
    natronTestSetCounter("GPUApisCUDA.device", device);
    if ( (device < 0) || !r.out.data ) {
        // no driver, or no current context: the host didn't make its device current on this thread
        return kOfxStatGPURenderFailed;
    }
    const OfxRectI& b = r.out.bounds;
    const int x1 = std::max(r.renderWindow.x1, b.x1), x2 = std::min(r.renderWindow.x2, b.x2);
    const int y1 = std::max(r.renderWindow.y1, b.y1), y2 = std::min(r.renderWindow.y2, b.y2);
    int err = 0;
    for (int y = y1; (y < y2) && (err == 0); ++y) {
        const CUdeviceptr row = pixelAt(r.out, x1, y);
        const size_t n = (size_t)(x2 - x1);
        // red, green and blue: 3 words of each pixel (a "row" of the memset is a pixel)
        err = cu.memsetD2D32Async(row, kPixel, bitsOf(r.value), 3, n, stream);
        if (err == 0) {
            // alpha: 1 without Source, else Source's red, 0 outside Source
            err = cu.memsetD2D32Async(row + 12, kPixel, bitsOf(r.in.data ? 0.f : 1.f), 1, n, stream);
        }
        const OfxRectI& s = r.in.bounds;
        const int sx1 = std::max(x1, s.x1), sx2 = std::min(x2, s.x2);
        if ( (err == 0) && r.in.data && (y >= s.y1) && (y < s.y2) && (sx1 < sx2) ) {
            Copy2D c;
            std::memset( &c, 0, sizeof(c) );
            c.srcMemoryType = kMemoryTypeDevice;
            c.srcDevice = pixelAt(r.in, sx1, y);
            c.srcPitch = kPixel;
            c.dstMemoryType = kMemoryTypeDevice;
            c.dstDevice = pixelAt(r.out, sx1, y) + 12;
            c.dstPitch = kPixel;
            c.WidthInBytes = 4;
            c.Height = (size_t)(sx2 - sx1);
            err = cu.memcpy2DAsync(&c, stream);
        }
    }
    if ( (err == 0) && !stream ) {
        err = cu.streamSynchronize(nullptr);
    }

    return err == 0 ? kOfxStatOK : kOfxStatGPURenderFailed;
}

void
onFetchThread()
{
    natronTestSetCounter( "GPUApisCUDA.fetchThreadDevice", currentDevice() );
}

struct Registrar
{
    Registrar()
    {
        natronTestGPUApisCUDA = &renderCUDA;
        natronTestGPUApisOnFetchThread = &onFetchThread;
    }
} gRegistrar;
} // anonymous namespace

#endif // NATRON_TEST_PLUGIN_CUDA
