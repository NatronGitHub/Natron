.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf
   
Troubleshooting
===============

Natron has bugs, as any software does. Before reporting one, check the
:doc:`common questions <getstarted-faq-common>`: many surprises (the size of
the Viewer, a Roto node that does not mask, a black render, a video that does
not play) have a simple explanation.

Natron is also a free and open-source software, and bugs are fixed by volunteers when they have some spare time, so please be tolerant and do not expect your bug to be fixed within the hour. It may take days, weeks, or it may even never be fixed.

Properly reporting a bug takes time, but the time spent reporting a bug will certainly help you and the community a lot. It is also the best way to find a temporary solution or a workaround.


Identifying the Kind of Bug
---------------------------

Natron may fail in several ways:

#. It crashes while doing some specific user interaction with the GUI.
#. It crashes while rendering the project.
#. Rendered images are wrong, or contain black areas.
#. Natron hangs and the GUI is not responsive (i.e. menus and buttons do not respond). This is probably a *deadlock* in the GUI code of Natron.
#. Rendering stops before the end of the sequence. This is probably caused by an OpenFX error: check the log in Display → Show Project Errors Log...: there may be an indication of the problem (but it can still be a Natron bug).
#. Rendering hangs or Natron hangs, but the GUI is responsive. This is probably a *deadlock* in the rendering code, and this is the hardest kind of bug to reproduce or fix. If it cannot be reproduced easily, then your best bet is to use one of the workarounds below.


Searching and Reporting Bugs
----------------------------

Bugs may come from OpenFX plugins that were not bundled with Natron, so before reporting anything, if you have any extra OpenFX plugins installed, uncheck "Enable default OpenFX plugins location" in Edit → Preferences → Plug-ins, click "Save", restart Natron, and check that the bug is still there.

The best way to have your bug considered for fixing is to first search on the `Natron forum <https://discuss.pixls.us/c/software/natron>`_ and in the `Natron issues <https://github.com/NatronGitHub/Natron/issues>`_ if this is a known bug. If yes, then read about it, and try some workarounds given in these bug reports (see below for more workarounds).

If this bug does not seem to be a known issue, click "Report a bug..." in Help → About Natron (Natron → About Natron on macOS): it opens a new bug report on GitHub in your web browser, with the versions of Natron, of its libraries and of your system filled in. You can also open a `new issue <https://github.com/NatronGitHub/Natron/issues/new>`_ yourself. Follow the guidelines of the form to report the bug. The issue title should be as precise as possible ("Natron crash" is *not* a correct title, see existing issues for title examples). If possible, also post a project that exhibits the issue. Make the project as small as possible: remove extra assets or replace them by small JPEG sequences, checkerboards or colorwheels, etc. You can then either attach your project as a zip file to the github issue, or post a link to a file sharing service.

What to include in a bug report
...............................

Natron has no crash reporter: a crash is only known if you report it. Include:

- The versions of Natron, of its libraries and of your operating system: in Help → About Natron (Natron → About Natron on macOS), click "Copy version info" and paste the list it copies into the report. It names no file path and no user name.
- The console output. On Windows, use Display → Show/Hide Application Console. On Linux and macOS, start Natron from a terminal and copy what it prints.
- The messages in Display → Show Project Errors Log..., if any.
- Whether the bug also happens when Natron is started with default preferences, with ``Natron --no-settings`` (this does not change your saved preferences).
- For a crash, the crash report or backtrace if you have one (the macOS crash report, or a backtrace from ``gdb`` or ``lldb`` on Linux and macOS).

Third-party OpenFX plug-ins that fail to load
.............................................

A third-party plug-in that does not appear in the node menus usually fails to load because a library it needs is missing or has the wrong version. Use Cache → Clear Plug-ins Load Cache, or start Natron with ``--clear-openfx-cache``, then start Natron from a terminal (on Windows, open Display → Show/Hide Application Console): the error that prevents the plug-in from loading is printed there.


Known Bugs and Workarounds
--------------------------   

There are workarounds for most Natron crashes and hangs. Here are a few worth trying, but of course your mileage may vary or you may find another workaround (which you should describe in the proper `Natron issue <https://github.com/NatronGitHub/Natron/issues>`_).

- Avoid using videos with inter-frame compression as inputs and outputs. This includes H.264 (eg AVCHD) and H.265 (HEVC) video. ProRes is OK but slow, especially for writing. DNxHR is OK. Individual frames are *best* (DPX, EXR, TIFF, PNG, JPEG, whatever suits your input video quality and bit depth). The video reader is here for convenience, but it may have difficulties decoding some videos. The video writer may also be a source of bugs, and should be avoided for long sequences: if Natron crashes in the middle, then the whole sequence has to be rendered. Extract individual frames, do your compositing, then compress the frames (and optionally mux the audio) with an external tool. To extract frames, you may use a simple Natron project or any other tool (e.g. `FFmpeg <https://www.ffmpeg.org/ffmpeg.html>`_). To compress frames to a video, use FFmpeg or any other video encoder. This is the standard compositing workflow and the preferred method of running Natron. See the :doc:`tutorial on how to convert videos to image sequences <tutorials-imagesequence>`.
- If Natron hangs or crashes when rendering an image sequence (this does not work when rendering to a video), check that the rendered frames are OK, relaunch Natron and in the parameters of the Write node uncheck "Overwrite". That way, only the missing frames will be rendered.
- If you have a large project, or a project with heavy processing, use the :ref:`DiskCache Plugin <fr.inria.built-in.DiskCache>` at places that make sense: downstream heavy processing in the graph, or before you use the result of processing as inputs to :ref:`Roto <fr.inria.built-in.Roto>` or :ref:`RotoPaint <fr.inria.built-in.RotoPaint>`.
- On computers with many cores (e.g. AMD Threadripper), set "Number of parallel renders" to 8 in Edit → Preferences → Threading.

