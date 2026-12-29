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

// The Metal render of the GPU APIs test plug-ins (NatronTestPluginGPUApis.cpp), macOS only, Objective-C++ with ARC: a
// compute kernel, built from its source on first use on each device, fills the render window of the output with
// (value, value, value, the red of Source at the pixel, or 1 without Source), in a Metal buffer
// (kOfxImageEffectPropMetalEnabled: packed RGBA float rows, bottom up) or a Metal texture
// (kOfxImageEffectPropMetalTextureEnabled: texel (i, j) is the pixel (x1 + i, y1 + j) of the bounds). Its work goes on
// the render's command queue (kOfxImageEffectPropMetalCommandQueue) and isn't waited for: "The plug-in SHOULD NOT wait
// for final asynchronous operations to complete before returning from the render action" (ofxGPURender.h).
// It also sets natronTestGPUApisAutorelease: an object autoreleased on the calling thread, outside any pool of the
// plug-in, counted when it is created ("GPUApis.autoreleased") and when the host's autorelease pool releases it
// ("GPUApis.autoreleaseDrained").

#import <Metal/Metal.h>

#if !__has_feature(objc_arc)
#error "NatronTestPluginGPUApisMetal.mm needs ARC (-fobjc-arc)"
#endif

#include <map>
#include <mutex>
#include <string>
#include <utility>

#include <ofxGPURender.h>
#include <ofxImageEffect.h>

#include "NatronTestPluginGPUApis.h"
#include "NatronTestPluginRegistry.h"

// (outside the anonymous namespace: an Objective-C class has a global name)
@interface NatronTestGPUApisAutoreleaseProbe : NSObject
@end

@implementation NatronTestGPUApisAutoreleaseProbe
- (void)dealloc
{
    natronTestIncrementCounter("GPUApis.autoreleaseDrained");
}

@end

namespace {
const char* const kSource = R"METAL(
#include <metal_stdlib>
using namespace metal;

struct Args
{
    int4 window;    // the render window: x1, y1, x2, y2
    int4 outBounds; // x1, y1, x2, y2
    int4 inBounds;
    int outStride;  // in pixels (buffers)
    int inStride;
    int hasInput;
    float value;
};

static bool inside(int4 b, int x, int y) { return x >= b.x && x < b.z && y >= b.y && y < b.w; }

kernel void fillBuffer(device float4* dst [[buffer(0)]],
                       const device float4* src [[buffer(1)]],
                       constant Args& a [[buffer(2)]],
                       uint2 id [[thread_position_in_grid]])
{
    const int x = a.window.x + int(id.x), y = a.window.y + int(id.y);
    if (x >= a.window.z || y >= a.window.w || !inside(a.outBounds, x, y)) {
        return;
    }
    float alpha = 1.f;
    if (a.hasInput) {
        alpha = inside(a.inBounds, x, y) ? src[(y - a.inBounds.y) * a.inStride + (x - a.inBounds.x)].x : 0.f;
    }
    dst[(y - a.outBounds.y) * a.outStride + (x - a.outBounds.x)] = float4(a.value, a.value, a.value, alpha);
}

kernel void fillTexture(texture2d<float, access::write> dst [[texture(0)]],
                        texture2d<float, access::read> src [[texture(1)]],
                        constant Args& a [[buffer(2)]],
                        uint2 id [[thread_position_in_grid]])
{
    const int x = a.window.x + int(id.x), y = a.window.y + int(id.y);
    if (x >= a.window.z || y >= a.window.w || !inside(a.outBounds, x, y)) {
        return;
    }
    float alpha = 1.f;
    if (a.hasInput) {
        alpha = inside(a.inBounds, x, y) ? src.read(uint2(x - a.inBounds.x, y - a.inBounds.y)).x : 0.f;
    }
    dst.write(float4(a.value, a.value, a.value, alpha), uint2(x - a.outBounds.x, y - a.outBounds.y));
}
)METAL";

// the same layout as the kernels' Args
struct Args
{
    int window[4];
    int outBounds[4];
    int inBounds[4];
    int outStride;
    int inStride;
    int hasInput;
    float value;
};

// the pipelines of each device (a pipeline belongs to the device that built it), for the life of the bundle
std::mutex gPipelinesMutex;
std::map<std::pair<id<MTLDevice>, std::string>, id<MTLComputePipelineState> > gPipelines;

