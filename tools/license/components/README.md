Natron binaries include components from the following libraries:

# Main components

* Python (PSF License) https://docs.python.org/3/license.html
* PySide (LGPL 3.0, or GPL 2.0 or 3.0) https://wiki.qt.io/Qt_for_Python
* libshiboken (LGPL 3.0, or GPL 2.0 or 3.0) https://wiki.qt.io/Qt_for_Python
* Qt (LGPL 3.0, or GPL 2.0 or 3.0) https://doc.qt.io/qt-5/licensing.html
* Boost (Boost Software License) http://www.boost.org/users/license.html
* Cairo (LGPL 2.1 or MPL 1.1; these binaries convey it under the GPL 3.0, as LGPL 2.1 section 3 allows) http://cairographics.org/
* GLAD (MIT) http://glad.dav1d.de/
* GLFW (libpng/zlib license) http://www.glfw.org/
* OpenColorIO-Configs (BSD 3-Clause) https://github.com/NatronGitHub/OpenColorIO-Configs (the natron and nuke-default OpenColorIO configurations; natron was donated to Natron by Troy Sobotka, nuke-default comes from the Sony Pictures Imageworks OpenColorIO configurations)
* openfx (Modified BSD) https://github.com/ofxa/openfx
* openfx-io (GPL 2.0 or later) https://github.com/NatronGitHub/openfx-io
* openfx-misc (GPL 2.0 or later) https://github.com/NatronGitHub/openfx-misc
* openfx-arena (GPL 2.0 or later) https://github.com/NatronGitHub/openfx-arena
* openfx-gmic (CeCILL-C or CeCILL 2.0; these binaries convey it under the GPL 3.0, as article 5.3.4 of CeCILL 2.0 and 2.1 allows, because it includes G'MIC community filters under the GPL 3.0; its GPL build leaves out the filters whose licences add further restrictions to the GPL 3.0 (CC BY-NC-SA, CC BY-SA 3.0), and keeps seven community files under CeCILL-B, whose credit requirement it takes as author-attribution terms that GPL 3.0 section 7(b) allows; CeCILL-C in COMMERCIAL builds) https://github.com/NatronGitHub/openfx-gmic
* Eigen (MPL 2.0; the bfloat16 code under the Apache License 2.0, the Intel MKL/BLAS/LAPACKE/PARDISO bindings and AlignedBox::transform under the BSD 3-Clause License, the half-float conversions under a BSD-style notice, and the COLAMD ordering and SparseLU code under the permissive COLAMD and SuperLU notices) https://libeigen.gitlab.io/
* Ceres Solver (New BSD; two headers from Abseil under the Apache License 2.0) http://ceres-solver.org/
* libmv (MIT) https://projects.blender.org/blender/blender/src/branch/main/intern/libmv
* openMVG (MPL 2.0) https://github.com/openMVG/openMVG (the tracker's PROSAC robust estimator in Engine/, written for Natron on the model of openMVG's code; it keeps openMVG's MPL 2.0 notice)
* qhttpserver (BSD) https://github.com/nikhilm/qhttpserver
* md4c (MIT) https://github.com/mity/md4c
* libtess (SGI Free Software License B, X11-like) ftp://ftp.freedesktop.org/pub/mesa/glu/
* LLVM runtimes (Apache 2.0 with LLVM Exceptions) https://llvm.org (the OpenMP runtime libomp, used by the plug-ins on macOS and Windows arm64; libc++ and libunwind, Windows arm64 binaries)

# Additional dependencies

## openfx-misc

* Mesa (MIT; a few files under the BSD 2-Clause and 3-Clause licenses, the Boost Software License 1.0 and the Apache License 2.0) https://www.mesa3d.org (OSMesa and its GLU, linked statically into Shadertoy; GLU is under the SGI Free Software License B, see libtess)
* LLVM (Apache 2.0 with LLVM Exceptions) https://llvm.org (linked statically into Shadertoy, used by Mesa's llvmpipe driver)
* TinyThread++ (libpng/zlib License) http://tinythreadpp.bitsnbites.eu/
* CImg (CeCILL-C, LGPL-like) http://cimg.eu/

## openfx-io

* OpenImageIO (Modified BSD) https://openimageio.org
* OpenColorIO (Modified BSD) http://opencolorio.org/License.html (uses yaml-cpp, pystring, minizip-ng, Expat and Imath, and sse2neon on arm64)
* FFmpeg (GPL 2.0 or later in GPL builds, LGPL 2.1 or later in COMMERCIAL builds) https://www.ffmpeg.org/legal.html
* SeExpr (modified Apache 2.0) http://www.disneyanimation.com/technology/seexpr.html
* pstream (Boost Software License) http://pstreams.sourceforge.net

### Video codecs and formats

* x264 (GPL 2.0 or later) http://www.videolan.org/developers/x264.html (used by openfx-io via FFmpeg) 
* x265 (GPL 2.0 or later) http://x265.org/ (used by openfx-io via FFmpeg) 
* libogg (3-clause BSD) https://xiph.org/ogg/ (used by openfx-io via FFmpeg)
* libvorbis (3-clause BSD) https://xiph.org/vorbis/ (used by openfx-io via FFmpeg)
* libtheora (3-clause BSD) http://www.theora.org/ (used by openfx-io via FFmpeg)
* libspeex (3-clause BSD) http://www.speex.org/ (used by openfx-io via FFmpeg)
* libopus (3-clause BSD) http://opus-codec.org/ (used by openfx-io via FFmpeg)
* libmodplug (Public Domain) http://modplug-xmms.sourceforge.net/ (used by openfx-io via FFmpeg) 
* libmp3lame (LGPL 2.0 or later) http://lame.sourceforge.net/ (used by openfx-io via FFmpeg) 
* openh264 (BSD) http://www.openh264.org/ (used by openfx-io via FFmpeg)
* Snappy (3-clause BSD) https://github.com/google/snappy (used by openfx-io via FFmpeg)
* libaom (2-clause BSD, with the Alliance for Open Media Patent License 1.0) https://aomedia.googlesource.com/aom/ (used by openfx-io via FFmpeg and libheif)
* dav1d (2-clause BSD) https://code.videolan.org/videolan/dav1d (used by openfx-io via FFmpeg and libheif)
* SVT-AV1 (3-clause Clear BSD, with the Alliance for Open Media Patent License 1.0) https://gitlab.com/AOMediaCodec/SVT-AV1 (used by openfx-io via libheif, macOS and Windows binaries)
* rav1e (2-clause BSD, with the Alliance for Open Media Patent License 1.0) https://github.com/xiph/rav1e (used by openfx-io via libheif, Windows binaries)
* libvpx (3-clause BSD, with a patent grant) https://chromium.googlesource.com/webm/libvpx (used by openfx-io via FFmpeg)
* Xvid (GPL 2.0 or later) https://www.xvid.com (used by openfx-io via FFmpeg)
* libsoxr (LGPL 2.1 or later) https://sourceforge.net/projects/soxr/ (used by openfx-io via FFmpeg)
* libvpl (MIT) https://github.com/intel/libvpl (used by openfx-io via FFmpeg, for the Intel Quick Sync Video encoders; Linux and Windows binaries)
* nv-codec-headers (MIT) https://github.com/FFmpeg/nv-codec-headers (compiled into FFmpeg, for the NVIDIA NVENC encoders; Linux and Windows binaries)
* AMF (MIT) https://github.com/GPUOpen-LibrariesAndSDKs/AMF (its headers, compiled into FFmpeg, for the AMD AMF encoders; Linux and Windows binaries)

### Image formats

* OpenEXR (Modified BSD) https://openexr.com/en/latest/license.html (used by openfx-io directly and via OpenImageIO)
* Imath (Modified BSD) https://github.com/AcademySoftwareFoundation/Imath (used by openfx-io via OpenEXR, OpenImageIO and OpenColorIO)
* libdeflate (MIT) https://github.com/ebiggers/libdeflate (used by openfx-io via OpenEXR)
* OpenJPH (2-clause BSD) https://github.com/aous72/OpenJPH (used by openfx-io via OpenEXR and OpenImageIO)
* libtiff (Modified BSD) http://www.remotesensing.org/libtiff (used by openfx-io via OpenImageIO) 
* LERC (Apache 2.0) https://github.com/Esri/lerc (used by openfx-io via libtiff)
* JBIG-KIT (GPL 2.0 or later) https://www.cl.cam.ac.uk/~mgk25/jbigkit/ (Windows GPL builds only, used by libtiff; COMMERCIAL builds use a libtiff without it)
* libpng (libpng/zlib License) http://www.libpng.org (used by openfx-io via OpenImageIO and openfx-arena via ImageMagick)
* libjpeg (Modified BSD) http://ijg.org (used by openfx-io via OpenImageIO) 
* openjpeg (2-clauses BSD) http://www.openjpeg.org (used by openfx-io via OpenImageIO) 
* webp (Modified BSD) https://developers.google.com/speed/webp (used by openfx-io via OpenImageIO) 
* libjxl (Modified BSD, with a patent grant) https://github.com/libjxl/libjxl (used by openfx-io via OpenImageIO)
* Highway (Apache 2.0 or Modified BSD) https://github.com/google/highway (used by openfx-io via libjxl)
* Brotli (MIT) https://github.com/google/brotli (used by openfx-io via libjxl)
* libultrahdr (MIT and Apache 2.0, with Adobe's gain map licence notice and the BSD-3-Clause modp_b64) https://github.com/google/libultrahdr (used by openfx-io via OpenImageIO)
* HDF5 (Modified BSD) https://www.hdfgroup.org/HDF5 (used by openfx-io via OpenImageIO) 
* Field3D (Modified BSD) https://github.com/imageworks/Field3D (used by openfx-io via OpenImageIO) 
* GIFLIB (X Consortium-like licence) http://giflib.sourceforge.net (used by openfx-io via OpenImageIO) 
* LibRaw (LGPL 2.1 or CDDL 1.0 license; GPL builds also include LibRaw's GPL 2.0 demosaic pack, GPL 2.0 or later, with the AHD-Mod, AFD, VCD, Mixed and LMMSE methods, and its GPL 3.0 demosaic pack, GPL 3.0 or later, with the AMaZE method, which makes that LibRaw GPL 3.0 or later) https://www.libraw.org (used by openfx-io directly and via OpenImageIO) 
* JasPer (MIT) http://www.ece.uvic.ca/~frodo/jasper/ (used by openfx-io via LibRaw) 
* libheif (LGPL 3.0; GPL builds also include its x264 and x265 encoders, which are GPL 2.0 or later, COMMERCIAL builds a libheif without them) https://github.com/strukturag/libheif (used by openfx-io via OpenImageIO)
* libde265 (LGPL 3.0) https://github.com/strukturag/libde265 (used by openfx-io via libheif)
* kvazaar (3-clause BSD) https://github.com/ultravideo/kvazaar (used by openfx-io via libheif)
* Crypto++ (Boost Software License) https://cryptopp.com (used by openfx-io via kvazaar, Windows binaries)

## openfx-arena

* ImageMagick (Apache 2.0 with attribution clause) http://www.imagemagick.org/script/license.php
* fontconfig (Modified BSD) http://www.freedesktop.org/wiki/Software/fontconfig/
* Pango (LGPL 2.0 or later) http://www.pango.org/
* Little CMS (MIT) http://www.littlecms.com/
* librsvg (LGPL 2.1 or later) http://live.gnome.org/LibRsvg
* libzip (BSD) http://www.nih.at/libzip/
* lodepng (zlib) http://lodev.org/lodepng/
* Cairo (LGPL 2.1 or MPL 1.1; these binaries convey it under the GPL 3.0, as LGPL 2.1 section 3 allows) http://cairographics.org/
* librevenge (MPL 2.0) https://sourceforge.net/p/libwpd/librevenge/
* libcdr (MPL 2.0) https://github.com/LibreOffice/libcdr
* libxml (MIT) http://www.xmlsoft.org/
* poppler (GPL 2.0 or 3.0 for the code from Xpdf, GPL 2.0 or later for the Poppler changes) https://poppler.freedesktop.org/ (used by openfx-arena via ReadPDF) 
* FriBidi (LGPL 2.1 or later) https://github.com/fribidi/fribidi (used by openfx-arena via Pango)
* libthai (LGPL 2.1 or later) https://github.com/tlwg/libthai (with libdatrie, used by openfx-arena via Pango, Windows binaries)
* curl (curl licence, MIT-like) https://curl.se/docs/copyright.html (used by openfx-arena via poppler)
* nghttp2 (MIT) https://nghttp2.org (used by openfx-arena via curl)
* nghttp3 (MIT) https://github.com/ngtcp2/nghttp3 (used by openfx-arena via curl, Windows binaries)
* ngtcp2 (MIT) https://github.com/ngtcp2/ngtcp2 (used by openfx-arena via curl, Windows binaries)
* libssh2 (3-clause BSD) https://libssh2.org (used by openfx-arena via curl, Windows binaries)
* libpsl (MIT) https://github.com/rockdaboot/libpsl (used by openfx-arena via curl)
* libidn2 (LGPL 3.0 or later, or GPL 2.0 or later) https://gitlab.com/libidn/libidn2 (used by openfx-arena via curl)
* libunistring (LGPL 3.0 or later, or GPL 2.0 or later) https://www.gnu.org/software/libunistring/ (used by openfx-arena via libidn2)
* NSS (MPL 2.0) https://firefox-source-docs.mozilla.org/security/nss/ (used by openfx-arena via poppler, for PDF signatures)
* NSPR (MPL 2.0) https://firefox-source-docs.mozilla.org/nspr/ (used by openfx-arena via NSS)
* GPGME (LGPL 2.1 or later) https://gnupg.org/software/gpgme/ (used by openfx-arena via poppler, for PDF signatures, macOS binaries)
* libassuan (LGPL 2.1 or later) https://gnupg.org/software/libassuan/ (used by openfx-arena via GPGME, macOS binaries)
* libgpg-error (LGPL 2.1 or later) https://gnupg.org/software/libgpg-error/ (used by openfx-arena via GPGME, macOS binaries)
* SoX (libsox: LGPL 2.1 or later, but GPL 2.0 or later when linked with GPL libraries such as libmad and libid3tag, as here) https://sourceforge.net/projects/sox/ (used by openfx-arena's AudioCurve plug-in)
* libsndfile (LGPL 2.1 or later) https://libsndfile.github.io/libsndfile/ (used by openfx-arena via SoX)
* FLAC (3-clause BSD) https://xiph.org/flac/ (used by openfx-arena via SoX and libsndfile)
* mpg123 (LGPL 2.1; these binaries convey it under the GPL 3.0, as LGPL 2.1 section 3 allows) https://www.mpg123.de (used by openfx-arena via SoX, libsndfile and libmp3lame)
* libmad (GPL 2.0 or later) https://www.underbit.com/products/mad/ (used by openfx-arena via SoX)
* libid3tag (GPL 2.0 or later) https://codeberg.org/tenacityteam/libid3tag (used by openfx-arena via SoX)
* TwoLAME (LGPL 2.1 or later) https://www.twolame.org (used by openfx-arena via SoX)
* WavPack (3-clause BSD) https://www.wavpack.com (used by openfx-arena via SoX)
* opusfile (3-clause BSD) https://opus-codec.org (used by openfx-arena via SoX)
* libgsm (permissive licence of the TU Berlin) https://www.quut.com/gsm/ (used by openfx-arena via SoX)
* file (2-clause BSD-like licence) https://www.darwinsys.com/file/ (libmagic, used by openfx-arena via SoX)
* libltdl (LGPL 2.1 or later) https://www.gnu.org/software/libtool/ (used by openfx-arena via SoX, Windows binaries)
* opencore-amr (Apache 2.0) https://sourceforge.net/projects/opencore-amr/ (used by openfx-arena via SoX, Windows binaries)
* vo-amrwbenc (Apache 2.0) https://sourceforge.net/projects/opencore-amr/ (used by openfx-arena via SoX, Windows binaries)
* libao (GPL 2.0 or later) https://xiph.org/ao/ (used by openfx-arena via SoX, Windows binaries)

## openfx-gmic

* G'MIC (CeCILL-C or CeCILL 2.1; its community filters each under their own licence, some under the GPL 3.0 and some under CeCILL-B; conveyed under the GPL 3.0 with openfx-gmic, whose GPL build leaves out the filters under CC BY-NC-SA and CC BY-SA 3.0; CeCILL-C in COMMERCIAL builds, which also leave out the GPL and CeCILL-only filters) http://gmic.eu/
* CImg (CeCILL-C or CeCILL 2.1; conveyed under the GPL 3.0 with openfx-gmic, CeCILL-C in COMMERCIAL builds) http://cimg.eu/
* pocketfft (3-clause BSD) https://github.com/mreineck/pocketfft

## Indirect dependencies

* FreeType (Modified BSD) http://git.savannah.gnu.org/cgit/freetype/freetype2.git/plain/docs/FTL.TXT (used by Natron, openfx-io and openfx-arena via Cairo, ImageMagick and OpenImageIO) 
* Expat (MITX) http://expat.sourceforge.net/ (used by openfx) 
* Pixman (MIT) http://www.pixman.org/ (used by Natron and openfx-arena via Cairo)
* OpenSSL 3 (Apache 2.0) https://www.openssl.org (used by Qt and Python). The Apache 2.0 license is compatible with the GPL 3.0 but not with the GPL 2.0 only: since Natron and the openfx-io, openfx-misc and openfx-arena plug-ins are GPL 2.0 or later, the binaries that include OpenSSL 3 are distributed under the GPL 3.0.
* gdk_pixbuf (LGPL 2.0 or later) https://developer.gnome.org/gdk-pixbuf/stable/ (used by openfx-arena via librsvg)
* Little CMS (MIT) http://www.littlecms.com/ (used by openfx-io via LibRaw, FFmpeg and OpenImageIO's libjxl, and by openfx-arena via ImageMagick)
* GLib (LGPL 2.1 or later) http://www.gtk.org (used by Qt and openfx-arena via harfbuzz, Pango, librsvg)
* HarfBuzz (MIT) http://www.freedesktop.org/wiki/Software/HarfBuzz/ (used by Qt and openfx-arena via Pango)
* libffi (MIT) https://sourceware.org/libffi/ (used Python and openfx-arena via GLib)
* ICU (MIT) http://www.icu-project.org/ (used by Boost and openfx-arena via libcdr)
* Graphite (MIT, MPL 2.0, LGPL 2.1 or later, or GPL 2.0 or later) http://graphite.sil.org (used by openfx-arena via HarfBuzz)
* libedit (BSD) http://thrysoee.dk/editline/ (used by Python) 
* SQLite (Public Domain) https://www.sqlite.org/ (used by Python)
* bzip2 (Modified BSD) http://www.bzip.org (used by Natron, openfx-io and openfx-arena via FreeType and FFmpeg) 
* liblzma (Public Domain) http://tukaani.org/xz/ (used by openfx-io and openfx-arena via FFmpeg and libxml) 
* zlib (libpng/zlib License) http://www.zlib.net/
* libiconv (LGPL 2.1 or later) https://www.gnu.org/software/libiconv/
* libintl (LGPL 2.1 or later) https://www.gnu.org/software/gettext/
* ncurses (MIT-style X11 license) https://invisible-island.net/ncurses/ (used by Python via the readline and curses modules)
* GNU Readline (GPL 3.0 or later) https://tiswww.case.edu/php/chet/readline/rltop.html (used by Python via the readline module, Linux binaries)
* double-conversion (3-clause BSD) https://github.com/google/double-conversion (used by Qt)
* JavaScriptCore Macro Assembler and YARR (2-clause BSD) https://trac.webkit.org/wiki/JavaScriptCore (compiled into Qt QML, macOS and Windows binaries)
* PCRE2 (3-clause BSD, with the PCRE2 exception) https://github.com/PCRE2Project/pcre2 (used by Qt and openfx-arena via GLib)
* D-Bus (Academic Free License 2.1, or GPL 2.0 or later) https://www.freedesktop.org/wiki/Software/dbus/ (used by Qt)
* Zstandard (3-clause BSD, or GPL 2.0) https://github.com/facebook/zstd (used by openfx-io and openfx-arena via OpenEXR, libtiff, minizip-ng, libzip and curl)
* mpdecimal (2-clause BSD) https://www.bytereef.org/mpdecimal/ (used by Python's decimal module, Windows binaries)
* util-linux (libblkid and libmount: LGPL 2.1 or later; libuuid: 3-clause BSD) https://github.com/util-linux/util-linux (used by openfx-arena via GLib, Linux binaries)
* libxcb, xcb-util and libxkbcommon (MIT/X11) https://xcb.freedesktop.org (used by Qt's xcb platform plug-in, Linux binaries; their notices are in docs/licenses)
* GCC runtime libraries (GPL 3.0 or later, with the GCC Runtime Library Exception 3.1) https://gcc.gnu.org/onlinedocs/libstdc++/manual/license.html (libgcc_s, libstdc++ and libgomp, Windows x86_64 binaries; the exception allows any licence for the programs that use them)
* winpthreads (MIT) https://www.mingw-w64.org (used by every program, Windows binaries)
* Mesa software OpenGL renderer (MIT; a few files under the BSD 2-Clause and 3-Clause licenses, the Boost Software License 1.0 and the Apache License 2.0; the LLVM that it uses under the Apache 2.0 with LLVM Exceptions) https://www.mesa3d.org (Windows binaries, in bin\mesa, used only once copied to bin: on x86_64, an opengl32.dll of Mesa 11.2.2 with llvmpipe and LLVM linked statically; on arm64, MSYS2's Mesa, opengl32.dll and libgallium_wgl.dll, with LLVM's libLLVM; the licence files of their MSYS2 packages are in docs\licenses)
* SPIRV-Tools (Apache 2.0) https://github.com/KhronosGroup/SPIRV-Tools (used by Mesa's software OpenGL renderer, in bin\mesa, Windows arm64 binaries)
* TRE (2-clause BSD) https://github.com/laurikari/tre (with libsystre, its POSIX regex interface, used by Mesa's software OpenGL renderer, in bin\mesa, Windows arm64 binaries)

