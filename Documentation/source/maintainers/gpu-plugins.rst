.. _maint-gpu-plugins:

GPU renders for the plug-ins
============================

**TL;DR:** the blurs, the transforms and GodRays of openfx-misc render on the
GPU next to their CPU renders, with OpenCL on Linux and Windows and with Metal
on macOS, from one kernel source that SupportExt's GPU layer compiles for every
API, in the way Blender Cycles builds its kernels. The other heavy gathers
(filters in which each output pixel reads many input pixels), then ZDefocus,
are still to be ported, and no plug-in of ours uses CUDA yet, although
SupportExt can. Natron keeps the image on the GPU between two consecutive
OpenGL nodes. It still copies the images of every other GPU node to RAM and
back, which caps the gains; the other GPU APIs are to follow.

Before the ports, the CPU renders of the heavy plug-ins were timed at the
settings of the two real projects of `Natron-Tests
<https://github.com/NatronGitHub/Natron-Tests>`_, `BayMax
<https://github.com/NatronGitHub/Natron-Tests/tree/master/integration/BayMax>`_
and `Spaceship
<https://github.com/NatronGitHub/Natron-Tests/tree/master/integration/Spaceship>`_,
with each node at the latest major version of its plug-in. Motion blur,
ZDefocus and the distortions with a blur are the nodes where a GPU render pays
off most, even though Natron copies the images: a model of the copies and of
the kernels gives them 7 to 24 times. Blur 5 gains at most about 2 times at
its default Quality. The point operations (Merge, Grade and the like), the
crops and the plain transforms are cheap: on a discrete GPU, the copies that
Natron makes for each GPU node cost more than they save. Since both projects
hold many of them, the model makes a whole frame of either project only 1.6 to
1.8 times faster.

The OFX side is ready. OFX 1.4 has the OpenGL render suite, OFX 1.5 adds
renders with CUDA, Metal and OpenCL, in which the host passes device buffers
and a queue, and OFX 1.5.1 lets a plug-in say whether it can still render on
the CPU. A plug-in that keeps its CPU render and only adds a GPU API still
works on OFX 1.4 hosts and on hosts with partial OFX support, which never
enable the API. Natron 2.6 renders with all four APIs, DaVinci Resolve with
CUDA, OpenCL and Metal, and the reference host with none. A kernel written once
for the buffer APIs therefore reaches both Natron and Resolve, while an OpenGL
port would reach Natron alone, from a second source in GLSL.

