.. _maint-gpu-plugins:

GPU renders for the plug-ins
============================

**TL;DR:** the heaviest plug-ins of openfx-misc (the blurs, the transforms
with motion blur, GodRays and the other gathers (filters in which each output
pixel reads many input pixels), then ZDefocus) are to get GPU renders next to
their CPU renders, from one kernel source that compiles for OpenCL and Metal
first, then CUDA, in the way Blender Cycles builds its kernels. Natron already
renders plug-ins with these APIs, but it copies every GPU node's images to RAM
and back, which caps the gains; Natron is to keep images on the GPU between
consecutive GPU nodes instead.

The two real projects of `Natron-Tests
<https://github.com/NatronGitHub/Natron-Tests>`_, `BayMax
<https://github.com/NatronGitHub/Natron-Tests/tree/master/integration/BayMax>`_
and `Spaceship
<https://github.com/NatronGitHub/Natron-Tests/tree/master/integration/Spaceship>`_,
show where the render time goes once their nodes are upgraded to the latest
major version of each plug-in. In Spaceship, the fourteen Blur nodes take about
60 % of the time, and the one Transform with motion blur about 10 %. In BayMax,
a single GodRays node takes about 86 %. The point operations (Merge, Grade and
the like), the crops and the plain transforms are cheap: on a discrete GPU, the
copies that Natron makes for each GPU node would cost more than they save.
Porting the heavy nodes would make Spaceship about 2× faster per frame and
BayMax about 7× faster. All these figures are **estimates from operation
counts**: nothing was timed yet, and the first step of the plan times them.

The OFX side is ready. OFX 1.4 has the OpenGL render suite, OFX 1.5 adds
renders with CUDA, Metal and OpenCL, in which the host passes device buffers
and a queue, and OFX 1.5.1 lets a plug-in say whether it can still render on
the CPU. A plug-in that keeps its CPU render and only adds a GPU API still
works on OFX 1.4 hosts and on hosts with partial OFX support, which never
enable the API. Natron 2.6 renders with all four APIs, DaVinci Resolve with
CUDA, OpenCL and Metal, and the reference host with none. A kernel written once
for the buffer APIs therefore reaches both Natron and Resolve, while an OpenGL
port would reach Natron alone, from a second source in GLSL.

