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

// The fake CUDA driver of the tests (see NatronFakeCUDA.h): the CUDA driver API functions that openfx's
// HostSupportCUDA (libs/OpenFX/HostSupport/src/cuda/ofxhCUDADevice.cpp) and the test plug-in call, with the types
// and values of cuda.h (64-bit).

#include "NatronFakeCUDA.h"

#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <map>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#if defined(_WIN32)
#define FAKE_CUDAAPI __stdcall
#else
#define FAKE_CUDAAPI
#endif

namespace {
typedef unsigned long long Ptr; // CUdeviceptr
const int kSuccess = 0, kInvalidValue = 1, kOutOfMemory = 2, kNoDevice = 100, kInvalidDevice = 101,
                                                                              kInvalidContext = 201;
const int kHost = 1, kDevice = 2; // CUmemorytype
const int kMaxDevices = 4;

// CUDA_MEMCPY2D (cuda.h)
struct Copy2D
{
    size_t srcXInBytes, srcY;
    int srcMemoryType;
    const void* srcHost;
    Ptr srcDevice;
    void* srcArray;
    size_t srcPitch;
    size_t dstXInBytes, dstY;
    int dstMemoryType;
    void* dstHost;
    Ptr dstDevice;
    void* dstArray;
    size_t dstPitch;
    size_t WidthInBytes, Height;
};
static_assert(sizeof(Copy2D) == 128, "CUDA_MEMCPY2D is 128 bytes on 64-bit platforms");

struct Stream
{
    int device;
    std::vector<std::function<void()> > pending; // run by cuStreamSynchronize
};

struct State
{
    std::recursive_mutex mutex;
    int deviceCount = 2;
    bool failAlloc = false;
    int armed[kMaxDevices] = {};  // the error of the next sync with work pending
    int sticky[kMaxDevices] = {}; // the sticky error of the device's context
    std::map<Ptr, std::vector<char> > memory; // the live allocations, by address
    std::set<Stream*> streams;
    NatronFakeCudaStats stats = {};
};

State&
g()
{
    static State s;

    return s;
}

char gContexts[kMaxDevices]; // the primary context of device d: &gContexts[d]
thread_local std::vector<void*> tCurrent; // the context stack of the thread

// the device of the current context, -1 (and a bad call) if none
int
currentDevice()
{
    if ( tCurrent.empty() ) {
        ++g().stats.badCalls;

        return -1;
    }

    return static_cast<int>( static_cast<char*>( tCurrent.back() ) - gContexts );
}

// the error of a call that needs the current context: kInvalidContext without one, the device's sticky error
int
contextError()
{
    const int d = currentDevice();

    if (d < 0) {
        return kInvalidContext;
    }

    return g().sticky[d];
}

// the live allocation that holds [p, p + n), else nullptr (and a bad call)
char*
at(Ptr p, size_t n)
{
    std::map<Ptr, std::vector<char> >& memory = g().memory;
    std::map<Ptr, std::vector<char> >::iterator it = memory.upper_bound(p);

    if ( it == memory.begin() ) {
        ++g().stats.badCalls;

        return nullptr;
    }
    --it;
    if ( p + n > it->first + it->second.size() ) {
        ++g().stats.badCalls;

        return nullptr;
    }

    return it->second.data() + (p - it->first);
}

int
copy2D(const Copy2D& c)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    for (size_t y = 0; y < c.Height; ++y) {
        const char* src = c.srcMemoryType == kHost
                          ? static_cast<const char*>(c.srcHost) + (c.srcY + y) * c.srcPitch + c.srcXInBytes
                          : c.srcMemoryType == kDevice ? at(c.srcDevice + (c.srcY + y) * c.srcPitch + c.srcXInBytes, c.WidthInBytes)
                          : nullptr;
        char* dst = c.dstMemoryType == kHost
                    ? static_cast<char*>(c.dstHost) + (c.dstY + y) * c.dstPitch + c.dstXInBytes
                    : c.dstMemoryType == kDevice ? at(c.dstDevice + (c.dstY + y) * c.dstPitch + c.dstXInBytes, c.WidthInBytes)
                    : nullptr;
        if ( !src || !dst || ( (c.srcMemoryType == kHost) && (c.dstMemoryType == kHost) ) ) {
            ++g().stats.badCalls;

            return kInvalidValue;
        }
        std::memcpy(dst, src, c.WidthInBytes);
    }

    return kSuccess;
}