Using individual frames instead of videos for input and output gives a *big* performance boost and will most probably solve your issues, so once you've learned how to decompress/compress any video, this will become your standard workflow. It only needs more disk space.

For the bugs that are known and not fixed yet, see the `open bug reports <https://github.com/NatronGitHub/Natron/issues?q=is%3Aissue+is%3Aopen+label%3Atype%3Abug>`_.


OpenGL/GPU Rendering Issues
---------------------------

If the viewer displays an error message about OpenGL, GPU rendering probably fails. Most such reports come from Windows, often with outdated graphics drivers: first update the driver of your graphics card.

#. Create a :ref:`Shadertoy <net.sf.openfx.Shadertoy>`, click "Renderer Info..." and check that the OpenGL version is at least 2.1 and that the extension ``GL_ARB_texture_non_power_of_two`` is available. If the displayed info does not correspond to your graphics card, check that the OpenGL drivers for your card are installed. If not, install the software called "OpenGL Extension Viewer" and check that your card appears in the list of renderers. If not, then it is a drivers issue.
#. In Edit → Preferences → GPU Rendering, check that the vendor, the renderer and the version under "OpenGL Renderer Infos:" match what "Renderer Info..." showed. If this title isn't there, Natron found no OpenGL renderer that it can use for GPU rendering.
#. Now uncheck "Enable GPU Render" in the Shadertoy node and click the refresh/recycle button on the top of the viewer. Click again "Renderer Info..." and it should say it now uses Mesa in the ``GL_VERSION``. Does it fix the issue? If yes, you may try the next step to globally disable OpenGL rendering in Natron.
#. To work around the problem, move OpenGL below CPU in "GPU API Order", in Edit → Preferences → GPU Rendering (see :ref:`gpu-api-order`), click "Save", and test your project. A plug-in that can't render on the CPU may still use OpenGL.

On macOS, plug-ins that support Metal render with Metal first. If a node renders wrongly or fails only with Metal, move Metal below CPU in the **GPU API Order** of the node's **Node** tab: it then renders with the next GPU API it supports, or on the CPU. To turn Metal off for every node, or for every node of a plug-in, do the same in the Preferences (see :ref:`gpu-api-order`). A plug-in that can't render on the CPU may still use Metal. "Prefer Metal textures", in Edit → Preferences → GPU Rendering, gives Metal textures instead of Metal buffers to the plug-ins that support both: try it, or turn it off again, if such a plug-in renders wrongly.


If there is an error similar to ``Shadertoy3: Can not render: glGetString(GL_VERSION) failed.``, set "No. of OpenGL Contexts" to 5 in Edit → Preferences → GPU Rendering, click "Save" and restart Natron.

OpenCL Rendering Issues
-----------------------

If a plug-in's OpenCL render fails, the frame is rendered again with the next GPU API the node can use, or on the CPU. With some drivers, such an error breaks OpenCL for the whole program. Natron then stops using the device until it restarts, and the error log says that it is "disabled for this session": restart Natron to use it again. If this happens again with the same plug-in, move OpenCL below CPU in the GPU API order of its nodes: see :ref:`gpu-api-order`.

CUDA Rendering Issues
---------------------

CUDA rendering is only available on Linux and Windows, with an NVIDIA graphics card and its driver (see :ref:`system-requirements`).

- If Edit → Preferences → GPU Rendering shows neither a graphics card with a "CUDA driver" line nor checkboxes for several ones, Natron found no CUDA device: check that the NVIDIA driver is installed (``nvidia-smi`` lists the cards), and that the ``CUDA_VISIBLE_DEVICES`` environment variable, if it is set, does not hide them. Natron only sees the devices that ``CUDA_VISIBLE_DEVICES`` lets through. Started from a terminal, Natron says there which CUDA devices it found (``CUDA: <card>: found``), or why it found none (``CUDA: not available: <reason>``).
- With one CUDA device, Natron uses it, and the page has no checkbox for it. With several, the page has one checkbox per device, and each frame renders on one of the checked devices. Natron remembers the checked devices by their UUID, the one ``nvidia-smi -L`` prints: if a device is gone (another card, another ``CUDA_VISIBLE_DEVICES``), Natron writes a warning in the error log and renders on the first device instead.
- On a GPU split into MIG instances, a program can only use one MIG instance: set ``CUDA_VISIBLE_DEVICES`` to the UUID of the one Natron should use (``MIG-...``, from ``nvidia-smi -L``).
- If a plug-in's CUDA render fails, the frame is rendered again on the CPU, or with the next GPU API the node can use. If the error broke the device (an error such as "an illegal memory access was encountered" in the error log), Natron stops using that device until it restarts: restart Natron to use it again.
- To keep a node, a plug-in or all the nodes off CUDA, move CUDA below CPU in the GPU API order of the node or of the Preferences: see :ref:`gpu-api-order`. A plug-in that can't render on the CPU may still use CUDA.