Most choices are decided. The heavy gathers come first and the point
operations last, and the old majors stay on the CPU. The kernels follow the
build mechanisms of Cycles (one kernel source, one compatibility header per
device, and the same source compiled as C++, which tests the kernels without a
GPU), reimplemented in a clean room in SupportExt, which
holds the cross-GPU layer. OpenCL and Metal come first, then CUDA; OpenGL
has a low priority. `HIP <https://github.com/ROCm/HIP>`_ (AMD's GPU API) and
`oneAPI
<https://www.intel.com/content/www/us/en/developer/tools/oneapi/overview.html>`_
(Intel's) are a later option, taken only if a measurement shows OpenCL
markedly slower on the same AMD or Intel GPU, and then through a Natron OFX
extension, since OFX defines no properties for them. A GPU render matches the
CPU render within a relative :math:`10^{-5}`, with an absolute floor of
:math:`10^{-6}`, unless the plug-in's precision analysis says why it needs a
looser threshold. GPU renders are on by default, and a host preference or an
environment variable turns them off. In Natron, images stay on the GPU
between consecutive GPU nodes, and sharing buffers between the APIs may
come later. What remains open is listed in the last two sections: the
details of the images kept on the GPU and of a Natron extension for HIP and
oneAPI, and the licence check for shipping CUDA kernels.

This page first shows **where the time goes** in the two projects, since that
sets the order of the work. It then explains **the OFX side**, what the
standard offers a plug-in, and **the hosts**, which API each one renders with.
**How the kernels are built** describes the Cycles mechanisms and their
smaller reimplementation in SupportExt. **The plan** gives the steps in
dependency order, with a graph, and **Testing and precision** says how each GPU
path is checked against its CPU path. **Recommendations per plug-in** says
which plug-ins gain from a GPU path and which don't. **In the host** describes
what Natron does today with a GPU render, what is decided for it, and what is
still open. The page ends with the **open questions for the plug-ins**.

Where the time goes
-------------------

The order of the work follows from the cost of the nodes that users actually
compose with, so the analysis starts from two real composites: BayMax, a robot
over a plate (105 nodes), and Spaceship, a CG spaceship shot (122 nodes). Of
the openfx-misc nodes they hold, the most common are Merge (50), Blur (24),
Transform (18), Crop (14) and Grade (13). A plug-in's major is the first
number of its version, and a new major may change the output, so Natron keeps
the major that a project was saved with. The projects were saved with old
majors of the plug-ins, so each node was
mapped to the latest major of its plug-in with its settings kept, as if a user
had re-created it:

- **Blur 3 becomes Blur 5.** The FIR Gaussian replaces the recursive Gaussian
  and the Quasi-Gaussian; the sizes (0 to 65 pixels, and one of 150 by 8),
  the Box filter and the edges are kept.
- **Transform 1 becomes Transform 2**, whose Downscale Filtering is Exact by
  default; the scales, many of them anisotropic downscales, and the Motion
  Blur of one node are kept.
- **GodRays 1 becomes GodRays 2**, whose cost for its Steps parameter is
  Steps passes rather than :math:`2^{\text{Steps}}` samples per pixel.

The cost model then counts the operations per pixel of each node on a
960×540 frame, the size of the projects' sources, on 8 CPU threads. For a GPU
render in Natron on a discrete GPU, it assumes about 1.6 ms per node for the
upload of the inputs, the read-back of the output and the launch, and a
kernel that takes about 1/30 of the CPU time; both are assumptions, which the
first step of the plan measures. The one measured figure behind it is
GodRays 2's: 1.4 s for a 1920×1080 frame at Steps 5, in `GodRays.md
<https://github.com/NatronGitHub/openfx-misc/blob/master/GodRays/GodRays.md>`_.
Every other number in this section is an estimate.

.. list-table:: Estimated cost per 960×540 frame, after the upgrade to the latest majors
   :header-rows: 1
   :widths: 14 14 40 32

   * - Project
     - CPU, 8 threads
     - Heaviest nodes (share of the CPU time)
     - With the heavy nodes on a discrete GPU
   * - Spaceship
     - 116 ms
     - Blurs 60 %, Transforms 22 % (the one with motion blur: 10 %), point
       operations 17 %
     - about 60 ms with Blur 5 and the transforms ported: **about 2×**
   * - BayMax
     - 408 ms
     - GodRays 86 %, Blurs 8 %, point operations 5 %
     - about 54 ms with Blur 5 and GodRays 2 ported: **about 7×**; without
       GodRays, only about 5 % faster

Per node, a Blur of size 4 or more gains an estimated 2–5×, the Transform
with motion blur about 6×, and GodRays about 25×. Smaller blurs, plain Cubic
transforms and point operations gain nothing on a discrete GPU, because their
CPU render costs less than the copies. They would gain if the copies were
cheaper, as on Apple Silicon, where the CPU and the GPU share one memory and
Metal buffers are copied within it, or if the images stayed on the GPU
between nodes, as in hosts that keep them there. With no copy cost at all,
Spaceship would be an estimated 3–4× faster.

Three conclusions shape the plan. The Blur family is the heavy node that
matters most often, and it needs only the shared basics, so it comes first.
The transforms matter through motion blur, not through their filters, so the
motion blur is ported first. A single GodRays outweighs everything else in
BayMax, and it reuses the transform sampling, so it comes right after the
transforms.

The OFX side
------------

Those ports need a way for a host to hand a plug-in GPU images, and the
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
themselves (step S3).

**Keeping the CPU render.** OFX 1.5.1 adds
``kOfxImageEffectPropCPURenderSupported``, "true" by default, and upstream
``main`` says that a host "SHOULD NOT offer a plug-in that sets this property
to "false" if none of these GPU APIs is supported by both the host … and the
plug-in". Every port keeps the property at "true" and keeps the CPU render, so
an OFX 1.4 host, or a host with partial OFX support (openfx-misc's
`README-hosts.txt
<https://github.com/NatronGitHub/openfx-misc/blob/master/README-hosts.txt>`_),
which never enables a GPU API, renders the plug-in on the CPU exactly as
today. A GPU render that fails returns ``kOfxStatGPURenderFailed`` or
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
``setSupportsMetalRender`` and ``setSupportsCPURender``. The plan uses only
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
Resolve's default mode on NVIDIA GPUs, and Natron prefers it there, but its
toolchain waits for a licence check first. OpenGL stays a low-priority
option for the simplest gathers: it reaches only Natron, needs a second
source in GLSL, whose handling of NaN is not guaranteed, is limited to
OpenGL 4.1 (no compute shaders) on macOS, and Resolve never enables it.
Shadertoy keeps its OpenGL render.

In openfx-misc, the latest major versions of these plug-ins render with OpenCL
on Linux and Windows, and with Metal on macOS: Blur, Laplacian, Sharpen,
Soften, ErodeBlur, Erode, Dilate, Transform, TransformMasked, CornerPin,
CornerPinMasked, Card3D, Reformat and GodRays. They declare these APIs through
SupportExt's ``ofxsGPUDescribe()``, and they still render on the CPU.
Shadertoy renders with OpenGL, with an OSMesa fallback on the CPU, and
TestOpenGL, in the Test bundle, exercises the OpenGL suite. The plug-in
documents of `CImgBlur
<https://github.com/NatronGitHub/openfx-misc/blob/master/CImg/Blur/CImgBlur.md>`_,
`ZDefocus
<https://github.com/NatronGitHub/openfx-misc/blob/master/CImg/ZDefocus/ZDefocus.md>`_,
DirBlur, GodRays, Distortion, VectorBlur, PIK and DenoiseSharpen each have a
"Porting to the GPU" section with its precision analysis; several of them
recommend OpenGL first, because they were written before Natron 2.6 had the
buffer APIs and before Resolve was weighed. `SupportExt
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

The plug-ins would use the same structure at a much smaller scale, in
SupportExt, so that every plug-in repository shares it. A kernel dialect
header, with one compatibility header per device (OpenCL C, the Metal Shading
Language, CUDA, later HIP and SYCL, and C++), lets one source compile
everywhere; since OpenCL C 1.2 is one of the targets, the dialect has no
templates and no references. A helper in ``cmake/SupportExt.cmake`` embeds the
kernel sources (OpenCL, Metal) as strings, and the compiled CUDA kernels as
data. A thin device layer (a new ``ofxsGPU.h`` and ``ofxsGPU.cpp``) picks the
API from the render arguments, wraps the device images, loads OpenCL and the
CUDA driver at run time, so that it links nothing beyond the system drivers,
builds and caches its OpenCL programs, and maps the errors to the OFX status
codes. Building the plug-ins thus needs no CUDA or OpenCL SDK; only the CUDA
kernels need a CUDA compiler, on one builder (see the last section). The
C++ build of every kernel lets CI test the kernel source on any machine, with
no GPU (see `Testing and precision`_).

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
  layer passes it only where the device reports that capability; elsewhere,
  the plug-in's precision analysis covers OpenCL C's minimum accuracy of
  2.5 ulp for division and 3 ulp for the square root. The layer builds its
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
clean room:

- **The analysis side** reads Cycles and writes specifications and design
  documents that contain no code. They live in SupportExt's ``doc/``
  directory, in git, so that their provenance is recorded. Whoever has read
  the Cycles source is on the analysis side, the authors of this page
  included, and doesn't write the SupportExt layer.
- **The implementers** work from those documents only, without ever seeing
  the Cycles source. Their questions are asked and answered in prose, in the
  same documents, never with code.
- **Before the SupportExt layer merges,** the analysis side compares it with
  Cycles for literal similarity, which also catches what an implementer may
  remember from an earlier reading.

This page, likewise, describes the mechanisms in its own words and cites the
Cycles source by name and commit only.

The plan
--------

With the order set by the costs and the structure set by the kernels, the
steps follow from what each one needs. The graph shows the dependencies; the
list after it gives the order in which the steps are done, S0 to S11.

.. mermaid::
   :alt: Step S0 measures the CPU timings and the copy costs. It leads to S1,
         the device layer, the kernel dialect and the basic kernels in
         SupportExt, with OpenCL, Metal and the C++ build. S1 leads to S2, the
         Blur 5 family, and to S3, the filters and the Transform3x3 path with
         motion blur first. S3 leads to S4, GodRays 2, and to S5, DirBlur, the
         distortion family and VectorBlur. S2 and S5 lead to S6, ZDefocus. S1
         also leads to S7, the CUDA backend. S8, in Natron, keeps images on
         the GPU between GPU nodes, and uses S0's measured copy costs. Dotted
         links lead from S0 to S8; from S7 to S9, HIP and oneAPI through an
         OFX extension, a later option gated on a measurement; from S3 to
         S10, OpenGL for the simplest gathers, a low priority; and from S1
         and S8 to S11, the point operations, last.
   :caption: The steps of the plan and what each one needs; dotted links lead
             to low-priority or optional steps, or to S8, which needs S0's
             figures but no plug-in step.

   flowchart TD
       S0["S0 measure: CPU timings,<br/>copy costs, speed-up targets"] --> S1["S1 SupportExt: device layer,<br/>kernel dialect, basic kernels;<br/>OpenCL and Metal; C++ build"]
       S1 --> S2["S2 Blur 5 family"]
       S1 --> S3["S3 filters and Transform3x3,<br/>motion blur first"]
       S3 --> S4["S4 GodRays 2"]
       S3 --> S5["S5 DirBlur, distortion,<br/>VectorBlur"]
       S2 --> S6["S6 ZDefocus"]
       S5 --> S6
       S1 --> S7["S7 CUDA backend"]
       S0 -.-> S8["S8 Natron: images stay<br/>on the GPU between GPU nodes"]
       S7 -.-> S9["S9 HIP and oneAPI<br/>(later option, if measured faster)"]
       S3 -.-> S10["S10 OpenGL, simplest gathers<br/>(low priority)"]
       S1 -.-> S11["S11 point operations<br/>(last)"]
       S8 -.-> S11

Every step keeps the CPU path as it is, and adds the GPU path next to it, for
the latest major of each plug-in only. Like the old majors, the options and
code that reproduce the reference host (Downscale Filtering's "Rows
(compat)", and the blocks of the ``<PLUGIN>_<XX>_COMPAT`` macros) get no GPU
path: they render on the CPU. The efforts below are estimates in
working weeks of one author with the review cycle, and the gains are the
estimates of the cost model.

1. **S0, measure.** Time the cases of the cost model with hostDemo, among them
   Spaceship's blur sizes 1 to 60, its Transform with motion blur, and
   GodRays 2 at Steps 5, and measure the two assumptions of the cost model,
   the cost of the copies per GPU node and the speed of a kernel. The timings
   check the estimates and the recommendations per plug-in. *Two to three
   days.*
2. **S1, the shared layer in SupportExt.** The device layer, the dialect and
   compatibility headers, the embedding helper, the C++ build of the kernels,
   and the basic kernels: the pixel fetch with its edge modes, inputs smaller
   than the render window (Natron renders the whole window in one GPU
   action), the mask, mix and premultiplication of ``ofxsMaskMix.h``, a
   separable 1D pass and a 2D gather. Metal compiles the same source at run
   time, on macOS 14.0 and later. *No user-visible gain by itself; three to
   five weeks.*
3. **S2, the Blur 5 family.** The Quality path (reduce, blur, enlarge), the
   FIR Gaussian and the sampled Box, Triangle and Quadratic of Blur 5, then
   Laplacian, Sharpen and Soften 5 and ErodeBlur 5, and Dilate and Erode on the
   separable pass. The recursive and iterated-box filters of the older majors
   and of ChromaBlur, Bloom, EdgeExtend and EdgeDetect stay on the CPU. This
   step also adds GPU modes to openfx-misc's render tests and PoCL to its
   Linux CI. *An estimated 2–5× per node from size 4; about two weeks.*
4. **S3, the filters and the Transform3x3 path.** The 13 interpolation
   filters of ``ofxsFilter.h`` with their Clamp and Deringing, and the
   downscale paths, with the weights computed in the kernel rather than by the
   texture unit, whose bilinear weights keep only a few bits; then the
   Transform3x3 path of Transform, CornerPin, Reformat and Card3D, motion blur
   first (its matrices computed on the CPU in double), then the plain filters.
   The values that pick a pixel or a branch (sample positions under Impulse
   and ``floor``, thresholds) are computed so that both paths agree, or the
   precision analysis says how the tests leave out such ties.
   *An estimated 5–20× with motion blur, none for a plain Cubic transform;
   four to five weeks.*
5. **S4, GodRays 2.** Each of its Steps passes reads one transformed,
   filtered sample per pixel, so it reuses S3. *An estimated 20–30×; one to
   two weeks.*
6. **S5, the other gathers.** DirBlur, the distortion family (STMap,
   IDistort, LensDistortion, whose summed-area table needs a parallel scan)
   and VectorBlur (whose scatter, in which each input pixel writes to many
   output pixels, becomes a gather). *An estimated 5–100× for DirBlur and
   VectorBlur, 1–10× for the distortion family; three to four weeks.*
7. **S6, ZDefocus.** The per-pixel stages, the direct blurs, then the FFT
   path, with `VkFFT <https://github.com/DTolm/VkFFT>`_ (MIT licence; Vulkan,
   CUDA, HIP, OpenCL, Level Zero and Metal backends) or a GPU port of the
   algorithm of `pocketfft <https://github.com/mreineck/pocketfft>`_, which
   the CPU FFT path uses by default. The choice is made at this step, from the
   timings of S0 and of the Blur 5 family (S2). Memory is the risk: at 4K, a
   render with several buffers needs about 1 GB of device memory, and
   ``kOfxStatGPUOutOfMemory`` makes the host free memory and retry, or fall
   back. *An estimated 10–50×; two to three weeks.*
8. **S7, the CUDA backend**, once its licence check is done: the same kernels
   through the CUDA compatibility header, with the driver API loaded at run
   time. *One to two weeks.*
9. **S8, images on the GPU between GPU nodes, in Natron.** The host change
   decided in :ref:`maint-gpu-plugins-host`, within a frame first. It uses
   S0's measured copy costs, but doesn't depend on the plug-in steps, and can
   run alongside them. *It raises the
   gains of every port and makes the point operations worth porting; an
   estimated three to five weeks for the version within a frame.*
10. **S9, HIP and oneAPI**, a later option: only if S0's method, applied to
    an AMD or Intel GPU, shows OpenCL markedly slower than HIP or SYCL on the
    same GPU, and then once Natron has the extension: the same kernels
    through their compatibility headers.
11. **S10, OpenGL**, low priority: at most the simplest gathers, for Natron
    2.5 and OpenGL-only setups, and only if users ask for it.
12. **S11, the point operations**, last: Merge, Grade, ColorCorrect and the
    like gain nothing while Natron copies images to RAM between nodes, but are
    cheap to port once S1 exists, and become worth it with S8.

Every GPU path is declared by default. A switch turns them off for bug
reports and comparisons: the host's own preference where it has one (Natron
has a GPU API order, for all the nodes, per plug-in and per node), and an environment
variable read by the SupportExt layer, which also covers hosts without such a
preference, such as Resolve.

