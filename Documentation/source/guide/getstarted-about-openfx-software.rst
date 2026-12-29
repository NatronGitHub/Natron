.. _openfx-software:

Other OpenFX software
=====================

`OpenFX <https://openeffects.org/>`_ plug-ins are not tied to one application:
a plug-in written for OpenFX can be loaded by Natron and by the other OpenFX
hosts. This page lists OpenFX plug-ins and hosts made by other vendors and
projects, and third-party projects that write or host OpenFX plug-ins in
languages other than C and C++. Each entry was checked on the vendor's or the
project's own page, which states that the product is an OpenFX plug-in or
host.

These products are not part of Natron and are maintained separately. Check
each one for its current version, the hosts it supports, its system
requirements and its license. Commercial plug-ins are mostly tested by their
vendors in other hosts, so some of them may not work fully in Natron: try the
demo version first (see the :doc:`FAQ <getstarted-about-faq>`). To install a
plug-in, see :ref:`devel-openfx` for the folders where Natron looks for
plug-ins.

A demo or unlicensed commercial plug-in usually still renders, but its images
may be degraded or watermarked. Natron shows those images, and when a render to
disk (a Write node, from the GUI or NatronRenderer) used such a plug-in, it
warns at the end of the render, naming the nodes. In the GUI, the warning is
written to the error log and shown on the Write node until the next render of
that node starts (a render that failed shows its error there instead).
NatronRenderer prints it on its standard error output. With "Render in a
separate process" (Preferences > Threading), the render's process prints it:
right-click the render in the Progress panel and choose "Show Process Log".

To make such renders fail instead, set Preferences > Rendering > "Unlicensed
plug-ins" to "Fail the render": the plug-ins are told that the render will
fail, so they may render nothing, and the render fails, saying that the plug-in
is not licensed. Frames that were rendered before the change stay in the
caches, and a render may use them: choose Cache > Clear All Caches after
changing this preference.

The preference only matters to the plug-ins that read it: OpenFX 1.4 and 1.5.1
plug-ins don't. Those plug-ins render as before, a watermark included, and
Natron neither warns nor fails the render, whatever the preference. When a
plug-in refuses to create its node without a licence, the node is not created,
and Natron says that the plug-in is not licensed.

Plug-ins
--------

`RE:Vision Effects <https://revisionfx.com/products/twixtor/natron/>`__
    Twixtor (retiming), ReelSmart Motion Blur, DE:Noise, DEFlicker,
    RE:Match, RE:Lens and other image processing plug-ins, with installers
    for OpenFX hosts, Natron included.

`Boris FX <https://borisfx.com/>`__
    `Sapphire <https://borisfx.com/products/sapphire/>`__ (effects and
    transitions), `Continuum <https://borisfx.com/products/continuum/>`__
    (effects and transitions, including Primatte keying) and
    `Mocha Pro <https://borisfx.com/products/mocha-pro/>`__ (planar
    tracking, rotoscoping and object removal), each available as OpenFX
    plug-ins.

`Digital Anarchy <https://digitalanarchy.com/beauty-box-video/>`__
    Beauty Box Video (skin retouching), Flicker Free (deflickering),
    Samurai Sharpen and Data Storyteller (animated charts and maps),
    available as OpenFX plug-ins for DaVinci Resolve.

`Frischluft <https://www.frischluft.com/download/>`__
    Lenscare (depth of field and out-of-focus blur) and Flair (eight effects,
    including shine, glow and sparkle), available for OpenFX hosts.

`Neat Video <https://www.neatvideo.com/features/compatibility>`__
    Video noise reduction, available as a plug-in for OpenFX hosts,
    Natron included.

`proDAD <https://www.prodad.com/>`__
    Mercalli OFX (stabilization and CMOS correction) and
    Vitascene OFX (effects and transitions), for DaVinci Resolve and
    VEGAS Pro.

