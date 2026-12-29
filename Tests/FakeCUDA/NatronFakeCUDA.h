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

#ifndef NATRON_TESTS_FAKECUDA_NATRONFAKECUDA_H
#define NATRON_TESTS_FAKECUDA_NATRONFAKECUDA_H

// A fake CUDA driver for the tests of Natron's CUDA renders (not on macOS), so that they run on any machine. It is a
// shared library that both the Tests binary (through the CUDA backend's getProcAddress hook) and the test plug-in
// (NATRON_TEST_CUDA_LIBRARY, Tests/OfxTestPlugin/NatronTestPluginGPUApisCUDA.cpp) load: one fake device state in the
// process. It exports no CUDA name (nothing can interpose on a real libcuda in the same process): only
// natronFakeCudaGetProcAddress(), which gives its functions by the driver's exported names, and the control
// functions below.
//
// The device memory is CPU memory. Each call checks that a context is current on the thread, and each copy and
// memset that it stays in its allocation (badCalls otherwise). A copy enqueued on a stream behind other work, and
// every memset on a stream (a kernel, or the clear of an output), run when the stream is synchronized: a host that
// reads back without waiting reads stale pixels.

// The Tests binary and the plug-in load it by its path (NATRON_TESTS_FAKE_CUDA_LIBRARY, a definition of the Tests
// target) and find these functions by name: nothing links to it.
#if defined(_WIN32)
#  define NATRON_FAKE_CUDA_API extern "C" __declspec(dllexport)
#else
#  define NATRON_FAKE_CUDA_API extern "C" __attribute__( ( visibility("default") ) )
#endif

/// what the fake driver did, since the last natronFakeCudaReset()
struct NatronFakeCudaStats
{
    int allocs, frees, liveAllocs;
    int streamsCreated, streamsDestroyed, liveStreams;
    int syncs;            ///< cuStreamSynchronize of a stream
    int memsets;          ///< cuMemsetD2D32[Async]
    int clears;           ///< cuMemsetD8Async (HostSupport clears an output with it)
    int badCalls;         ///< calls without a current context, copies or memsets out of their allocation
    int retains, releases; ///< primary contexts
};

/// the fake driver's functions, by the exported names of the CUDA driver (e.g. "cuMemAlloc_v2"), nullptr if it has
/// none of that name (as Hooks::getProcAddress of openfx::HostSupportCUDA)
NATRON_FAKE_CUDA_API void* natronFakeCudaGetProcAddress(const char* name);

/// back to the initial state: 2 devices, cuDeviceGetUuid_v2 offered, no failure; drops the counters and the live
/// allocations (those of a context with a sticky error can't be freed), not the streams
NATRON_FAKE_CUDA_API void natronFakeCudaReset();
/// the number of devices (at most 4); 0: cuInit succeeds and there is no device
NATRON_FAKE_CUDA_API void natronFakeCudaSetDeviceCount(int count);
/// the UUID of device d (its 16 bytes), as cuDeviceGetUuid_v2 gives it; formatted by HostSupport as
/// "GPU-xxxxxxxx-xxxx-xxxx-xxxx-xxxxxxxxxxxx"
NATRON_FAKE_CUDA_API void natronFakeCudaGetUuid(int device, unsigned char uuid[16]);
/// the next cuStreamSynchronize of a stream of device that has work pending returns error (e.g. 700,
/// CUDA_ERROR_ILLEGAL_ADDRESS, as after a faulty kernel), and every later call on that device's context returns it
/// too: a sticky error, until natronFakeCudaReset()
NATRON_FAKE_CUDA_API void natronFakeCudaSetStickyError(int device, int error);
/// cuMemAlloc returns CUDA_ERROR_OUT_OF_MEMORY while fail is true
NATRON_FAKE_CUDA_API void natronFakeCudaSetFailAlloc(bool fail);
NATRON_FAKE_CUDA_API NatronFakeCudaStats natronFakeCudaGetStats();

#endif // NATRON_TESTS_FAKECUDA_NATRONFAKECUDA_H