The plug-in steps S0 to S7 are an estimated four to six months of work.
Natron's S8 adds three to five weeks, alongside them; HIP, oneAPI, OpenGL
and the point operations are not counted. The first user-visible gain,
Blur 5, would come about six to eight weeks after the start, and GodRays 2
about twelve weeks after it.

Testing and precision
---------------------

Two render paths for one plug-in can drift apart, so each step comes with the
tests that hold them together. The reference is always the plug-in's CPU
render, from its CPU processors. Every GPU render is compared with the CPU
render of the same case, including the sweeps of NaN and ±inf inputs that the
plug-ins' tests already have, and the C++ build of the kernels is compared
with the same CPU processors in every CI job, without a GPU, so that a bug in
the kernel source shows on any machine. openfx-misc's render tests gain GPU
modes (OpenCL, Metal, CUDA) next to the OpenGL one, so that their interface
only grows. The required Linux CI jobs run OpenCL on PoCL; the informative
macOS job and the developers' Macs run Metal; CUDA runs on the NVIDIA GPU of
the shared EC2 hosts. Since Natron prefers Metal on macOS and CUDA on NVIDIA
GPUs, every change to a kernel or a compatibility header also records a
local Metal run and an EC2 CUDA run in its final reconciled review. A test of
the fallback sets the SupportExt environment variable to a test-only value
that makes the GPU render return ``kOfxStatGPURenderFailed``, then
``kOfxStatGPUOutOfMemory``, and checks that the host's render on the CPU
gives the CPU render's image. Reference-host parity tests and Natron-Tests'
render regressions run with GPU renders off (through the same environment
variable, or Natron's preference), so that their thresholds and references
stay those of the CPU path on every platform; the GPU path is checked by the
GPU-against-CPU comparison. Natron-Tests would get upgraded copies of
BayMax and Spaceship as a GPU benchmark and a GPU-versus-CPU test.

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

Two steps sum over far more values than the others, and their precision
analyses set how they meet the rule. The summed-area table of S5's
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
the plug-ins don't switch their GPU path on or off per instance: each ported
plug-in declares its GPU API for every instance. The cost model therefore
gives one recommendation per plug-in, to be checked by S0's timings. Until
Natron keeps images on the GPU, small Blurs and plain transforms may render
slower on a discrete GPU than on the CPU, since GPU renders are on by
default; the table below says where, and Natron's per-node switch turns the
GPU off for such a node. Once Natron keeps images on the GPU between nodes
(S8, next section), the copies that make the cheap plug-ins lose today mostly
go away, and the point operations move from "not worth it" to "cheap to
add".

.. list-table:: Estimated gain of a GPU path per plug-in on a discrete GPU, with Natron's copies of today
   :header-rows: 1
   :widths: 30 25 45

   * - Plug-in
     - Estimated gain
     - Recommendation
   * - GodRays 2
     - 20–30×
     - port (S4)
   * - DirBlur, VectorBlur
     - 5–100×
     - port (S5)
   * - ZDefocus
     - 10–50×
     - port (S6)
   * - Transform, CornerPin, Reformat, Card3D with motion blur
     - 5–20×
     - port, motion blur first (S3)
   * - the same with a strong downscale or a wide filter
     - 1–5×
     - port with S3
   * - the same, plain Cubic, no downscale
     - none (≤ 1×)
     - comes with S3; gains only when images stay on the GPU
   * - Blur 5 family, size 4 and more
     - 2–5×
     - port first (S2)
   * - Blur 5 family, below size 4
     - none
     - comes with S2; gains only when images stay on the GPU
   * - STMap, IDistort, LensDistortion
     - 1–10×
     - port (S5)
   * - Blur 3 and 4, ChromaBlur, Bloom, EdgeExtend, EdgeDetect (recursive and
       iterated-box filters)
     - poor fit for a GPU
     - stay on the CPU
   * - Merge, Grade, ColorCorrect and the other point operations; Crop,
       Shuffle
     - none
     - last (S11), once images stay on the GPU (S8)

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
render window back into the host's output image. Images between nodes, and
between APIs, are therefore always in RAM: two consecutive GPU nodes each pay
an upload and a read-back. On Metal, HostSupport's buffers are in shared
storage, so on Apple Silicon the copies stay in the one memory that the CPU
and the GPU share, but they are copies all the same.

A GPU render is never cached. ``EffectInstance::renderRoI()``
(``Engine/EffectInstanceRenderRoI.cpp``) creates no cache entry when it
renders with a GPU API, and for a plug-in that can also render on the CPU, it
doesn't choose a buffer API for a render that must be cached: a node whose
caching is forced, one that the frame visits more than once (several
consumers), or one fetched at another time than its caller's. Such a node
renders on the CPU. A buffer API also requires a single output plane. Only
the frame's thread renders on a GPU, with the whole render window in one
action, so a GPU render replaces a multithreaded CPU render of the same
window. Natron provides the OpenCL program suite, and keeps the program
binaries in a per-user cache.

Decided: images stay on the GPU between GPU nodes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

The copies are what makes the point operations, the small blurs and the
plain transforms worthless on a discrete GPU, and they cap the gains of every
other port. Natron is therefore to keep images on the GPU between
consecutive GPU nodes, for every GPU API, OpenGL included: when the consumer
of a GPU node renders with the same API on the same device, it gets the
producer's device image instead of a copy from RAM, and the image is read
back only when a CPU node, the cache or the Viewer needs it. A plug-in
receives device memory in ``kOfxImagePropData`` whatever its origin, so
neither OFX nor the plug-ins change.

In Natron, this needs a render session that accepts device images as inputs,
a lifetime for those images tied to the frame's render request, ordering
between the queues of the producer and the consumer (a nested action gets
another queue of the same device), a budget of device memory with a
fall-back to RAM, and a rule for a node with several consumers, which today
renders on the CPU because a GPU render isn't cached. The open design points
are:

a. **Within a frame only, or also across frames.** Handing images from node
   to node within a frame is the smaller change. Keeping device images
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

Open questions for the plug-ins
-------------------------------

One plug-in question remains open: **the licence of shipping CUDA
kernels.** The rest of the CUDA toolchain has proposed defaults. The `VFX
Reference Platform <https://vfxplatform.com/>`_ lists no CUDA toolkit, GPU
driver or compute capability in any year from CY2016 to CY2027, so the
guide's rule that shipped libraries are no newer than the platform's (in
:ref:`maint-guidelines-ci-and-packages`) doesn't constrain CUDA. The
proposed defaults are:

- the CUDA driver API, loaded at run time, so that the bundles link neither
  the CUDA runtime nor the driver. The proprietary driver is then a system
  library that the bundles load, which the GPL's system-library exception
  covers; Natron 2.6 already loads it that way for its own CUDA renders;
- nvcc from the oldest CUDA toolkit that supports the targeted GPUs, on the
  Linux builder only: SASS (the compiled machine code of one GPU
  architecture) and PTX don't depend on the operating system, so the kernels
  are built once and embedded in the bundles of every OS, and no Windows
  builder needs nvcc, which there needs MSVC as its host compiler;
- SASS for compute capability 7.5 (``sm_75``, Turing) and later, and PTX for
  the newest of them, which the driver compiles at run time for GPUs newer
  than the build;
- the minimum driver version is an outcome of that choice: kernels built
  with a toolkit need a driver at least as new as that toolkit requires,
  which is why the oldest suitable toolkit is chosen.

What is still open is whether the CUDA EULA allows the GPL bundles to
redistribute what NVIDIA's tools produce: the PTX that nvcc emits, which can
include code from the toolkit's headers and its ``libdevice`` math library,
and the SASS that the toolkit's ``ptxas`` assembles from it. If it doesn't,
the alternatives are:

- clang, which compiles CUDA kernels to PTX itself, with ``-nocudainc
  -nocudalib`` and the layer's own declarations, so that no CUDA header or
  library goes into the PTX. SASS would still need the toolkit's ``ptxas``,
  so a build that ships nothing made by NVIDIA's tools is PTX only, which
  the driver compiles at first load and caches;
- NVRTC, loaded at run time from the user's CUDA installation, so that
  nothing compiled by NVIDIA's tools is shipped;
- no CUDA, so that NVIDIA users get OpenCL in Natron and the CPU in
  Resolve's CUDA mode.

The FFT library of ZDefocus is decided at its own step (S6), between VkFFT
and a GPU port of pocketfft's algorithm.
