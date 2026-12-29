Instructions for installing Natron from sources on FreeBSD
==========================================================

This file is supposed to guide you step by step to have working (compiling) version of
Natron on FreeBSD. 

## Install libraries

In order to have Natron compiling, first you need to install the required libraries.

```
pkg install cmake ninja qt5 boost-all pyside2 expat cairo pkgconf googletest
```

(`googletest` is Google Test, required to build the unit tests; without it, configure CMake with `-DNATRON_BUILD_TESTS=OFF`.)

### Submodules

Go under Natron and type

```
git submodule update -i --recursive
```

###Download OpenColorIO-Configs

The OCIO configs are not in the Natron repository: they are the archive of a `Natron-v<version>` tag of [NatronGitHub/OpenColorIO-Configs](https://github.com/NatronGitHub/OpenColorIO-Configs/tags), the version that this source tree uses. In a git clone of Natron, from its root, this command downloads that archive and unpacks it into `OpenColorIO-Configs`, with bash and wget or curl (`pkg install bash curl`):

```
.github/workflows/download_test_data.sh ocio OpenColorIO-Configs
```

The script is only in a git clone (source archives leave out `.github`). From a source archive, download instead the `.tar.gz` archive of the latest `Natron-v<X.Y>` or `Natron-v<X.Y>_r<N>` tag of the [tags page](https://github.com/NatronGitHub/OpenColorIO-Configs/tags) for your Natron version X.Y, unpack it at the root of the source tree, and rename its folder `OpenColorIO-Configs`.

### Build

Natron is built with CMake and Ninja. From the Natron source directory:

```
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build -j$(sysctl -n hw.ncpu)
```

*These commands are the ones used on Linux, macOS and Windows; they haven't been tested on FreeBSD, where there is no CI. Please report problems (or fixes) on GitHub.*

Useful options (add them to the first `cmake` command): `-DCMAKE_BUILD_TYPE=Debug` or `Release`, `-DNATRON_QT6=ON` (Qt 6 and PySide6), `-DNATRON_BUILD_TESTS=OFF` (skip the unit tests), `-DNATRON_SYSTEM_LIBS=ON` (use system copies of the libraries in `libs/`). `cmake --install build --prefix /usr/local` installs Natron.

GPU rendering: OpenGL, and OpenCL with an OpenCL driver for the GPU. A CPU OpenCL driver such as PoCL (`pkg install pocl`) is not used for rendering, unless the environment variable `NATRON_OPENCL_ALLOW_CPU_DEVICE=1` is set (for tests). CUDA is built too, but it loads the NVIDIA driver's `libcuda.so.1` at run time, which NVIDIA does not ship for FreeBSD: Natron then finds no CUDA device and renders with the other APIs or on the CPU.

### Nodes

Natron's nodes are contained in separate repositories. To use the default nodes, you must also build the following repositories:

    https://github.com/NatronGitHub/openfx-misc
    https://github.com/NatronGitHub/openfx-io

You'll find installation instructions in the `README` of both these repositories. Both openfx-misc and openfx-io have submodules as well.

Plugins can be installed in `/usr/OFX/Plugins` on FreeBSD.
Or in a directory named "`Plugins`" located in the parent directory where the binary lies, e.g.:

```
bin/
    Natron
Plugins/
    IO.ofx.bundle
```
	
### OpenColorIO configs

Note that if you want Natron to find the OpenColorIO config files you will need to
place them in the appropriate location. In the repository they are located under
`Gui/Resources/OpenColorIO-Configs`.
You must copy them to a directory named `../share/OpenColorIO-Configs` relative to Natron's binary.