int
memset2D(Ptr dst,
         size_t pitch,
         unsigned value,
         size_t width,
         size_t height)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    ++g().stats.memsets;
    for (size_t y = 0; y < height; ++y) {
        char* row = at(dst + y * pitch, width * 4);
        if (!row) {
            return kInvalidValue;
        }
        for (size_t x = 0; x < width; ++x) {
            std::memcpy(row + 4 * x, &value, 4);
        }
    }

    return kSuccess;
}

// the stream s, nullptr (and a bad call) if it isn't live; the legacy default stream (nullptr) is valid
bool
validStream(void* s)
{
    if ( s && !g().streams.count( static_cast<Stream * >(s) ) ) {
        ++g().stats.badCalls;

        return false;
    }

    return true;
}

int FAKE_CUDAAPI
init(unsigned)
{
    return kSuccess;
}

int FAKE_CUDAAPI
driverGetVersion(int* v)
{
    *v = 12040;

    return kSuccess;
}

int FAKE_CUDAAPI
deviceGetCount(int* n)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    *n = g().deviceCount;

    return kSuccess;
}

int FAKE_CUDAAPI
deviceGet(int* d,
          int ordinal)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    if ( (ordinal < 0) || (ordinal >= g().deviceCount) ) {
        return g().deviceCount ? kInvalidDevice : kNoDevice;
    }
    *d = ordinal;

    return kSuccess;
}

int FAKE_CUDAAPI
deviceGetName(char* name,
              int len,
              int d)
{
    std::snprintf(name, static_cast<size_t>(len), "Fake CUDA device %d", d);

    return kSuccess;
}

int FAKE_CUDAAPI
deviceTotalMem(size_t* bytes,
               int d)
{
    *bytes = ( size_t(1) << 30 ) * static_cast<size_t>(d + 1);

    return kSuccess;
}

int FAKE_CUDAAPI
deviceGetAttribute(int* v,
                   int attribute,
                   int d)
{
    switch (attribute) {
    case 75: *v = 8; break;      // CU_DEVICE_ATTRIBUTE_COMPUTE_CAPABILITY_MAJOR
    case 76: *v = 6; break;      // _MINOR
    case 33: *v = d + 1; break;  // CU_DEVICE_ATTRIBUTE_PCI_BUS_ID
    case 34: *v = 0; break;      // _PCI_DEVICE_ID
    case 50: *v = 0; break;      // _PCI_DOMAIN_ID
    default: return kInvalidValue;
    }

    return kSuccess;
}

int FAKE_CUDAAPI
deviceGetUuid(unsigned char* uuid,
              int d)
{
    natronFakeCudaGetUuid(d, uuid);

    return kSuccess;
}

int FAKE_CUDAAPI
primaryCtxRetain(void** ctx,
                 int d)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    if ( (d < 0) || (d >= g().deviceCount) ) {
        return kInvalidDevice;
    }
    *ctx = &gContexts[d];
    ++g().stats.retains;

    return kSuccess;
}

int FAKE_CUDAAPI
primaryCtxRelease(int)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    ++g().stats.releases;

    return kSuccess;
}

int FAKE_CUDAAPI
ctxPushCurrent(void* ctx)
{
    if (!ctx) {
        return kInvalidContext;
    }
    tCurrent.push_back(ctx);

    return kSuccess;
}

int FAKE_CUDAAPI
ctxPopCurrent(void** ctx)
{
    if ( tCurrent.empty() ) {
        return kInvalidContext;
    }
    if (ctx) {
        *ctx = tCurrent.back();
    }
    tCurrent.pop_back();

    return kSuccess;
}

int FAKE_CUDAAPI
ctxGetDevice(int* d)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    const int device = currentDevice();
    if (device < 0) {
        return kInvalidContext;
    }
    *d = device;

    return g().sticky[device];
}

int FAKE_CUDAAPI
streamCreate(void** stream,
             unsigned flags)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    const int err = contextError();
    if (err) {
        return err;
    }
    if (flags != 1) { // CU_STREAM_NON_BLOCKING
        ++g().stats.badCalls;

        return kInvalidValue;
    }
    Stream* s = new Stream;
    s->device = currentDevice();
    g().streams.insert(s);
    ++g().stats.streamsCreated;
    *stream = s;

    return kSuccess;
}

