#!/bin/bash

# Install openexr
# see https://github.com/AcademySoftwareFoundation/openexr/releases
EXR_VERSION=3.5.5 # OpenEXR >= 3.3 requires C++17 (see -DCMAKE_CXX_STANDARD=17 below)

EXR_TAR="openexr-${EXR_VERSION}.tar.gz"
EXR_SHA256=c31d62f76cec06f738d4521f4062b51977e3cf6fb2644a1d505de3d291d78e2d

if download_step; then
    download_github AcademySoftwareFoundation openexr "${EXR_VERSION}" v "${EXR_TAR}" "$EXR_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/lib/pkgconfig/OpenEXR.pc" ] || [ "$(pkg-config --modversion OpenEXR)" != "$EXR_VERSION" ]; }; }; then    
    start_build
    untar "$SRC_PATH/$EXR_TAR"
    pushd "openexr-${EXR_VERSION}"
    mkdir build
    pushd build
    cmake .. -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF" -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE" -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_INSTALL_LIBDIR=lib -DCMAKE_CXX_STANDARD=17 -DBUILD_TESTING=OFF -DOPENEXR_BUILD_EXAMPLES=OFF -DOPENEXR_INSTALL_EXAMPLES=OFF -DOPENEXR_BUILD_DOCS=OFF \
          -DOPENEXR_FORCE_INTERNAL_DEFLATE=ON -DOPENEXR_FORCE_INTERNAL_OPENJPH=ON -DOPENEXR_FORCE_INTERNAL_IMATH=OFF -DFETCHCONTENT_FULLY_DISCONNECTED=ON
    # (libdeflate and OpenJPH: the copies vendored in the OpenEXR tarball, never a download or a
    # system library; Imath: the SDK's, see ilmbase.sh)
    # compiling OpenEXR requires lots of memory, let's limit to 2 jobs
    j=${MKJOBS}
    if [ $j -gt 2 ]; then
        j=2
    fi
    cmake --build . -j"${j}"
    cmake --install .
    popd
    popd
    rm -rf "openexr-${EXR_VERSION}"
    end_build
fi