`Dehancer Pro <https://www.dehancer.com/shop/davinci-resolve>`__
    Film emulation, available as an OpenFX plug-in for DaVinci Resolve.

`OpenDefocus <https://opendefocus.github.io/opendefocus/>`__
    A Rust library that simulates lens defocus and bokeh by convolution,
    on the GPU through wgpu (Vulkan or Metal). Its OpenFX plug-in,
    `opendefocus-ofx <https://github.com/opendefocus/opendefocus/tree/main/crates/opendefocus-ofx>`__,
    is written in Rust on its own declarations of the OpenFX C API.
    EUPL-1.2.

Hosts
-----

Besides Natron, these applications load OpenFX plug-ins:

- `DaVinci Resolve <https://www.blackmagicdesign.com/products/davinciresolve>`__
  (Blackmagic Design), including its Fusion page;
- `Fusion Studio <https://www.blackmagicdesign.com/products/fusion>`__
  (Blackmagic Design; OpenFX support is described in the
  `Fusion manual <https://documents.blackmagicdesign.com/UserManuals/Fusion20_Manual.pdf>`__
  (PDF, 76 MB), chapter 24, "Using Open FX, Resolve FX, and Fuse Plugins");
- `Flame <https://help.autodesk.com/view/FLAME/2027/ENU/?guid=GUID-BA7353D9-9C4C-4F22-9F3B-E3F7D08A8E01>`__
  (Autodesk);
- `Nuke <https://learn.foundry.com/nuke/content/comp_environment/configuring_nuke/loading_ofx_plugins.html>`__
  (Foundry);
- `VEGAS Pro <https://www.vegascreativesoftware.com/vegas-pro/whats-new/>`__
  (VEGAS Creative Software);
- `Baselight <https://www.filmlight.ltd.uk/products/baselight/ofx/ofx.php>`__
  (FilmLight);
- `SCRATCH <https://www.assimilateinc.com/products/>`__ (Assimilate);
- `Mistika Boutique <https://www.sgo.es/products/mistika-boutique/>`__ (SGO);
- `Silhouette <https://borisfx.com/products/silhouette/>`__ (Boris FX).

Other languages
---------------

The OpenFX C API can be used from languages other than C and C++. These
projects write or host OpenFX plug-ins in other languages.

Python
~~~~~~

`pyOFX <https://www.nukepedia.com/tools/plugins/other/pyofx/>`__ (source: `ofxpp <https://github.com/gatgui/ofxpp>`__)
    A C++ wrapper for the OpenFX API, Python bindings for it, and an
    OpenFX plug-in that loads image effect plug-ins written in Python,
    with the OpenFX 1.1 to 1.3 headers. LGPL-3.0. The Nukepedia package
    (for Nuke 6.0 and later) was last updated in 2011, and the source in
    2013.

`OfxPyIOPlugin <https://github.com/snowzhangy/OfxPyIOPlugin>`__
    A C++ OpenFX plug-in that embeds Python (through pybind11) to
    process images with a Python script. Described by its author as test
    code, tested in DaVinci Resolve 16, and built with Visual Studio
    against the OpenFX 1.4 headers and Support library. No license is
    stated. Last updated in 2020.

`pyofx <https://github.com/davebarkeruk/pyofx>`__
    A command-line OpenFX host written in Python 3, which loads plug-in
    bundles through ``ctypes``. It lists the plug-ins in a bundle and
    their parameters, and renders a single frame in the filter context
    with default parameter values, or in the filter or general context
    from a JSON file of parameter values, image paths and frame size.
    MIT license. Last updated in 2020.

Rust
~~~~

`openfx-rs <https://github.com/kreantio/openfx-rs>`__
    Rust crates for OpenFX: ``openfx`` (low-level bindings to the C API
    and a thin wrapper over them), ``opk`` (a framework for writing
    plug-ins) and ``ohk`` (a framework for writing hosts), published on
    crates.io. BSD-3-Clause.

The OpenDefocus plug-in, listed above, is also written in Rust.