int FAKE_CUDAAPI
streamSynchronize(void* stream)
{
    std::vector<std::function<void()> > work;
    {
        std::lock_guard<std::recursive_mutex> lock(g().mutex);
        const int err = contextError();
        if (err) {
            return err;
        }
        if ( !validStream(stream) ) {
            return kInvalidValue;
        }
        if (!stream) {
            return kSuccess; // the legacy default stream: its work ran at once
        }
        Stream* s = static_cast<Stream*>(stream);
        ++g().stats.syncs;
        work.swap(s->pending);
        const int d = s->device;
        if ( g().armed[d] && !work.empty() ) {
            // a faulty kernel: the work is dropped, and the context is broken from now on
            g().sticky[d] = g().armed[d];
            g().armed[d] = 0;

            return g().sticky[d];
        }
    }
    for (std::function<void()>& w : work) {
        w();
    }

    return kSuccess;
}

int FAKE_CUDAAPI
streamDestroy(void* stream)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    const int err = contextError();
    if (err) {
        return err;
    }
    Stream* s = static_cast<Stream*>(stream);
    if ( !s || !g().streams.erase(s) ) {
        ++g().stats.badCalls;

        return kInvalidValue;
    }
    delete s;
    ++g().stats.streamsDestroyed;

    return kSuccess;
}

int FAKE_CUDAAPI
memAlloc(Ptr* p,
         size_t bytes)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    const int err = contextError();
    if (err) {
        return err;
    }
    if (bytes == 0) {
        return kInvalidValue;
    }
    if (g().failAlloc) {
        return kOutOfMemory;
    }
    std::vector<char> m( bytes, static_cast<char>(0xEE) );
    const Ptr a = static_cast<Ptr>( reinterpret_cast<std::uintptr_t>( m.data() ) );
    g().memory[a].swap(m);
    ++g().stats.allocs;
    *p = a;

    return kSuccess;
}

int FAKE_CUDAAPI
memFree(Ptr p)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    const int err = contextError();
    if (err) {
        return err;
    }
    if ( !g().memory.erase(p) ) {
        ++g().stats.badCalls;

        return kInvalidValue;
    }
    ++g().stats.frees;

    return kSuccess;
}

// on stream, after the work pending there; at once if there is none, or on the legacy default stream
int FAKE_CUDAAPI
memcpy2DAsync(const Copy2D* c,
              void* stream)
{
    {
        std::lock_guard<std::recursive_mutex> lock(g().mutex);
        const int err = contextError();
        if (err) {
            return err;
        }
        if ( !validStream(stream) ) {
            return kInvalidValue;
        }
        Stream* s = static_cast<Stream*>(stream);
        if ( s && !s->pending.empty() ) {
            const Copy2D copy = *c;
            s->pending.push_back([copy] { copy2D(copy); });

            return kSuccess;
        }
    }

    return copy2D(*c);
}

// a kernel's stand-in: always enqueued on a stream (it runs when the stream is synchronized)
int FAKE_CUDAAPI
memsetD2D32Async(Ptr dst,
                 size_t pitch,
                 unsigned value,
                 size_t width,
                 size_t height,
                 void* stream)
{
    {
        std::lock_guard<std::recursive_mutex> lock(g().mutex);
        const int err = contextError();
        if (err) {
            return err;
        }
        if ( !validStream(stream) ) {
            return kInvalidValue;
        }
        if (stream) {
            static_cast<Stream*>(stream)->pending.push_back([ = ] { memset2D(dst, pitch, value, width, height); });

            return kSuccess;
        }
    }

    return memset2D(dst, pitch, value, width, height);
}

// cuMemsetD8Async: n bytes of value at dst
int FAKE_CUDAAPI
memsetD8Async(Ptr dst,
              unsigned char value,
              size_t n,
              void* stream)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    const int err = contextError();
    if (err) {
        return err;
    }
    if ( !validStream(stream) ) {
        return kInvalidValue;
    }
    const auto clear = [ = ] {
        std::lock_guard<std::recursive_mutex> l(g().mutex);
        ++g().stats.clears;
        char* p = n ? at(dst, n) : nullptr;
        if (n && !p) {
            return kInvalidValue;
        }
        if (p) {
            std::memset(p, value, n);
        }

        return kSuccess;
    };
    if (stream) {
        static_cast<Stream*>(stream)->pending.push_back( [ = ] { clear(); } );

        return kSuccess;
    }

    return clear();
}

int FAKE_CUDAAPI
memsetD2D32(Ptr dst,
            size_t pitch,
            unsigned value,
            size_t width,
            size_t height)
{
    return memsetD2D32Async(dst, pitch, value, width, height, nullptr);
}
} // anonymous namespace

