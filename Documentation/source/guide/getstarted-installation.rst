.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Installation
============

This chapter explains how to install Natron on Windows, macOS and Linux.

.. _system-requirements:

System requirements
-------------------

Natron 2.6 binaries are 64-bit only. 32-bit systems are no longer supported.

Operating system and processor:

- **Windows:** Windows 10 or later, 64-bit, on an
  :ref:`x86-64 processor with SSE4.2 <check-processor>` (most processors since
  2009–2011). A preview build for Windows 11 on Arm (ARM64 processors, e.g.
  Snapdragon) is also available (Windows 10 on Arm is untested).
- **macOS:** macOS 14 (Sonoma) or later, on a Mac with Apple Silicon (arm64)
  or an Intel processor (x86-64).
- **Linux:** a 64-bit distribution at least as recent as RHEL, Rocky Linux or
  AlmaLinux 9, on an :ref:`x86-64 processor with SSE4.2 <check-processor>`
  (most processors since 2009–2011) or an aarch64 processor: glibc 2.34 or
  later, and the C++ runtime, X11 and OpenGL libraries of the system. See
  :doc:`getstarted-installation-linux` for details.

Graphics card:

- The viewer needs OpenGL 2.0 with the ``GL_ARB_vertex_buffer_object`` and
  ``GL_ARB_pixel_buffer_object`` extensions. Almost every graphics card and
  integrated GPU made in the last fifteen years has them, if its driver is
  installed.
- Rendering with OpenGL, which a few plug-ins such as
  :ref:`Shadertoy <net.sf.openfx.Shadertoy>` can do, also needs
  ``GL_ARB_texture_float``, ``GL_ARB_framebuffer_object`` (or
  ``GL_EXT_framebuffer_object``) and ``GL_ARB_vertex_array_object`` (or
  ``GL_APPLE_vertex_array_object``). Without them, these plug-ins render on
  the CPU.
- CUDA rendering, which some OpenFX plug-ins can use on Linux and Windows,
  needs an NVIDIA graphics card and an NVIDIA driver for CUDA 11.0 or later. A
  plug-in may need a newer one: we recommend a driver for CUDA 12.0 or later,
  which is 525.60.13 or later on Linux, 527.41 or later on Windows (see the
  `driver versions in NVIDIA's CUDA release notes
  <https://docs.nvidia.com/cuda/archive/12.9.0/cuda-toolkit-release-notes/index.html>`_).
  The CUDA toolkit is not needed. Edit → Preferences → GPU Rendering shows the
  card that Natron uses, with the CUDA version of its driver. The plug-ins that
  come with Natron don't use CUDA: on an NVIDIA card, those that can render on
  the GPU use OpenCL or OpenGL, which the same driver provides. macOS has no
  CUDA.
- If the graphics driver does not meet these requirements, Natron can use a
  slower software OpenGL renderer: see :ref:`the FAQ <software-opengl>`.

Memory: Natron keeps rendered images in a RAM cache, which makes playback and
interaction fast. More RAM means a larger cache, and large images or long
sequences need several gigabytes. The cache size is set in Edit → Preferences →
Caching.

Color management: Natron installs two OpenColorIO configurations, *natron*
(the default) and *nuke-default*. The *blender* configuration, the default of
Natron 2.5 and earlier, is a separate download, which projects made with it
may need: see :ref:`ocio-blender-config`.

.. toctree::
   :maxdepth: 2

   getstarted-installation-windows
   getstarted-installation-mac
   getstarted-installation-linux

.. _check-processor:

Checking the processor
~~~~~~~~~~~~~~~~~~~~~~

On x86-64, Natron 2.6 and its plug-ins need a processor with SSE4.2, the
level that compilers call x86-64-v2 (it also includes SSSE3, SSE4.1 and
POPCNT). Natron does not run on an older processor. On Windows, it stops at
start-up with a message that says so (in a window for Natron, on the terminal
for NatronRenderer). On Linux, the system refuses to start it: started from a
terminal, it prints "CPU ISA level is lower than required"; started from the
desktop, nothing happens. In another OpenFX host, the plug-ins
crash when a node uses these instructions (Linux reports an "Illegal
instruction", Windows the exception code ``0xc000001d``). Almost every x86-64
processor made since 2009–2011 has it, from Intel's first Core i3, i5 and i7
and AMD's FX, Ryzen and later processors. The processors left out are:

- Intel Core 2, Pentium Dual-Core, the Celerons based on the Core 2, and older
  processors;
- AMD Phenom II, Athlon II, the first A-series processors (A4, A6 and
  A8-3000, 2011) and older processors, and AMD's first low-power E- and
  C-series processors (2011–2012);
- the first Intel Atom processors (before 2013).

In a virtual machine, the virtual processor must also have SSE4.2 and
POPCNT: some generic processor models of virtual machines don't.

To check a processor:

- **Windows:** install and run
  `CPU-Z <https://www.cpuid.com/softwares/cpu-z.html>`_: its *CPU* tab lists
  ``SSE4.2`` under *Instructions* when the processor has it. On Windows 11,
  `Coreinfo <https://learn.microsoft.com/sysinternals/downloads/coreinfo>`_
  from Microsoft Sysinternals also works: unzip it and run ``Coreinfo64 -f``
  in a command prompt in that folder; the line ``SSE4.2`` must have a ``*``
  (a ``-`` means that the processor does not have it).
- **Linux:** run ``grep -o -m1 sse4_2 /proc/cpuinfo`` in a terminal: it prints
  ``sse4_2`` if the processor has it, and nothing otherwise. The command
  ``/lib64/ld-linux-x86-64.so.2 --help | grep x86-64-v2`` checks the whole
  x86-64-v2 level: it prints ``x86-64-v2 (supported, searched)`` when the
  processor has it, and only ``x86-64-v2`` when it doesn't.
- **macOS:** no check is needed: every Intel Mac that runs macOS 14 has
  SSE4.2 (see Apple's `list of the Macs that macOS Sonoma supports
  <https://support.apple.com/en-us/105113>`_: the iMac Pro of 2017, and
  models from 2018 and later).
- **ARM64** (Apple Silicon, Windows on Arm, aarch64 Linux): no check is needed.

Additional elements
-------------------

Community scripts
~~~~~~~~~~~~~~~~~

The `natron-python-scripting <https://github.com/NatronGitHub/natron-python-scripting>`_
repository holds community Python scripts that add tools, mostly to the Tools
and Edit menus: predefined Roto shapes, multi-layer EXR extraction, node
connection tools, and more. Several of them make Natron behave more like Nuke.

To install them:

- Copy the contents of the repository into the ``.Natron`` folder in your home
  directory (see :ref:`natronPath`).
- Restart Natron.

These scripts are experimental.

Community plug-ins
~~~~~~~~~~~~~~~~~~

The `natron-plugins <https://github.com/NatronGitHub/natron-plugins>`_
repository holds community Python plug-ins (PyPlugs): animated textures for
motion design, and equivalents of common Nuke gizmos (DespillMadness,
PushPixel, …).

To install them:

- Copy the contents of the repository into a folder of your choice.
- In Edit → Preferences → Plug-ins, add that folder to "PyPlugs search path".
- Click "Save" and restart Natron.

The new tools appear in the toolbar on the left. These plug-ins are experimental.