The kernels follow the build mechanisms of Cycles (one kernel source, one
compatibility header per device, and the same source compiled as C++, which
tests the kernels without a GPU), reimplemented in a clean room in SupportExt.
Its layer has five backends: OpenCL, Metal and CUDA, and, under provisional
properties, `HIP <https://github.com/ROCm/HIP>`_ (AMD's GPU API) and SYCL, the
programming model of `oneAPI
<https://www.intel.com/content/www/us/en/developer/tools/oneapi/overview.html>`_
(Intel's). The plug-ins build the first two. HIP and oneAPI are a later option,
taken only if a measurement shows OpenCL markedly slower on the same AMD or
Intel GPU, and then through a Natron OFX extension, since OFX defines no
properties for them; OpenGL has a low priority. A GPU render matches the CPU
render within a relative :math:`10^{-5}`, with an absolute floor of
:math:`10^{-6}`, unless the plug-in's precision analysis says why it needs a
looser threshold. GPU renders are on by default, and a host preference or an
environment variable turns them off. The old majors, and the options that
reproduce the reference host, stay on the CPU.

This page first shows **where the time goes** in the two projects, since that
set the order of the work. It then explains **the OFX side**, what the
standard offers a plug-in, and **the hosts**, which API each one renders with
and which plug-ins render on a GPU. **How the kernels are built** describes the
Cycles mechanisms and their smaller reimplementation in SupportExt, its CUDA
kernels included. **The steps** says what is done and what is left, with a
graph, and **Testing and precision** how each GPU path is checked against its
CPU path. **Recommendations per plug-in** says which plug-ins gain from a GPU
path and which don't. **In the host** describes what Natron does today with a
GPU render, what is decided for it, and what is still open.

Where the time goes
-------------------

The order of the work follows from the cost of the nodes that users actually
compose with, so the analysis starts from two real composites: BayMax, a robot
over a plate (105 nodes), and Spaceship, a CG spaceship shot (122 nodes). Of
the openfx-misc nodes they hold, the most common are Merge (50), Blur (24),
Transform (18), Crop (14) and Grade (13). A plug-in's major is the first
number of its version, and a new major may change the output, so Natron keeps
the major that a project was saved with. The projects were saved with old
majors of the plug-ins, so each node was mapped to the latest major of its
plug-in with its settings kept: Blur 3 to Blur 5, Transform 1 to Transform 2,
GodRays 1 to GodRays 2. (Natron-Tests has such upgraded projects, BayMax26 and
Spaceship26, with a script that times their renders.)

Each case was then rendered on the CPU by hostDemo, the small command-line host
of the openfx fork, on an Apple M5 Pro: a 1920×1080 RGBA float image, 8
threads, the median of five renders, less the 16 to 18 ms of hostDemo's own
image copies. The GPU gain in the table is a **model**, not a measurement: it
adds 6.4 ms per node for the upload of the inputs, the read-back of the output
and the launch on a discrete GPU, and takes the kernel's time as 1/30 of the
CPU time. By this model, a node gains 2 times or more from about 7 ns of CPU
time per output pixel (14 ms at this size), and nothing below about 4 ns.

.. list-table:: CPU time per 1920×1080 frame, 8 threads (measured), and the gain of a GPU render with Natron's copies (model)
   :header-rows: 1
   :widths: 52 24 24

   * - Case
     - CPU time
     - GPU gain (model)
   * - ZDefocus, Disc or Bladed, sizes 10 to 40
     - 191–713 ms
     - 15–24×
   * - Transform with motion blur, on a smooth and a noisy image
     - 108 and 270 ms
     - 11 and 18×
   * - DirBlur: Radial 10°; Linear or Zoom, 20 to 100 pixels
     - 260 ms; 14–44 ms
     - 17×; 2–6×
   * - IDistort with a blur of up to 8 pixels
     - 162 ms
     - 14×
   * - VectorBlur, motion up to 16 pixels
     - 77 ms
     - 9×
   * - LensDistortion
     - 58–66 ms
     - 7×
   * - GodRays 2 at BayMax's settings, Steps 5
     - 49–53 ms
     - 6×
   * - STMap, IDistort without a blur
     - 28–37 ms
     - 4–5×
   * - Blur 5, sizes 1 to 65, default Quality
     - 5–14 ms
     - 0.8–2×
   * - Blur 5, size 60, Quality 60
     - 32 ms
     - 4×
   * - Merge, Grade, ColorCorrect
     - 2–11 ms
     - at most 1.7×
   * - Transform without motion blur
     - 0–7 ms
     - none

Added up over the nodes of a project, each rendered on a whole 960×540 frame,
Spaceship takes about 300 ms (the Blurs 38 %, the Merges 30 %, the Grades 14 %,
the Transform with motion blur 10 to 19 %), and BayMax about 230 ms (the Blurs
40 %, the Merges 36 %, the Grades 8 %, GodRays 7 %, LensDistortion 6 %). With
Blur 5, motion blur, GodRays 2 and LensDistortion on the GPU, the model makes
them 1.6 to 1.8 times faster: the Merges and the Grades keep most of the time
that remains.

One port was timed on the same Mac after it was made, GodRays 2 with Metal in
hostDemo, the copies included on both sides: 80 ms on the CPU against 47 ms on
the GPU for five Cubic passes at Scale 0.5, and 299 ms against 109 ms with
Mitchell, Deringing and a rotation (`GodRays.md
<https://github.com/NatronGitHub/openfx-misc/blob/master/GodRays/GodRays.md>`_
has the whole table). That is 1.7 to 2.7 times, less than the model's 6 times
for a discrete GPU.

Two conclusions shaped the steps. The Blur family is the heavy node that
matters most often, and it needs only the shared basics, so it came first. The
transforms matter through motion blur, not through their filters, so the motion
blur was ported first, and GodRays 2, which reuses the transform sampling, came
right after. What limits the gain now is Natron's copies: if the images stayed
on the GPU between nodes, the small blurs, the plain transforms and the point
operations would gain too.

The OFX side
------------

The ports need a way for a host to hand a plug-in GPU images, and the
standard has had one for each API since OFX 1.5. The reference here is
upstream OpenFX's `ofxGPURender.h
<https://github.com/AcademySoftwareFoundation/openfx/blob/main/include/ofxGPURender.h>`_,
whose suite "allows hosts and plug-ins to support OpenGL, OpenCL, CUDA, and
Metal", and adds that "Additional GPU APIs, such a [sic] Vulkan, could use
similar techniques."

**OpenGL** is in OFX 1.4. A plug-in sets
``kOfxImageEffectPropOpenGLRenderSupported``, the host sets
``kOfxImageEffectPropOpenGLEnabled`` in a render, and the images come as
textures from ``clipLoadTexture``. The plug-in builds and frees its shaders in
the ``kOfxActionOpenGLContextAttached`` and ``kOfxActionOpenGLContextDetached``
actions.

**CUDA, Metal and OpenCL** came with OFX 1.5, all three on the same pattern.
The plug-in sets the API's "supported" property
(``kOfxImageEffectPropCudaRenderSupported``,
``kOfxImageEffectPropMetalRenderSupported``,
``kOfxImageEffectPropOpenCLRenderSupported``). In a render, the host sets
the API's "enabled" property, and ``kOfxImagePropData`` is then device memory:
"1 indicates that the kOfxImagePropData of each image of each clip is a CUDA
memory pointer". The host also passes a queue: a CUDA stream when the plug-in
supports streams (``kOfxImageEffectPropCudaStream``), a Metal command queue
(``kOfxImageEffectPropMetalCommandQueue``) or an OpenCL command queue
(``kOfxImageEffectPropOpenCLCommandQueue``). With a queue, the plug-in "SHOULD
NOT wait for final asynchronous operations to complete before returning from
the render action". The images are "stored bottom-up, as CPU images are", so
the bounds and row-bytes arithmetic of the CPU code carries over to the
kernels. OpenCL also has an optional program suite
(``kOfxOpenCLProgramSuite``), through which the host compiles and caches the
plug-in's programs.

Metal and OpenCL also have a second mode, in which the images are textures:
OpenCL images (``kOfxImageEffectPropOpenCLSupported``, with
``kOfxImageEffectPropOpenCLImage``), in OFX 1.5, and Metal textures
(``kOfxImageEffectPropMetalTextureSupported`` and
``kOfxImageEffectPropMetalTextureEnabled``), which upstream ``main`` added
after OFX 1.5.1. The ports use the buffer modes only, Metal buffers and OpenCL
Buffers, and leave the texture modes off: buffers keep the bounds and row-bytes
arithmetic of the CPU code, while a texture's sampler computes the filter
weights with only a few bits, which is why the kernels compute their weights
themselves.

**Keeping the CPU render.** OFX 1.5.1 adds
``kOfxImageEffectPropCPURenderSupported``, "true" by default, and upstream
``main`` says that a host "SHOULD NOT offer a plug-in that sets this property
to "false" if none of these GPU APIs is supported by both the host … and the
plug-in". Every port keeps the property at "true" and keeps the CPU render, so
an OFX 1.4 host, or a host with partial OFX support (openfx-misc's
`README-hosts.txt
<https://github.com/NatronGitHub/openfx-misc/blob/master/README-hosts.txt>`_),
which never enables a GPU API, renders the plug-in on the CPU exactly as
before. A GPU render that fails returns ``kOfxStatGPURenderFailed`` or
``kOfxStatGPUOutOfMemory``. After the first, the host should render again
without that API; after the second, it "may choose to free resources on the
GPU and retry", rather than fall back to the CPU at once. Natron renders again
without the API in both cases.

NatronGitHub's fork of `openfx <https://github.com/NatronGitHub/openfx>`_
already passes all of this to a plug-in through its Support library: the
render arguments have ``isEnabledOpenCLRender``, ``isEnabledCudaRender``,
``isEnabledMetalRender`` and the queues ``pOpenCLCmdQ``, ``pCudaStream`` and
``pMetalCmdQ``, and the descriptor has ``setSupportsOpenCLRender``,
``setSupportsCudaRender``, ``setSupportsCudaStream``,
``setSupportsMetalRender`` and ``setSupportsCPURender``. The plug-ins use only
properties of OFX 1.5 and 1.5.1, so the OFX ABI doesn't change. OFX has no
property for HIP, or for `SYCL <https://www.khronos.org/sycl/>`_, the C++
programming model of oneAPI: those need an extension, discussed in
:ref:`maint-gpu-plugins-host`.

The hosts
---------

The standard says what a host may offer; which API reaches users depends on
what each host actually renders with.

.. list-table:: The GPU APIs that each host renders OFX plug-ins with
   :header-rows: 1
   :widths: 22 38 40

   * - Host
     - APIs
     - Source
   * - Natron 2.6
     - Metal (macOS), CUDA (Linux, Windows), OpenCL, OpenGL, tried in that
       order by default, then the CPU
     - ``enum class GPUApi`` in ``Engine/GPUApiOrder.h``, and
       :ref:`maint-gpu-contexts`
   * - Natron 2.5 and earlier
     - OpenGL only
     - their OpenGL render path, the only GPU path they have
   * - DaVinci Resolve
     - CUDA, OpenCL, Metal; never OpenGL
     - the OpenFX samples that Resolve installs (their README describes
       GainPlugin as a "Sample OpenFX plugin using the CUDA, OpenCL and Metal
       render support"), and README-hosts.txt: "render is always called with
       OpenGL disabled"
   * - the reference host
     - none: CPU only
     - its host description in README-hosts.txt lists no OpenGL render suite
       and no GPU property
   * - hostDemo (the openfx fork's small command-line host, which
       openfx-misc's render tests use) and the fork's Python host
     - OpenGL, OpenCL, Metal, CUDA
     - HostSupport's OpenCL, Metal and CUDA components, ``--gpu=…``

OpenCL is the API that reaches the most users soonest. It works in Natron on
every platform and GPU vendor (macOS has deprecated it but still ships it), it
works in Resolve on AMD and Intel GPUs, and it is the only GPU API whose
kernels the required Linux CI jobs can execute, on the `PoCL
<https://portablecl.org/>`_ CPU implementation (Natron's CI also has a fake
CUDA driver, which tests the host's calls but runs no kernel). Metal covers
the Mac users of both hosts, and Natron prefers it on macOS. CUDA covers
Resolve's default mode on NVIDIA GPUs, and Natron prefers it there; until the
plug-ins have it, Natron renders them with OpenCL on an NVIDIA GPU, and
Resolve, in that mode, on the CPU. OpenGL stays a low-priority
option for the simplest gathers: it reaches only Natron, needs a second
source in GLSL, whose handling of NaN is not guaranteed, is limited to
OpenGL 4.1 (no compute shaders) on macOS, and Resolve never enables it.
Shadertoy keeps its OpenGL render.

In openfx-misc, the latest major versions of these plug-ins render with OpenCL
on Linux and Windows, and with Metal on macOS: Blur, Laplacian, Sharpen,
Soften, ErodeBlur, Erode, Dilate, Transform, TransformMasked, CornerPin,
CornerPinMasked, Card3D, Reformat and GodRays. They declare these APIs through
SupportExt's ``ofxsGPUDescribe()``, and they still render on the CPU, always
for the settings that have no kernel: for the blurs, the recursive Gaussian
filters, the derivatives and the Periodic boundary; for the transforms, the
Downscale Filtering options Rows and Rows (compat), Directional Blur and a
choice of channels that leaves some out; for GodRays, the most extreme
downscales. An instance of a blur or a transform whose settings need the CPU
says so to the host (``OFX::GPUInstanceDecision``), which then doesn't try the
GPU. GodRays fails its GPU render instead, and the host renders the frame again
on the CPU.

The OCIO plug-ins of openfx-io can render with OpenGL (their Enable GPU Render
parameter, off by default). openfx-arena and openfx-gmic have no GPU render.
Shadertoy renders with OpenGL, with an OSMesa fallback on the CPU, and
TestOpenGL, in the Test bundle, exercises the OpenGL suite. The plug-in
documents of `CImgBlur
<https://github.com/NatronGitHub/openfx-misc/blob/master/CImg/Blur/CImgBlur.md>`_,
`ZDefocus
<https://github.com/NatronGitHub/openfx-misc/blob/master/CImg/ZDefocus/ZDefocus.md>`_,
DirBlur, GodRays, Distortion, VectorBlur, PIK and DenoiseSharpen each have a
section on the GPU, which describes the GPU render where there is one, and
otherwise how to port the plug-in, with its precision analysis; several of the
latter recommend OpenGL first, because they were written before Natron 2.6 had
the buffer APIs and before Resolve was weighed. `SupportExt
<https://github.com/NatronGitHub/openfx-supportext>`_ has the CPU building
blocks that the kernels mirror (the interpolation and downscale filters of
``ofxsFilter.h``, the Transform3x3 render of ``ofxsTransform3x3*``, and the
mask, mix and premultiplication of ``ofxsMaskMix.h``), the device layer of the
OpenCL and Metal renders (``ofxsGPU.h``) with the kernel code that the plug-ins
share (the ``gpu`` directory), and the OpenGL helpers that Shadertoy uses (the
glad loader, ``ofxsOGLFunctions.h`` and ``ofxsOGLDebug.h``).

How the kernels are built
-------------------------

Reaching both hosts with three APIs, and later five, means that the kernels
can't be written once per API: they would drift apart, and every later change
to a plug-in would need several twins. `Cycles
<https://www.cycles-renderer.org/>`_, Blender's path tracer, solves the same
problem for its kernels, and its source (Blender's ``intern/cycles``
directory, read at commit d812e054 of Blender's ``main``) shows four
mechanisms:

- **Per-device compatibility headers.** Each backend has a
  ``kernel/device/<backend>/compat.h`` (cpu, cuda, hip, metal, oneapi, optix)
  that defines the same macros differently: ``ccl_device`` is
  ``__device__ __inline__`` for CUDA and ``inline`` for oneAPI, ``ccl_global``
  is empty for CUDA and ``device`` for Metal, ``ccl_private`` is empty for CUDA
  and ``thread`` for Metal, and ``ccl_gpu_kernel(…)`` declares an entry point.
  The shared kernels are written with these macros only.
- **Per-device globals.** A ``globals.h`` per backend says where the
  parameters live (for CUDA, a structure in ``__constant__`` memory) and
  defines the accessors that every kernel uses.
- **A thin device layer.** An abstract device, a queue that enqueues kernels,
  and device memory objects, with one implementation per backend.
- **One build per backend.** CUDA builds binaries per GPU architecture plus
  PTX (NVIDIA's portable assembly, which the driver compiles for the GPU at
  load time), loaded through the driver API; HIP builds a fat binary per
  architecture; Metal installs the kernel sources and compiles them at run
  time with ``newLibraryWithSource``; oneAPI builds SYCL ahead of time for
  Intel GPUs, with a just-in-time image as the fallback; and the CPU build
  compiles the same kernels as C++.

SupportExt's GPU layer has the same structure at a much smaller scale, so that
every plug-in repository shares it; its documents `gpu-layer.md
<https://github.com/NatronGitHub/openfx-supportext/blob/master/doc/gpu-layer.md>`_
(the layer) and `gpu-filters.md
<https://github.com/NatronGitHub/openfx-supportext/blob/master/doc/gpu-filters.md>`_
(the filters and the transforms) are its reference. A kernel dialect header,
with one compatibility header per device (OpenCL C, the Metal Shading Language,
CUDA and HIP, SYCL, and C++), lets one source compile everywhere; since OpenCL
C 1.2 is one of the targets, the dialect has no templates and no references. A
helper in ``cmake/SupportExt.cmake`` embeds the kernel sources (OpenCL, Metal)
as strings, and the compiled CUDA kernels as data. A thin device layer
(``ofxsGPU.h`` and ``ofxsGPU.cpp``, with a source per backend) picks the API
from the render arguments, wraps the device images, loads OpenCL and the CUDA
driver at run time, so that it links nothing beyond the system drivers, builds
its programs and caches them in memory, and maps the errors to the OFX status
codes. Building the plug-ins thus needs no CUDA or OpenCL SDK. The C++ build of
every kernel lets CI test the kernel source on any machine, with no GPU (see
`Testing and precision`_).

**CUDA.** SupportExt's CUDA backend (its component ``GPU_CUDA``) loads the CUDA
driver API at run time, so that the bundles link neither the CUDA runtime nor
the driver. The proprietary driver is then a system library that the bundles
load, which the GPL's system-library exception covers; Natron 2.6 loads it the
same way for its own CUDA renders. clang compiles the kernels into PTX when the
plug-in is built, with no header or library of NVIDIA's: NVIDIA's nvcc would
put code of the CUDA Toolkit, which isn't under the GPL, into them, so it only
serves private builds. PTX doesn't depend on the operating system, and the
driver compiles it for its GPU at the first load. The backend needs a driver
for CUDA 12.0 or later (it calls ``cuCtxGetId``), while Natron's own CUDA
renders need one for CUDA 11.0 or later, so a plug-in with that backend sets the minimum.
No plug-in builds the backend yet: what is left is to build the kernels in the
release builds, to run them on a real NVIDIA GPU in CI, and to declare CUDA.
The `VFX Reference Platform <https://vfxplatform.com/>`_ lists no CUDA toolkit,
GPU driver or compute capability, so the guide's rule that shipped libraries
are no newer than the platform's (in :ref:`maint-guidelines-ci-and-packages`)
doesn't constrain CUDA.

Two things are not taken from Cycles. Cycles builds with fast math on every
device; the plug-ins build without it everywhere, since their handling of NaN
relies on its absence (:ref:`maint-reference-host-parity`). The device layer
therefore sets the compiler options of every API itself:

- **Metal** compiles with fast math by default, so the layer turns it off
  (``fastMathEnabled``, or the safe ``mathMode`` on macOS 15 and later).
- **OpenCL** C doesn't round single-precision division and square root
  correctly unless asked to, and the option that asks for it,
  ``-cl-fp32-correctly-rounded-divide-sqrt``, makes the build fail on a
  device that doesn't report ``CL_FP_CORRECTLY_ROUNDED_DIVIDE_SQRT``. The
  layer always passes it, since OpenCL C's minimum accuracy (2.5 ulp for
  division, 3 ulp for the square root) would break the precision rule; on a
  device without that capability, its renders fail before they start, and the
  host renders on the CPU. The layer builds its
  programs itself, with ``clBuildProgram``, rather than through
  ``kOfxOpenCLProgramSuite``: the suite's ``compileProgram(const char
  *pszProgramSource, int fOptional, void *pResult)`` takes no build options,
  and upstream says that "the host can add flags (such as
  -cl-denorms-are-zero) to the build call", which would break the rules of
  `Testing and precision`_.
- **CUDA** kernels are built without fast math and without flushing
  denormals to zero.

And no Cycles code is copied. Cycles is licensed under Apache-2.0, while
openfx-misc and SupportExt are GPLv2 or later, and the `FSF
<https://www.gnu.org/licenses/license-list.html#apache2>`_ considers Apache-2.0
compatible with GPLv3 but not with GPLv2, so copied Cycles files would make the
bundles effectively GPLv3. The mechanisms are therefore reimplemented in a
clean room, which also holds for the later changes of the layer:

- **The analysis side** reads Cycles and writes specifications and design
  documents that contain no code. They live in SupportExt's ``doc/``
  directory, in git, so that their provenance is recorded. Whoever has read
  the Cycles source is on the analysis side, the authors of this page
  included, and doesn't write the SupportExt layer.
- **The implementers** work from those documents only, without ever seeing
  the Cycles source. Their questions are asked and answered in prose, in the
  same documents, never with code.
- **Before a change of the SupportExt layer merges,** the analysis side compares
  it with Cycles for literal similarity, which also catches what an implementer may
  remember from an earlier reading.

This page, likewise, describes the mechanisms in its own words and cites the
Cycles source by name and commit only.

The steps
---------

With the order set by the costs and the structure set by the kernels, the
steps follow from what each one needs. The graph shows the dependencies, with
the finished steps in green; the list after it says what each step is.

.. mermaid::
   :alt: The finished steps are S0, the measures, S1, the device layer, the
         kernel dialect and the basic kernels in SupportExt, with OpenCL,
         Metal and the C++ build, S2, the Blur 5 family, S3, the filters and
         the Transform3x3 path, and S4, GodRays 2. S0 leads to S1. S1 leads to
         S2 and to S3. S3 leads to S4 and to S5, DirBlur, the distortion
         family and VectorBlur. S2 and S5 lead to S6, ZDefocus. S1 also leads
         to S7, CUDA, whose backend is done and which no plug-in uses. S8, in
         Natron, keeps images on the GPU between GPU nodes. Dotted links lead
         from S0 to S8; from S7 to S9, HIP and oneAPI through an OFX
         extension, a later option gated on a measurement; from S3 to S10,
         OpenGL for the simplest gathers, a low priority; and from S1 and S8
         to S11, the point operations, last.
   :caption: The steps and what each one needs; the finished ones are green,
             and dotted links lead to low-priority or optional steps, or to
             S8, which needs S0's figures but no plug-in step.

   flowchart TD
       S0["S0 measure: CPU timings,<br/>speed-up targets"] --> S1["S1 SupportExt: device layer,<br/>kernel dialect, basic kernels;<br/>OpenCL and Metal; C++ build"]
       S1 --> S2["S2 Blur 5 family"]
       S1 --> S3["S3 filters and Transform3x3,<br/>motion blur first"]
       S3 --> S4["S4 GodRays 2"]
       S3 --> S5["S5 DirBlur, distortion,<br/>VectorBlur"]
       S2 --> S6["S6 ZDefocus"]
       S5 --> S6
       S1 --> S7["S7 CUDA (backend done,<br/>no plug-in uses it)"]
       S0 -.-> S8["S8 Natron: images stay<br/>on the GPU between GPU nodes"]
       S7 -.-> S9["S9 HIP and oneAPI<br/>(later option, if measured faster)"]
       S3 -.-> S10["S10 OpenGL, simplest gathers<br/>(low priority)"]
       S1 -.-> S11["S11 point operations<br/>(last)"]
       S8 -.-> S11
       classDef done fill:#c8e6c9,stroke:#2e7d32,color:#000
       class S0,S1,S2,S3,S4 done

Every step keeps the CPU path as it is, and adds the GPU path next to it, for
the latest major of each plug-in only. Like the old majors, the options and
code that reproduce the reference host (Downscale Filtering's "Rows
(compat)", and the blocks of the ``<PLUGIN>_<XX>_COMPAT`` macros) get no GPU
path: they render on the CPU. The efforts below are estimates in
working weeks of one author with the review cycle.

These steps are done:

- **S0, measure.** The CPU timings of `Where the time goes`_. The copies and
  the speed of a kernel were not measured on a discrete GPU in Natron: they are
  the model's assumptions.
- **S1, the shared layer in SupportExt.** The device layer, the dialect and
  compatibility headers, the embedding helper, the C++ build of the kernels,
  and the basic kernels: the pixel fetch with its edge modes, inputs smaller
  than the render window (Natron renders the whole window in one GPU
  action), the mask, mix and premultiplication of ``ofxsMaskMix.h``, a
  separable 1D pass and a 2D gather. Metal compiles the same source at run
  time, on macOS 14.0 and later.
- **S2, the Blur 5 family.** The Quality path (reduce, blur, enlarge), the
  FIR Gaussian and the sampled Box, Triangle and Quadratic of Blur 5, then
  Laplacian, Sharpen and Soften 5 and ErodeBlur 5, and Dilate and Erode on the
  separable pass. The recursive and iterated-box filters of the older majors
  and of ChromaBlur, Bloom, EdgeExtend and EdgeDetect stay on the CPU.
- **S3, the filters and the Transform3x3 path.** The 13 interpolation
  filters of ``ofxsFilter.h`` with their Clamp and Deringing, with the weights
  computed in the kernel rather than by the texture unit, whose bilinear
  weights keep only a few bits; the downscale paths None, Supersampling, Exact
  and Feline; and the Transform3x3 path of Transform, CornerPin, Reformat and
  Card3D, with its motion blur (its matrices computed on the CPU in double).
  The positions are computed in pairs of floats, so that both paths pick the
  same pixels and branches but for ties, which the tests count. Left: kernels
  for Rows, for Directional Blur and for a choice of channels that leaves some
  out.
- **S4, GodRays 2.** Each of its Steps passes reads one transformed,
  filtered sample per pixel, so it reuses S3.

These steps are left:

- **S5, the other gathers.** DirBlur, the distortion family (STMap,
  IDistort, LensDistortion, whose summed-area table needs a parallel scan)
  and VectorBlur (whose scatter, in which each input pixel writes to many
  output pixels, becomes a gather). *Three to four weeks.*
- **S6, ZDefocus.** The per-pixel stages, the direct blurs, then the FFT
  path, with `VkFFT <https://github.com/DTolm/VkFFT>`_ (MIT licence; its OpenCL
  and Metal backends), added to SupportExt's layer once it is checked within
  the GPU threshold against `pocketfft
  <https://github.com/mreineck/pocketfft>`_, which stays the FFT of the CPU
  path. Memory is the risk: at 4K, a render with several buffers needs about
  1 GB of device memory, and ``kOfxStatGPUOutOfMemory`` makes the host render
  on the CPU. *Two to three weeks.*
- **S7, CUDA in the plug-ins.** The backend is in SupportExt (see `How the
  kernels are built`_). *One to two weeks for the rest.*
- **S8, images on the GPU between GPU nodes, in Natron.** Done within a
  frame for OpenGL (see :ref:`maint-gpu-chains`); left: CUDA, Metal and OpenCL,
  which the ports use, and a node with several consumers. *It raises the gains
  of every port and makes the point operations worth porting.*
- **S9, HIP and oneAPI**, a later option: only if a measurement on an AMD or
  Intel GPU shows OpenCL markedly slower than HIP or SYCL on the same GPU, and
  then once Natron has the extension. SupportExt's backends for them work
  under provisional property names, which no host defines.
- **S10, OpenGL**, low priority: at most the simplest gathers, for Natron
  2.5 and OpenGL-only setups, and only if users ask for it.
- **S11, the point operations**, last: Merge, Grade, ColorCorrect and the
  like gain little or nothing while Natron copies the images of their GPU API
  to RAM between nodes, but are cheap to port, and become worth it with S8.

Every GPU path is declared by default. Two switches turn them off for bug
reports and comparisons: the host's own preference where it has one (Natron
has a GPU API order, for all the nodes, per plug-in and per node), and the
environment variable ``OFXS_GPU_DISABLE``, which SupportExt's layer reads once
and which also covers hosts without such a preference, such as Resolve: ``1``
or ``all`` turns every API off, and a list such as ``opencl,metal`` only those.

Testing and precision
---------------------

Two render paths for one plug-in can drift apart, so each step comes with the
tests that hold them together. The reference is always the plug-in's CPU
render, from its CPU processors. SupportExt's tests compare the C++ build of
the kernels with the CPU processors in every CI job, without a GPU, the sweeps
of NaN and ±inf inputs included, so that a bug in the kernel source shows on any
machine; they also run the kernels on a device, PoCL on Linux and Windows and
Metal on macOS. openfx-misc's render tests have two GPU modes
(``RENDERTEST_GPU=opencl`` or ``metal``), which render each case again on the
GPU and compare it with the CPU render. Its required Linux CI job runs the
OpenCL mode on PoCL. The Metal mode runs on the developers' Macs, and the
CUDA tests of SupportExt on the NVIDIA GPU of the shared EC2 hosts, since no CI
runner has one: every change to a kernel or a compatibility header records a
local Metal run in its final reconciled review, and an EC2 CUDA run for
SupportExt's. Natron's own tests check what the host does when a GPU render
fails, with test plug-ins. Parity tests against the reference host, which has no
GPU render, check the CPU path.

The comparisons need thresholds. The CPU paths often sum in double, while
Metal has no double and consumer GPUs run it slowly, so a float GPU path
differs from its CPU path by about :math:`10^{-7}` relative per short sum, and
more for long ones. The guide's rule that refactors keep the output within a
few ulp covers changes to one path, not a second path, so GPU renders have a
rule of their own, in the guide's :ref:`maint-guidelines-code-plugins`.
Parity tests make two comparisons, each with its own threshold: the CPU
render against the reference host, under the rules of
:ref:`maint-reference-host-parity`, and the GPU render against the CPU
render, since a GPU's precision may be lower. For
the second, a GPU value :math:`g` and the CPU value :math:`c` of the same
channel of the same pixel must satisfy, by default,

.. math::

   |g - c| \le \max\left(10^{-5}\,|c|,\ 10^{-6}\right),

and a looser threshold is allowed only where the plug-in's precision analysis
(the "Porting to the GPU" section of its document) says why. Every channel of
every pixel keeps the same class of value (finite, NaN, +inf or -inf) on both
paths, and the kernels are deterministic: no atomics in sums, so that a
render gives the same result every time. A GPU path within its threshold
needs no version switch of the plug-in, and a refactor of a GPU kernel keeps
the output within a few ulp of the old kernel's on the same device.

Two of the steps left sum over far more values than the others, and their
precision analyses set how they meet the rule. The summed-area table of S5's
LensDistortion and IDistort reaches totals of about :math:`2 \cdot 10^{6}` at
1920×1080, where a plain float table would lose about 0.2 in absolute terms:
the table is built in double where the device has it, and otherwise as a
blocked float scan, and S5's precision analysis states the threshold that
each version meets, the default or a looser one with its reason. The float
FFT of S6's ZDefocus has an error relative to the norm of the whole image, so
a dark pixel next to an HDR highlight can be off by far more than
:math:`10^{-5}` of its own value: its precision analysis
gives the FFT path a looser threshold, relative to the norm of the image,
while the direct blurs keep the default.

Recommendations per plug-in
---------------------------

Whether a GPU path pays off depends on the plug-in and on its settings, and
the plug-ins don't switch their GPU path on or off per instance for speed: each
ported plug-in offers its GPU API for every instance whose settings have a GPU
path. A plug-in whose CPU render costs less than the copies of a GPU one asks
instead to render there only between GPU nodes (`Cheap plug-ins: GPU only between
GPU nodes`_). The timings and the model of `Where the time goes`_ therefore give one
recommendation per plug-in. Until Natron keeps the images of OpenCL, CUDA and
Metal renders on the GPU, small Blurs
and plain transforms may render slower on a discrete GPU than on the CPU, since
GPU renders are on by default; the table below says where, and the GPU API
order of the node (CPU first) turns the GPU off for such a node. Once Natron
keeps these images on the GPU between nodes (S8, next section), the copies that make
the cheap plug-ins lose today mostly go away, and the point operations move from
"not worth it" to "cheap to add".

.. list-table:: Gain of a GPU path per plug-in on a discrete GPU, with Natron's copies of today (model)
   :header-rows: 1
   :widths: 30 25 45

   * - Plug-in
     - Gain
     - State
   * - Transform, CornerPin, Reformat, Card3D with motion blur
     - 11–18×
     - done (S3)
   * - the same, without motion blur
     - none (about 1×)
     - done with S3; gains only when images stay on the GPU
   * - GodRays 2
     - 6×, at Steps 5
     - done (S4)
   * - Blur 5 family
     - up to 2× at the default Quality, 4× at a high one
     - done (S2); gains more when images stay on the GPU
   * - ZDefocus
     - 15–24×
     - to port (S6)
   * - DirBlur, VectorBlur
     - 2–17×, 9×
     - to port (S5)
   * - IDistort with a blur, LensDistortion
     - 14×, 7×
     - to port (S5)
   * - STMap, IDistort without a blur
     - 4–5×
     - to port (S5)
   * - Blur 3 and 4, ChromaBlur, Bloom, EdgeExtend, EdgeDetect (recursive and
       iterated-box filters)
     - poor fit for a GPU
     - stay on the CPU
   * - Merge, Grade, ColorCorrect and the other point operations; Crop,
       Shuffle
     - little or none
     - last (S11), once images stay on the GPU (S8)

Cheap plug-ins: GPU only between GPU nodes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

A plug-in whose CPU render costs less than copying its images to the GPU and back
sets ``kNatronOfxImageEffectPropGPUOnlyInChain`` to 1, with ``setGPUOnlyInChain(true)``
of the Support library. Natron then renders its nodes with a GPU API only if at least
one image input and one reader of the node render with this API, directly or through
other nodes with the property (:ref:`maint-gpu-only-in-chain` gives the exact rule).

- **On the descriptor** when every setting is cheap. An instance starts with the value
  of its descriptor.
- **On the instance** when it depends on the settings: in the constructor of the
  effect and in ``changedParam()``, like the GPU support of the instance. Natron reads
  the value at each render. It is one value for all the APIs and for all the frames. A
  plug-in that is cheap on one platform only sets it there.
- **Without the host's support**, the property can't be set, and ``setGPUOnlyInChain()``
  returns false: the host would render the effect on the GPU everywhere. The plug-in
  then declares no GPU render, if a GPU render alone is slower than the CPU's. Natron's
  host descriptor has the property since Natron applies the rule.
- **Settings without a GPU path** still take the GPU support away from the instance:
  the property doesn't replace it, and the nodes around must know that this one renders
  on the CPU.

To check a plug-in, render with ``NATRON_GPU_RENDER_LOG=1``: a node that could have
rendered on the GPU, but isn't between GPU nodes, prints "CPU render: <node> frame <t>
(not between GPU nodes, else <API>)". To test its GPU render alone, give the node its
own GPU API order, which turns the rule off for it.

.. _maint-gpu-plugins-host:

In the host
-----------

The gains above depend as much on Natron as on the plug-ins, because Natron
decides how images reach a GPU node and where they go after it. This section
describes what Natron's RB-2.6 branch does with a GPU render today, then what
is decided for it, and last the open question of an extension for HIP and
oneAPI, if they come.

How Natron renders a GPU node today
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``Engine/GPURender.h`` gives the four APIs one mechanism, which
:ref:`maint-gpu-contexts` describes in full. ``enum class GPUApi`` lists them
in their default order, Metal, CUDA, OpenCL, OpenGL, and
``chooseGPUApi()`` picks the first one that the GPU API order of the node allows
(above the CPU, or anywhere in the list if the plug-in can't render on the CPU),
that the plug-in supports and that every level allows (the
Preferences, the project, the node and a device for the frame), else the CPU. The buffer APIs (OpenCL,
Metal, CUDA) share ``GPUBufferBackend``: a frame tree uses one device per API,
and leases a queue only while a GPU render action runs
(``GPUFrameResources``).

Each render with a buffer API is a ``GPURenderSession``. When the plug-in
fetches an input, the session's ``getImage()`` copies the CPU image to the API,
and after the action, ``readOutput()`` waits for the queue and copies the
render window back into the host's output image. With these APIs, the images between nodes are therefore always in RAM: two
consecutive GPU nodes each pay an upload and a read-back. Between two OpenGL
nodes, the image stays on the GPU (next section). On Metal, HostSupport's buffers are in shared
storage, so on Apple Silicon the copies stay in the one memory that the CPU
and the GPU share, but they are copies all the same.

A GPU render is never cached. ``EffectInstance::renderRoI()``
(``Engine/EffectInstanceRenderRoI.cpp``) creates no cache entry when it
renders with a GPU API, and for a plug-in that can also render on the CPU, it
doesn't choose a buffer API for a render that must be cached: a node whose
caching is forced, one that the frame visits more than once (several
consumers), or one fetched at another time than its caller's. Such a node
renders on the CPU. The visits aren't counted through a Dot or a disabled node:
a node with several consumers behind one renders on the GPU once for each, unless
the rule of ``kNatronOfxImageEffectPropGPUOnlyInChain`` applies to it (not when the node
or its plug-in has its own GPU API order). A buffer API also requires a single output plane. Only
the frame's thread renders on a GPU, with the whole render window in one
action, so a GPU render replaces a multithreaded CPU render of the same
window. Natron provides the OpenCL program suite, and keeps the program
binaries in a per-user cache.

.. _maint-gpu-chains:

Images that stay on the GPU between two nodes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The copies are what makes the point operations, the small blurs and the
plain transforms worthless on a discrete GPU, and they cap the gains of every
other port. Within a frame, Natron therefore leaves the image on the GPU between two
connected nodes that render with OpenGL: *n* OpenGL nodes in a row make one
upload and one read-back. A plug-in gets a texture from ``clipLoadTexture``
whatever its origin, so neither OFX nor the plug-ins change.

**How it works** (``Engine/GPUChain.h``). The node that reads an image (the
consumer) says in ``RenderRoIArgs::gpuTarget`` which GPU API it renders with.
``renderRoI()`` of the node that makes it (the producer) then decides, when it
allocates its output, whether to keep it on the GPU: the output is an
``Image`` without pixels in RAM (``Image::isRAMValid()`` is false), which
holds HostSupport's image of the texture. The texture belongs to one OpenGL
context, and no thread holds a context between two renders, so the next OpenGL
render of the frame asks for that context by name and waits until it is free
(``GPUContextPool::acquireContext()``). Whatever needs the pixels in RAM
later, such as a plug-in that calls ``clipGetImage`` in its OpenGL render,
calls ``OpenGLFrameLease::ensureRAM()``, which copies them then, also in a function
of the multi-thread suite: those run on the render's thread. The image is
freed as soon as the consumer has read it, or, if the consumer got a copy of
its texture (below), when the frame's render ends.

**When it goes through RAM.** The producer's image is copied to RAM, as it
always was, when:

- one of the two nodes renders on the CPU, or with another GPU API. Each node
  follows its own GPU API order: a chain never changes the API of a node. Dots,
  disabled nodes and nodes that are identity don't render: the image goes
  through them on the GPU;
- the image must be cached: several nodes read it, its caching is forced, or it is
  read at another time than the frame's. Such a node renders on the CPU,
  since a GPU render isn't cached, unless its plug-in can't: it then renders with
  OpenGL once per reader;
- Natron has work to do on the pixels after a render: the host's mask, mix or
  channel boxes, or a conversion to other components or to another bit depth;
- the plug-in renders several planes, or a paint stroke is being drawn;
- the render may not wait for an OpenGL context: on the main thread (a
  preview, an analysis);
- OpenGL can't render one of the two nodes now, so the node renders on the CPU, or
  with another GPU API, for this frame: no context is free and the render
  may not wait for one, or the node's OpenGL render needed an input that another thread was
  using. Waiting for that input with the context held could deadlock. The
  log says ``OpenGL render not possible (no-context)`` or ``(input-busy)``,
  not ``failed``;
- the images already kept on the device take a quarter of its memory (1 GB
  if the driver doesn't tell how much it has). The textures of an aborted frame count
  until they are deleted.

NaN values are converted ("Convert NaN values" in the Preferences) when the
image reaches RAM, at the end of a chain: a node in the chain reads the values
that the previous one wrote. A plug-in that loads the texture of an input,
frees it, and loads it again (or fetches it with ``clipGetImage``) in the same
render gets the right pixels, but the nodes above render twice. Natron then
remembers it as long as the node exists, and the next renders make a copy of the
texture on the GPU instead: load each input once.

**How to check it.** With ``NATRON_GPU_RENDER_LOG=1``, Natron prints, next to
the line of each OpenGL render, the images that were copied:

.. code-block:: text

   GPU transfers: OpenGL Blur1 frame 1 uploads=1 readbacks=0 reused=0 kept=1 copies=0 ...
   GPU transfers: OpenGL Grade1 frame 1 uploads=0 readbacks=1 reused=1 kept=0 copies=0 ...
   GPU transfers: total OpenGL frame 1 uploads=1 readbacks=1 reused=1 kept=1 copies=0 ...
   GPU chain broken: Blur2 -> Grade2 frame 1 reason=host-mask ...

``reused`` counts the inputs that were on the GPU already, ``kept`` the outputs
that stayed there, and ``copies`` the copies within the GPU. A "late" line is
an image that was kept, then needed in RAM after all. A "GPU chain broken" line
says why an image between two nodes that have a GPU render went through RAM,
with one of the reasons of ``enum class GPUChainBreak``. To compare with the renders
without the chains, a script can turn the hidden setting ``chainGPURenders``
off (``natron.getSettings().getParam("chainGPURenders").set(False)``).

**What is left.** CUDA, Metal and OpenCL renders still copy each image
(the log says ``api-not-chained-yet``): their images aren't tied to a context,
but the queues of the producer and of the consumer have to be ordered. A node
with several consumers is to render on the GPU too. The open design points are:

a. **Across frames.** An image only stays on the GPU within a frame. Keeping device images
   across frames, evicted under device memory pressure, would also let the
   nodes that must be cached render on the GPU, and its eviction order meets
   the questions of :ref:`maint-planned-cache-eviction`.
b. **Cheaper copies where a copy remains.** On Apple Silicon, a RAM image
   could be wrapped as a Metal buffer without a copy, which needs
   page-aligned image allocations; page-locked host memory would speed up the
   CUDA and OpenCL transfers.

**A later goal: sharing between the APIs.** Once images stay on the GPU
within one API, a later goal is to share them between APIs on the same
device (OpenCL, CUDA, Metal and OpenGL buffers that interoperate), so that a
chain that mixes plug-ins of different APIs makes no copy between the GPU and
the CPU either.

Open question: a HIP and oneAPI extension
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Upstream ``ofxGPURender.h`` defines, for each buffer API, a "supported"
property on the host and the plug-in, an "enabled" property in the render
actions, and a queue: ``kOfxImageEffectPropCudaRenderSupported``,
``kOfxImageEffectPropCudaEnabled``,
``kOfxImageEffectPropCudaStreamSupported`` and
``kOfxImageEffectPropCudaStream`` for CUDA, and the same for Metal and
OpenCL. It defines nothing for HIP or for SYCL (oneAPI), and the extensions
of NatronGitHub's openfx fork, in `include/ofxNatron.h
<https://github.com/NatronGitHub/openfx/blob/master/include/ofxNatron.h>`_,
have no GPU property either. AMD and Intel GPUs already render through OpenCL
in Natron, so these APIs would bring native paths, not new hardware. They
are therefore a later option, taken only if a measurement shows OpenCL
markedly slower than HIP or SYCL on the same AMD or Intel GPU (step S9).

HIP and oneAPI would need an OFX extension, once the measurement justifies
them. It would follow the upstream pattern, with Natron names, in
``ofxNatron.h``: for HIP, a "supported" property, an "enabled" property, a
stream property (a ``hipStream_t``) and a "stream supported" property, all like
CUDA's; for oneAPI, the same with a SYCL queue. A SYCL queue is a C++ object,
so passing a ``sycl::queue*`` would tie the host and the plug-ins to one SYCL
runtime, while passing the `Level Zero
<https://github.com/oneapi-src/level-zero>`_ handles beneath it (Intel's
low-level GPU interface, under SYCL) keeps a C interface. On the Natron side,
each API would be a new ``GPUApi`` with its backend and its HostSupport
component, the latter made in the openfx fork first. Hosts that don't know the
extension ignore its properties, so a plug-in would declare OpenCL as well. The
open points are:

a. **Its names and values**: Natron properties in ``ofxNatron.h``, with the
   option of proposing them upstream later, which only the maintainer would
   do.
b. **The SYCL interface**: a ``sycl::queue*``, or Level Zero handles.
c. **The order**: where HIP and oneAPI go in ``GPUApi``, before or after
   OpenCL.