NATRON_FAKE_CUDA_API void*
natronFakeCudaGetProcAddress(const char* name)
{
    static const std::map<std::string, void*> functions = {
        { "cuInit", reinterpret_cast<void*>(&init) },
        { "cuDriverGetVersion", reinterpret_cast<void*>(&driverGetVersion) },
        { "cuDeviceGetCount", reinterpret_cast<void*>(&deviceGetCount) },
        { "cuDeviceGet", reinterpret_cast<void*>(&deviceGet) },
        { "cuDeviceGetName", reinterpret_cast<void*>(&deviceGetName) },
        { "cuDeviceTotalMem_v2", reinterpret_cast<void*>(&deviceTotalMem) },
        { "cuDeviceGetAttribute", reinterpret_cast<void*>(&deviceGetAttribute) },
        { "cuDeviceGetUuid", reinterpret_cast<void*>(&deviceGetUuid) },
        { "cuDeviceGetUuid_v2", reinterpret_cast<void*>(&deviceGetUuid) },
        { "cuDevicePrimaryCtxRetain", reinterpret_cast<void*>(&primaryCtxRetain) },
        { "cuDevicePrimaryCtxRelease_v2", reinterpret_cast<void*>(&primaryCtxRelease) },
        { "cuCtxPushCurrent_v2", reinterpret_cast<void*>(&ctxPushCurrent) },
        { "cuCtxPopCurrent_v2", reinterpret_cast<void*>(&ctxPopCurrent) },
        { "cuCtxGetDevice", reinterpret_cast<void*>(&ctxGetDevice) },
        { "cuStreamCreate", reinterpret_cast<void*>(&streamCreate) },
        { "cuStreamSynchronize", reinterpret_cast<void*>(&streamSynchronize) },
        { "cuStreamDestroy_v2", reinterpret_cast<void*>(&streamDestroy) },
        { "cuMemAlloc_v2", reinterpret_cast<void*>(&memAlloc) },
        { "cuMemFree_v2", reinterpret_cast<void*>(&memFree) },
        { "cuMemcpy2DAsync_v2", reinterpret_cast<void*>(&memcpy2DAsync) },
        { "cuMemsetD2D32Async", reinterpret_cast<void*>(&memsetD2D32Async) },
        { "cuMemsetD8Async", reinterpret_cast<void*>(&memsetD8Async) },
        { "cuMemsetD2D32_v2", reinterpret_cast<void*>(&memsetD2D32) },
    };
    std::map<std::string, void*>::const_iterator it = functions.find(name ? name : "");

    return it == functions.end() ? nullptr : it->second;
}

NATRON_FAKE_CUDA_API void
natronFakeCudaReset()
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    State& s = g();
    s.deviceCount = 2;
    s.failAlloc = false;
    for (int d = 0; d < kMaxDevices; ++d) {
        s.armed[d] = 0;
        s.sticky[d] = 0;
    }
    // the memory of a context with a sticky error can't be freed (cuMemFree returns the error): a real driver gets it
    // back only when the context is reset, which is what a reset is here, so that the next test starts with none
    s.memory.clear();
    s.stats = NatronFakeCudaStats();
}

NATRON_FAKE_CUDA_API void
natronFakeCudaSetDeviceCount(int count)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    g().deviceCount = count < 0 ? 0 : count > kMaxDevices ? kMaxDevices : count;
}

NATRON_FAKE_CUDA_API void
natronFakeCudaGetUuid(int device,
                      unsigned char uuid[16])
{
    for (int i = 0; i < 16; ++i) {
        uuid[i] = static_cast<unsigned char>(i == 0 ? 0xB0 + device : i * 0x11);
    }
}

NATRON_FAKE_CUDA_API void
natronFakeCudaSetStickyError(int device,
                             int error)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    if ( (device >= 0) && (device < kMaxDevices) ) {
        g().armed[device] = error;
    }
}

NATRON_FAKE_CUDA_API void
natronFakeCudaSetFailAlloc(bool fail)
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    g().failAlloc = fail;
}

NATRON_FAKE_CUDA_API NatronFakeCudaStats
natronFakeCudaGetStats()
{
    std::lock_guard<std::recursive_mutex> lock(g().mutex);
    NatronFakeCudaStats s = g().stats;
    s.liveAllocs = static_cast<int>( g().memory.size() );
    s.liveStreams = static_cast<int>( g().streams.size() );

    return s;
}