id<MTLComputePipelineState>
pipeline(id<MTLDevice> device,
         const std::string& name)
{
    std::lock_guard<std::mutex> lock(gPipelinesMutex);
    const std::pair<id<MTLDevice>, std::string> key(device, name);
    auto it = gPipelines.find(key);
    if ( it != gPipelines.end() ) {
        return it->second;
    }
    NSError* error = nil;
    id<MTLLibrary> library = [device newLibraryWithSource:@(kSource) options:nil error:&error];
    id<MTLFunction> function = [library newFunctionWithName:@( name.c_str() )];
    id<MTLComputePipelineState> state = function ? [device newComputePipelineStateWithFunction:function error:&error] : nil;
    if (state) {
        gPipelines[key] = state;
    }

    return state;
}

void
copyRect(int dst[4],
         const OfxRectI& r)
{
    dst[0] = r.x1;
    dst[1] = r.y1;
    dst[2] = r.x2;
    dst[3] = r.y2;
}

OfxStatus
renderMetal(const NatronTestGPUApisRender& r,
            bool textures)
{
    const OfxRectI& w = r.renderWindow;
    if ( !r.queue || !r.out.data || (w.x2 <= w.x1) || (w.y2 <= w.y1) ) {
        return r.out.data ? kOfxStatOK : kOfxStatFailed;
    }
    @autoreleasepool {
        id<MTLCommandQueue> queue = (__bridge id<MTLCommandQueue>)r.queue;
        id<MTLComputePipelineState> state = pipeline(queue.device, textures ? "fillTexture" : "fillBuffer");
        id<MTLCommandBuffer> commands = [queue commandBuffer];
        id<MTLComputeCommandEncoder> encoder = [commands computeCommandEncoder];
        if (!state || !encoder) {
            return kOfxStatGPURenderFailed;
        }
        Args args = {};
        copyRect(args.window, w);
        copyRect(args.outBounds, r.out.bounds);
        copyRect(args.inBounds, r.in.bounds);
        // (packed rows of RGBA float: kOfxImagePropRowBytes is the width times 16)
        args.outStride = r.out.rowBytes / 16;
        args.inStride = r.in.rowBytes / 16;
        args.hasInput = r.in.data ? 1 : 0;
        args.value = r.value;
        [encoder setComputePipelineState:state];
        if (textures) {
            [encoder setTexture:(__bridge id<MTLTexture>)r.out.data atIndex:0];
            [encoder setTexture:(__bridge id<MTLTexture>)r.in.data atIndex:1]; // (nil without Source: not read)
        } else {
            [encoder setBuffer:(__bridge id<MTLBuffer>)r.out.data offset:0 atIndex:0];
            // without Source, the output again (a buffer must be bound; it is not read)
            [encoder setBuffer:(__bridge id<MTLBuffer>)(r.in.data ? r.in.data : r.out.data) offset:0 atIndex:1];
        }
        [encoder setBytes:&args length:sizeof(args) atIndex:2];
        const NSUInteger width = (NSUInteger)(w.x2 - w.x1), height = (NSUInteger)(w.y2 - w.y1);
        [encoder dispatchThreadgroups:MTLSizeMake( (width + 15) / 16, (height + 15) / 16, 1 )
                threadsPerThreadgroup:MTLSizeMake(16, 16, 1)];
        [encoder endEncoding];
        [commands commit];
    }

    return kOfxStatOK;
}

// an object in the autorelease pool of the calling thread (the host's: it has none of the plug-in's around it here)
void
autoreleaseProbe()
{
    natronTestIncrementCounter("GPUApis.autoreleased");
    NatronTestGPUApisAutoreleaseProbe* __autoreleasing probe = [NatronTestGPUApisAutoreleaseProbe new];
    (void)probe;
}

// the plug-in declares Metal (NatronTestPluginGPUApis.cpp) when its Metal render is set, before the bundle is loaded
struct SetMetalRender
{
    SetMetalRender()
    {
        natronTestGPUApisMetal = &renderMetal;
        natronTestGPUApisAutorelease = &autoreleaseProbe;
    }
} gSetMetalRender;
} // anon namespace
