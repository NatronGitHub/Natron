#!/bin/bash

# install bison (for SeExpr)
# see http://www.linuxfromscratch.org/lfs/view/development/chapter08/bison.html
BISON_VERSION=3.8.2
BISON_TAR="bison-${BISON_VERSION}.tar.gz"
BISON_SHA256=06c9e13bdf7eb24d4ceb6b59205a4f67c2c7e7213119644430fe82fbd14a0abb
BISON_SITE="https://ftp.gnu.org/gnu/bison"
if download_step; then
    download "$BISON_SITE" "$BISON_TAR" "$BISON_SHA256"
fi
if build_step && { force_build || { [ ! -s "$SDK_HOME/bin/bison" ]; }; }; then
    start_build
    untar "$SRC_PATH/$BISON_TAR"
    pushd "bison-${BISON_VERSION}"
    env CFLAGS="$BF" CXXFLAGS="$BF" ./configure --prefix="$SDK_HOME"
    # parallel build sometimes dies with:
    # make[1]: Entering directory `/tmp/bison-3.4.1'
    # make[1]: Entering directory `/tmp/bison-3.4.1'
    #   LEX      examples/c/reccalc/scan.stamp
    #   LEX      examples/c/reccalc/scan.stamp
    # make[1]: Leaving directory `/tmp/bison-3.4.1'
    # mv: cannot stat `examples/c/reccalc/scan.stamp.tmp': No such file or directory
    # make[1]: *** [examples/c/reccalc/scan.stamp] Error 1
    # make[1]: Leaving directory `/tmp/bison-3.4.1'
    # make: *** [examples/c/reccalc/scan.h] Error 2
    make # -j${MKJOBS}
    make install
    popd
    rm -rf "bison-${BISON_VERSION}"
    end_build
fi
