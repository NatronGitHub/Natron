#!/bin/bash

# Install yaml-cpp (used by OpenColorIO)
# see https://github.com/jbeder/yaml-cpp/releases
YAMLCPP_VERSION=0.8.0
YAMLCPP_SHA256=fbe74bbdcee21d656715688706da3c8becfd946d92cd44705cc6098bb23b3a16
YAMLCPP_VERSION_SHORT=${YAMLCPP_VERSION%.*}
YAMLCPP_TAR="yaml-cpp-${YAMLCPP_VERSION}.tar.gz"
if download_step; then
    download_github jbeder yaml-cpp "${YAMLCPP_VERSION}" "" "${YAMLCPP_TAR}" "$YAMLCPP_SHA256"
fi
if build_step && { force_build || { { [ ! -s "$SDK_HOME/lib/pkgconfig/yaml-cpp.pc" ] && [ ! -s "$SDK_HOME/share/pkgconfig/yaml-cpp.pc" ]; } || [ "$(pkg-config --modversion yaml-cpp)" != "$YAMLCPP_VERSION" ]; }; }; then
    start_build
    untar "$SRC_PATH/$YAMLCPP_TAR"
    pushd "yaml-cpp-${YAMLCPP_VERSION}"
    mkdir build
    pushd build
    cmake .. -DCMAKE_INSTALL_PREFIX="$SDK_HOME" -DCMAKE_C_FLAGS="$BF" -DCMAKE_CXX_FLAGS="$BF"  -DCMAKE_BUILD_TYPE="$CMAKE_BUILD_TYPE"
    cmake --build . -j"${MKJOBS}"
    cmake --install .
    #cp "$SDK_HOME/share/pkgconfig/yaml-cpp.pc" "$SDK_HOME/lib/pkgconfig/yaml-cpp.pc"
    popd
    popd
    rm -rf "yaml-cpp-${YAMLCPP_VERSION}"
    end_build
fi
