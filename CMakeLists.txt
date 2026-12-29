# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

# 3.21: libs/OpenFX (added below with add_subdirectory()) requires it (NatronGitHub/openfx#196). The
# policies are those of CMake 3.31, as in libs/OpenFX.
cmake_minimum_required(VERSION 3.21...3.31)

# The version is the one of Global/Macros.h (NATRON_VERSION_MAJOR/MINOR/REVISION), so that the
# macOS Info.plist (CFBundleShortVersionString, CFBundleVersion) can't disagree with the
# version Natron reports.
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/Global/Macros.h" _natron_macros_h)
foreach(_part MAJOR MINOR REVISION)
    # #define NATRON_VERSION_MAJOR NATRON_VERSION_MAJOR_26, then #define NATRON_VERSION_MAJOR_26 2
    if(NOT _natron_macros_h MATCHES "#define NATRON_VERSION_${_part} (NATRON_VERSION_${_part}_[0-9]+)")
        message(FATAL_ERROR "Global/Macros.h: no #define NATRON_VERSION_${_part} NATRON_VERSION_${_part}_<n>")
    endif()
    set(_natron_version_macro "${CMAKE_MATCH_1}")
    if(NOT _natron_macros_h MATCHES "#define ${_natron_version_macro} ([0-9]+)")
        message(FATAL_ERROR "Global/Macros.h: no #define ${_natron_version_macro} <number>")
    endif()
    set(_natron_version_${_part} "${CMAKE_MATCH_1}")
endforeach()
unset(_natron_macros_h)

project(Natron
    VERSION "${_natron_version_MAJOR}.${_natron_version_MINOR}.${_natron_version_REVISION}"
    DESCRIPTION "Open Source Compositing Software"
    HOMEPAGE_URL "https://natrongithub.github.io/"
    LANGUAGES CXX C
)

include(GNUInstallDirs)

option(NATRON_QT6 "use Qt6" OFF)

# C++ standard: C++17 with Qt5, C++20 with Qt6 (#1148, Documentation/source/maintainers/qt6-migration.rst).
# -DCMAKE_CXX_STANDARD=... overrides it (e.g. the C++23 builds).
# The shiboken parser gets the same standard (NATRON_SHIBOKEN_STD, Engine/ and Gui/CMakeLists.txt),
# at most C++20; Qt5's shiboken2 keeps C++17.
if(NOT DEFINED CMAKE_CXX_STANDARD)
    if(NATRON_QT6)
        set(CMAKE_CXX_STANDARD 20)
    else()
        set(CMAKE_CXX_STANDARD 17)
    endif()
endif()
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT NATRON_QT6)
    set(NATRON_SHIBOKEN_STD "-std=c++17")
elseif(CMAKE_CXX_STANDARD GREATER 20)
    set(NATRON_SHIBOKEN_STD "-std=c++20")
else()
    set(NATRON_SHIBOKEN_STD "-std=c++${CMAKE_CXX_STANDARD}")
endif()

option(NATRON_SYSTEM_LIBS "use system versions of dependencies instead of bundled ones" OFF)
option(NATRON_BUILD_TESTS "build the Natron test suite" ON)

# Install layout ("cmake --install"), see Documentation/source/maintainers/building.rst.
# FHS is the default on every platform, and installs the same files to the same places as before
# NATRON_INSTALL_LAYOUT existed. The installer scripts (tools/jenkins) pass -DNATRON_INSTALL_LAYOUT=PORTABLE.
set(NATRON_INSTALL_LAYOUT "FHS" CACHE STRING
    "install layout: FHS (bin/, share/, for Linux distributions and developers) or PORTABLE (the layout of the binary installers: bin/, Resources/, Plugins/ on Linux and Windows; everything inside Natron.app on macOS)")
set_property(CACHE NATRON_INSTALL_LAYOUT PROPERTY STRINGS FHS PORTABLE)
if(NOT NATRON_INSTALL_LAYOUT MATCHES "^(FHS|PORTABLE)$")
    message(FATAL_ERROR "NATRON_INSTALL_LAYOUT must be FHS or PORTABLE, not \"${NATRON_INSTALL_LAYOUT}\"")
endif()

if(EXISTS "${PROJECT_SOURCE_DIR}/OpenColorIO-Configs")
    set(NATRON_DEFAULT_OCIO_CONFIGS_DIR "${PROJECT_SOURCE_DIR}/OpenColorIO-Configs")
else()
    set(NATRON_DEFAULT_OCIO_CONFIGS_DIR "")
endif()
set(NATRON_OCIO_CONFIGS_DIR "${NATRON_DEFAULT_OCIO_CONFIGS_DIR}" CACHE PATH
    "directory containing the OpenColorIO-Configs to bundle and install (https://github.com/NatronGitHub/OpenColorIO-Configs); empty: none")
# (blender, Natron 2.5's default, is no longer bundled: it is a release asset of OpenColorIO-Configs;
# a build directory whose cache has the old default list gets the new one)
set(NATRON_OCIO_CONFIGS "natron;nuke-default" CACHE STRING
    "OpenColorIO configs from NATRON_OCIO_CONFIGS_DIR to bundle and install")
if(NATRON_OCIO_CONFIGS STREQUAL "blender;natron;nuke-default")
    # the default of a build directory configured before blender was dropped
    set(NATRON_OCIO_CONFIGS "natron;nuke-default" CACHE STRING
        "OpenColorIO configs from NATRON_OCIO_CONFIGS_DIR to bundle and install" FORCE)
    message(STATUS "NATRON_OCIO_CONFIGS: the old default \"blender;natron;nuke-default\" is now \"natron;nuke-default\"")
endif()

# Install directories, relative to CMAKE_INSTALL_PREFIX. Defaults depend on the layout;
# each one can be overridden with -D<name>=<dir>. They are STRING, not PATH: CMake would turn
# a relative PATH given on the command line into an absolute path.
# Natron looks for its resources relative to its executable:
#   OpenColorIO configs: ../Resources/OpenColorIO-Configs (all platforms),
#                        ../share/OpenColorIO-Configs and /usr/share/OpenColorIO-Configs (Linux)
#                        (Engine/Settings.cpp)
#   fontconfig:          ../Resources/etc/fonts (Engine/AppManager.cpp)
#   PyPlugs:             ../Plugins/PyPlugs, and /usr/share/Natron/Plugins on Linux (Engine/AppManager.cpp)
if(NATRON_INSTALL_LAYOUT STREQUAL "PORTABLE" AND APPLE)
    set(_bundledir ".")
    set(_bindir "Natron.app/Contents/MacOS")
    set(_resourcesdir "Natron.app/Contents/Resources")
    set(_pyplugsdir "Natron.app/Contents/Plugins/PyPlugs")
    # the licence texts ship inside the signed bundle, with the other resources
    set(_docdir "Natron.app/Contents/Resources")
    # tools/jenkins/build-OSX-installer.sh runs Tests from Natron.app/Contents/MacOS (and removes
    # it before signing), and its relative rpaths only resolve from there.
    set(_testsdir "Natron.app/Contents/MacOS")
elseif(NATRON_INSTALL_LAYOUT STREQUAL "PORTABLE")
    set(_bundledir ".")
    set(_bindir "bin")
    set(_resourcesdir "Resources")
    set(_pyplugsdir "Plugins/PyPlugs")
    set(_docdir "docs/natron")
    set(_testsdir "bin")
else()
    set(_bundledir "${CMAKE_INSTALL_BINDIR}")
    set(_bindir "${CMAKE_INSTALL_BINDIR}")
    if(WIN32)
        # On Windows, Natron only looks in ../Resources (see above).
        set(_resourcesdir "Resources")
    else()
        set(_resourcesdir "")
    endif()
    if(APPLE OR WIN32)
        set(_pyplugsdir "")
    else()
        set(_pyplugsdir "${CMAKE_INSTALL_DATADIR}/Natron/Plugins")
    endif()
    set(_docdir "")
    set(_testsdir "${CMAKE_INSTALL_BINDIR}")
endif()
if(NATRON_INSTALL_LAYOUT STREQUAL "FHS" AND NOT WIN32 AND NOT APPLE)
    set(_ociodir "${CMAKE_INSTALL_DATADIR}/OpenColorIO-Configs")
elseif(_resourcesdir)
    set(_ociodir "${_resourcesdir}/OpenColorIO-Configs")
else()
    set(_ociodir "") # macOS FHS: the configs are inside Natron.app
endif()
set(NATRON_INSTALL_BUNDLEDIR "${_bundledir}" CACHE STRING "install directory of Natron.app (macOS)")
set(NATRON_INSTALL_BINDIR "${_bindir}" CACHE STRING "install directory of Natron, NatronRenderer and natron-python")
set(NATRON_INSTALL_RESOURCESDIR "${_resourcesdir}" CACHE STRING "install directory of the resources (stylesheets, fonts, pixmaps); empty: none")
set(NATRON_INSTALL_PYPLUGSDIR "${_pyplugsdir}" CACHE STRING "install directory of the bundled PyPlugs; empty: none")
set(NATRON_INSTALL_OCIODIR "${_ociodir}" CACHE STRING "install directory of the OpenColorIO configs; empty: none (macOS: they are in Natron.app)")
set(NATRON_INSTALL_DOCDIR "${_docdir}" CACHE STRING "install directory of LICENSE.txt and LICENSE-GPL-3.0.txt; empty: none")
set(NATRON_INSTALL_TESTSDIR "${_testsdir}" CACHE STRING "install directory of Tests (cmake --install <build> --component Tests)")
# The defaults above depend on NATRON_INSTALL_LAYOUT: when it changes, reset the ones the user didn't set.
if(DEFINED _NATRON_INSTALL_LAYOUT_USED AND NOT _NATRON_INSTALL_LAYOUT_USED STREQUAL NATRON_INSTALL_LAYOUT)
    foreach(_v BUNDLEDIR BINDIR RESOURCESDIR PYPLUGSDIR OCIODIR DOCDIR TESTSDIR)
        if("${NATRON_INSTALL_${_v}}" STREQUAL "${_NATRON_INSTALL_${_v}_DEFAULT}")
            string(TOLOWER "${_v}" _lv)
            string(REGEX REPLACE "dir$" "" _lv "${_lv}")
            set(NATRON_INSTALL_${_v} "${_${_lv}dir}" CACHE STRING "" FORCE)
        endif()
    endforeach()
endif()
foreach(_v BUNDLEDIR BINDIR RESOURCESDIR PYPLUGSDIR OCIODIR DOCDIR TESTSDIR)
    string(TOLOWER "${_v}" _lv)
    string(REGEX REPLACE "dir$" "" _lv "${_lv}")
    set(_NATRON_INSTALL_${_v}_DEFAULT "${_${_lv}dir}" CACHE INTERNAL "")
endforeach()
set(_NATRON_INSTALL_LAYOUT_USED "${NATRON_INSTALL_LAYOUT}" CACHE INTERNAL "")

# Release flavour, build number and custom build name. Empty means a "Devel" build. Only the
# build farm should set these (tools/jenkins/build-natron.sh).
set(NATRON_BUILD_CONFIG "" CACHE STRING
    "release flavour shown in the version string: empty (Devel), SNAPSHOT, ALPHA, BETA, RC, STABLE or CUSTOM")
set_property(CACHE NATRON_BUILD_CONFIG PROPERTY STRINGS "" SNAPSHOT ALPHA BETA RC STABLE CUSTOM)
set(NATRON_BUILD_NUMBER "0" CACHE STRING
    "build number of an ALPHA, BETA or RC release (e.g. 2 for RC2)")
set(NATRON_BUILD_DATE "" CACHE STRING
    "UTC date of a SNAPSHOT build, YYYYMMDD, that the update check compares with the weekly builds' (empty: unknown)")
set(NATRON_CUSTOM_BUILD_USER_NAME "" CACHE STRING
    "for a CUSTOM build, the name shown instead of the version (\"Natron for <name>\")")
# The commits of Global/GitVersion.h (Natron -v, the About window, the saved projects): empty,
# Natron's are those of the checkout at build time; only the build farm sets them
# (tools/jenkins/build-natron.sh: those of the packages, and the plug-ins' commits).
set(NATRON_GIT_BRANCH "" CACHE STRING "the branch that Natron reports (empty: the checkout's, at build time)")
set(NATRON_GIT_COMMIT "" CACHE STRING "the commit that Natron reports (empty: the checkout's HEAD, at build time)")
foreach(_plugin IO MISC ARENA GMIC)
    set(NATRON_${_plugin}_GIT_COMMIT "" CACHE STRING "the commit of the bundled openfx-${_plugin} plug-ins that the About window shows (empty: none)")
endforeach()

# Build options: assertions, fast math, sanitizers, coverage.
option(NATRON_NO_ASSERTIONS
    "define NDEBUG, QT_NO_DEBUG, QT_NO_DEBUG_OUTPUT and QT_NO_WARNING_OUTPUT in every configuration, as the installers do"
    OFF)
option(NATRON_FAST_MATH
    "optimize with -O3 -ffast-math (MSVC: /O2 /fp:fast) in every configuration, allowing non-IEEE-conformant floating point; the installers don't use it"
    OFF)
set(NATRON_SANITIZE "" CACHE STRING
    "sanitizers passed to -fsanitize=, comma-separated (e.g. address, thread, undefined, or address,undefined); use with a Debug or RelWithDebInfo build")
option(NATRON_COVERAGE "instrument for code coverage with --coverage (GCC/Clang); use with a Debug build" OFF)

# DEBUG in the Debug configuration, QT_NO_DEBUG_OUTPUT in the others. Generator expressions, so that
# multi-configuration generators (Xcode, Ninja Multi-Config) follow the configuration being built,
# which CMAKE_BUILD_TYPE doesn't give them (#1638).
add_compile_definitions($<$<CONFIG:Debug>:DEBUG> $<$<NOT:$<CONFIG:Debug>>:QT_NO_DEBUG_OUTPUT>)
# With DEBUG, the main thread, the render threads and the watchers trap the floating point exceptions
# division by zero, invalid and overflow (Global/FloatingPointExceptions.h). Clang assumes by default
# that they are not trapped (-ffp-exception-behavior=ignore), and may compute an operation on both
# sides of a branch: at -O1, the v * 12.92f of Color::to_func_srgb() also for the v that the branch
# maps to 0, which overflows below -2.6e37 and was trapped while the viewer's LUT was filled. With
# maytrap, clang computes only the operations that the code does, as GCC does by default
# (-ftrapping-math). The other configurations don't trap and keep all the optimizations.
if(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT NATRON_FAST_MATH)
    add_compile_options($<$<AND:$<CONFIG:Debug>,$<COMPILE_LANGUAGE:C,CXX,OBJCXX>>:-ffp-exception-behavior=maytrap>)
endif()
if(WIN32)
    # Debug builds need minimal optimizations to avoid excessive link times and link errors related to Eigen.
    add_compile_options($<$<CONFIG:Debug>:-O>)
endif()
# Only for the Windows setting below, which needs it at configure time: Natron is built on Windows
# with MSYS2 and Ninja, a single-configuration generator that sets CMAKE_BUILD_TYPE.
set(IS_DEBUG_BUILD OFF)
if(CMAKE_BUILD_TYPE MATCHES "^(debug|Debug|DEBUG)$")
    set(IS_DEBUG_BUILD ON)
endif()

if(NOT DEFINED CMAKE_BUILD_TYPE OR CMAKE_BUILD_TYPE STREQUAL "")
    set(CMAKE_BUILD_TYPE "RelWithDebInfo" CACHE STRING "Choose the type of build." FORCE)
    message(STATUS "Setting build type to '${CMAKE_BUILD_TYPE}' as none was specified.")
endif()

find_package(Boost COMPONENTS headers serialization CONFIG)
if(WIN32)
    # Prevent looking in the registry so that the MinGW python can be found.
    set(Python3_FIND_REGISTRY NEVER)
endif()
find_package(Python3 COMPONENTS Interpreter Development)

# RPATH of the installed binaries (CMake drops the build-tree RPATH at install time).
if(NATRON_INSTALL_LAYOUT STREQUAL "PORTABLE")
    # The installers bundle the libraries next to the binaries: only relative paths,
    # so that no build machine path (MacPorts, SDK) is searched on the user's machine.
    # On macOS the PySide2/Shiboken2 libraries are bundled in their site-packages directories,
    # as tools/jenkins/build-OSX-installer.sh does.
    if(APPLE)
        set(_natron_rpath "@loader_path/../Frameworks")
        if(Python3_VERSION_MAJOR AND Python3_VERSION_MINOR)
            set(_natron_pysite "@loader_path/../Frameworks/Python.framework/Versions/${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}/lib/python${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}/site-packages")
            # The installer script must bundle the same Python version (its PYVER).
            message(STATUS "PORTABLE install: PySide rpaths use the bundled Python ${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR} (must match PYVER of the installer script)")
            if(NATRON_QT6)
                list(APPEND _natron_rpath "${_natron_pysite}/shiboken6" "${_natron_pysite}/PySide6")
            else()
                list(APPEND _natron_rpath "${_natron_pysite}/shiboken2" "${_natron_pysite}/PySide2")
            endif()
        endif()
    else()
        set(_natron_rpath "$ORIGIN/../lib")
    endif()
    if(NOT DEFINED CMAKE_INSTALL_RPATH)
        set(CMAKE_INSTALL_RPATH "${_natron_rpath}")
    endif()
    if(NOT DEFINED CMAKE_INSTALL_RPATH_USE_LINK_PATH)
        set(CMAKE_INSTALL_RPATH_USE_LINK_PATH FALSE)
    endif()
elseif(NOT DEFINED CMAKE_INSTALL_RPATH_USE_LINK_PATH)
    # FHS: installed binaries keep the paths of the libraries they were linked with outside the
    # build tree (Qt, PySide2/Shiboken2, MacPorts libraries), so that they run where they are
    # installed. Pass -DCMAKE_INSTALL_RPATH_USE_LINK_PATH=OFF to install without them.
    set(CMAKE_INSTALL_RPATH_USE_LINK_PATH TRUE)
endif()

if(IS_DEBUG_BUILD AND WIN32)
    # Explicitly setting SHIBOKEN_PYTHON_LIBRARIES variable to avoid PYTHON_DEBUG_LIBRARY-NOTFOUND
    # link errors on Windows debug builds.
    set(SHIBOKEN_PYTHON_LIBRARIES ${Python3_LIBRARIES})
endif()

set(QT_COMPONENTS Core Gui Network Widgets Concurrent)
if(NATRON_QT6)
    list(APPEND QT_COMPONENTS OpenGLWidgets)
    find_package(Qt6 6.3 CONFIG REQUIRED COMPONENTS ${QT_COMPONENTS})
    # Shiboken6Config.cmake looks for Python with find_package(Python), not Python3, so it
    # ignores Python3_EXECUTABLE and may pick another Python (on macOS, Xcode's Python 3.9,
    # which shiboken6 rejects). Use the Python found above unless Python_EXECUTABLE is set.
    if(NOT DEFINED Python_EXECUTABLE AND Python3_EXECUTABLE)
        set(Python_EXECUTABLE "${Python3_EXECUTABLE}")
    endif()
    # No CMP0148 counterpart of the Qt5 block below: Shiboken6Config.cmake uses FindPython, not FindPythonInterp.
    find_package(Shiboken6 6.3 CONFIG REQUIRED COMPONENTS libshiboken6)
    find_package(Shiboken6Tools 6.3 CONFIG REQUIRED COMPONENTS shiboken6)
    find_package(PySide6 6.3 CONFIG REQUIRED COMPONENTS pyside6)
    set(QT_VERSION_MAJOR 6)
    set(PYSIDE_VERSION_MAJOR 6)

    get_target_property(PYSIDE_INCLUDE_DIRS PySide6::pyside6 INTERFACE_INCLUDE_DIRECTORIES)
    set(QTCORE_INCLUDE_DIRS ${Qt6Core_INCLUDE_DIRS})
    set(QTGUI_INCLUDE_DIRS ${Qt6Gui_INCLUDE_DIRS})
    set(QTWIDGETS_INCLUDE_DIRS ${Qt6Widgets_INCLUDE_DIRS})

    set(SHIBOKEN_EXE Shiboken6::shiboken6)
    set(SHIBOKEN_LIB Shiboken6::libshiboken)
    set(PYSIDE_LIB PySide6::pyside6)
else()
    find_package(Qt5 5.15 CONFIG REQUIRED COMPONENTS ${QT_COMPONENTS})
    # Shiboken2 5.15's CMake config uses FindPythonInterp/FindPythonLibs (CMP0148). RB-2.6 only: remove in RB-2.7.
    if(POLICY CMP0148)
        cmake_policy(PUSH)
        cmake_policy(SET CMP0148 OLD)
    endif()
    # Those modules take the newest Python they find, not the one found above (on Windows,
    # MSYS2's Python next to the package repository's natron_python3.13, which PySide2 is built
    # for): give them that one, unless they are set.
    list(LENGTH Python3_LIBRARIES _natron_py_libs)
    list(LENGTH Python3_INCLUDE_DIRS _natron_py_incs)
    if(Python3_EXECUTABLE AND _natron_py_libs EQUAL 1 AND _natron_py_incs EQUAL 1)
        set(PYTHON_EXECUTABLE "${Python3_EXECUTABLE}" CACHE FILEPATH "Python interpreter (FindPythonInterp)")
        set(PYTHON_LIBRARY "${Python3_LIBRARIES}" CACHE FILEPATH "Python library (FindPythonLibs)")
        set(PYTHON_INCLUDE_DIR "${Python3_INCLUDE_DIRS}" CACHE PATH "Python headers (FindPythonLibs)")
    endif()
    unset(_natron_py_libs)
    unset(_natron_py_incs)
    find_package(Shiboken2 5.15 CONFIG QUIET COMPONENTS libshiboken2 shiboken2)
    find_package(PySide2 5.15 CONFIG QUIET COMPONENTS pyside2)
    if(POLICY CMP0148)
        cmake_policy(POP)
    endif()
    if(NOT Shiboken2_FOUND AND NOT PySide2_FOUND)
        # No CMake config files (PySide2 built with setup.py, e.g. MacPorts' py*-pyside2,
        # or the download.qt.io wheels): locate them from the Python installation.
        include(${CMAKE_CURRENT_SOURCE_DIR}/cmake/PySide2FromPython.cmake)
        _natron_pyside2_from_python(5.15)
    elseif(NOT Shiboken2_FOUND OR NOT PySide2_FOUND)
        message(FATAL_ERROR "Found only one of the Shiboken2 (${Shiboken2_FOUND}) and PySide2 (${PySide2_FOUND}) "
            "CMake config packages: set Shiboken2_DIR and PySide2_DIR to matching installs.")
    endif()
    # Shiboken2Config checks only the major version when Shiboken2 uses the limited API, and keeps
    # the PYTHON_* cache entries of an earlier configure: with another Python, Natron would load
    # two Python libraries.
    if(Shiboken2_FOUND AND DEFINED SHIBOKEN_PYTHON_VERSION_MINOR
       AND NOT "${SHIBOKEN_PYTHON_VERSION_MAJOR}.${SHIBOKEN_PYTHON_VERSION_MINOR}" STREQUAL
               "${Python3_VERSION_MAJOR}.${Python3_VERSION_MINOR}")
        message(FATAL_ERROR "Shiboken2 is built for Python "
            "${SHIBOKEN_PYTHON_VERSION_MAJOR}.${SHIBOKEN_PYTHON_VERSION_MINOR}, but Python "
            "${Python3_VERSION} (${Python3_EXECUTABLE}) was found: configure a new build directory "
            "with -DPython3_EXECUTABLE=<python${SHIBOKEN_PYTHON_VERSION_MAJOR}.${SHIBOKEN_PYTHON_VERSION_MINOR}>.")
    endif()
    set(QT_VERSION_MAJOR 5)
    set(PYSIDE_VERSION_MAJOR 2)

    get_target_property(PYSIDE_INCLUDE_DIRS PySide2::pyside2 INTERFACE_INCLUDE_DIRECTORIES)
    set(QTCORE_INCLUDE_DIRS ${Qt5Core_INCLUDE_DIRS})
    set(QTGUI_INCLUDE_DIRS ${Qt5Gui_INCLUDE_DIRS})
    set(QTWIDGETS_INCLUDE_DIRS ${Qt5Widgets_INCLUDE_DIRS})

    set(SHIBOKEN_EXE Shiboken2::shiboken2)
    set(SHIBOKEN_LIB Shiboken2::libshiboken)
    set(PYSIDE_LIB PySide2::pyside2)
endif()

# With Qt frameworks (macOS), the Qt include directories are <prefix>/lib/QtCore.framework[/Headers],
# so the shiboken parser needs -F<prefix>/lib to resolve <QtCore/qnamespace.h> and the like.
# Both Qt5 and Qt6 (e.g. MacPorts' qt5 and qt6 ports, the official macOS Qt builds) use frameworks.
set(SHIBOKEN_QT_FRAMEWORK_ARGS)
foreach(dir IN LISTS QTCORE_INCLUDE_DIRS QTGUI_INCLUDE_DIRS QTWIDGETS_INCLUDE_DIRS)
    if(dir MATCHES "^(.*)/[^/]+\\.framework(/Headers)?$")
        list(APPEND SHIBOKEN_QT_FRAMEWORK_ARGS "-F${CMAKE_MATCH_1}")
    endif()
endforeach()
if(SHIBOKEN_QT_FRAMEWORK_ARGS)
    list(REMOVE_DUPLICATES SHIBOKEN_QT_FRAMEWORK_ARGS)
endif()

# A Release Shiboken (the Natron SDKs, MSYS2) puts NDEBUG in the INTERFACE_COMPILE_DEFINITIONS of its library
# target, so everything that links it would inherit it, and a Debug build would have no assertions. Remove it on
# every platform and in every configuration: the build type (CMAKE_CXX_FLAGS_<CONFIG>) and NATRON_NO_ASSERTIONS
# decide whether NDEBUG is defined. The PySide targets define no NDEBUG.
get_property(SHIBOKEN_DEFS TARGET ${SHIBOKEN_LIB} PROPERTY INTERFACE_COMPILE_DEFINITIONS)
if(SHIBOKEN_DEFS)
    list(REMOVE_ITEM SHIBOKEN_DEFS NDEBUG)
    set_property(TARGET ${SHIBOKEN_LIB} PROPERTY INTERFACE_COMPILE_DEFINITIONS ${SHIBOKEN_DEFS})
endif()

# shiboken6 is built with FORCE_LIMITED_API by default, and its imported
# target then passes Py_LIMITED_API on to everything that links it, including
# Natron's own Engine and Gui code, which uses the full CPython API. Natron's
# bindings are embedded modules, so the stable ABI brings nothing: drop the
# definition and build against the full API. Qt6 only, so that Qt5 compile
# flags stay exactly as they were.
if(NATRON_QT6)
    get_property(_shiboken_defs TARGET ${SHIBOKEN_LIB} PROPERTY INTERFACE_COMPILE_DEFINITIONS)
    if(_shiboken_defs)
        list(FILTER _shiboken_defs EXCLUDE REGEX "^Py_LIMITED_API")
        set_property(TARGET ${SHIBOKEN_LIB} PROPERTY INTERFACE_COMPILE_DEFINITIONS ${_shiboken_defs})
    endif()
endif()

#Since in Natron and OpenFX all strings are supposed UTF-8 and that the constructor
#for QString(const char*) assumes ASCII strings, we may run into troubles
add_compile_definitions(QT_NO_CAST_FROM_ASCII)

if (MSVC)
    # Allow __cplusplus to properly reflect the c++ standard version.
    add_compile_options(/Zc:__cplusplus)
    add_compile_definitions(__STDC_LIMIT_MACROS WIN32_LEAN_AND_MEAN _USE_MATH_DEFINES)
else()
    SET(CMAKE_C_FLAGS "${CMAKE_C_FLAGS} -Wmissing-prototypes" )
    add_compile_options(-Wall -Wextra -Wmissing-declarations -Wno-multichar -Winit-self -Wno-long-long
                        -Wvla -Wdate-time -Wno-format-overflow
                        $<$<COMPILE_LANGUAGE:CXX>:-Wno-deprecated-copy>)
    if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        add_compile_options(-Wshift-overflow=2 -Wduplicated-cond -Wno-stringop-overflow)
    endif()
endif()

# Clang's thread-safety analysis of the locks annotated in Global/QtLocks.h. Only where the compiler has the
# reentrant_capability attribute (Clang 21 and later, Apple clang 21 included), which the recursive locks need:
# tested on the attribute rather than on a version, since CMake numbers Apple's compiler (AppleClang) its own
# way. A warning; NATRON_THREAD_SAFETY_WERROR makes it an error (-Werror=thread-safety) where the analysis is on, and
# does nothing elsewhere. Where it is turned on, and why not elsewhere: the NATRON_THREAD_SAFETY_WERROR entry of
# Documentation/source/maintainers/building.rst.
option(NATRON_THREAD_SAFETY_ANALYSIS "warn with Clang's -Wthread-safety where the compiler supports the annotations of Global/QtLocks.h" ON)
option(NATRON_THREAD_SAFETY_WERROR "make the -Wthread-safety warnings errors, where NATRON_THREAD_SAFETY_ANALYSIS enables them" OFF)
if(NATRON_THREAD_SAFETY_ANALYSIS AND CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
    include(CheckCXXSourceCompiles)
    check_cxx_source_compiles("
#if !__has_attribute(reentrant_capability)
#error no reentrant_capability
#endif
int main() { return 0; }" NATRON_HAVE_REENTRANT_CAPABILITY)
    if(NATRON_HAVE_REENTRANT_CAPABILITY)
        add_compile_options($<$<COMPILE_LANGUAGE:CXX,OBJCXX>:-Wthread-safety>)
        if(NATRON_THREAD_SAFETY_WERROR)
            add_compile_options($<$<COMPILE_LANGUAGE:CXX,OBJCXX>:-Werror=thread-safety>)
        endif()
    endif()
endif()

if(NATRON_NO_ASSERTIONS)
    add_compile_definitions(NDEBUG QT_NO_DEBUG QT_NO_DEBUG_OUTPUT QT_NO_WARNING_OUTPUT)
endif()

if(NATRON_FAST_MATH)
    # Compile options come after CMAKE_<LANG>_FLAGS_<CONFIG> on the command line, so this
    # overrides the -O level of every configuration.
    # -O3 -ffast-math is the documented equivalent of -Ofast, which clang >= 19 deprecates.
    if(MSVC)
        add_compile_options(/O2 /fp:fast)
    else()
        add_compile_options(-O3 -ffast-math)
    endif()
endif()

if(NOT NATRON_SANITIZE STREQUAL "")
    if(MSVC)
        add_compile_options(/fsanitize=${NATRON_SANITIZE})
    else()
        add_compile_options(-fsanitize=${NATRON_SANITIZE} -fno-omit-frame-pointer -fno-optimize-sibling-calls)
        add_link_options(-fsanitize=${NATRON_SANITIZE})
    endif()
endif()

if(NATRON_COVERAGE)
    if(MSVC)
        message(FATAL_ERROR "NATRON_COVERAGE needs GCC or Clang")
    endif()
    add_compile_options(--coverage)
    add_link_options(--coverage)
endif()

# Bundled third-party code (libs/*) is
# compiled without warnings: they are not ours to fix, and they hid Natron's
# own warnings. Use as a PRIVATE target option or a per-source COMPILE_OPTIONS.
# The bundled include directories are also SYSTEM, so that their headers don't
# warn in Natron's translation units.
if (MSVC)
    set(NATRON_THIRD_PARTY_NO_WARNINGS /w)
else()
    set(NATRON_THIRD_PARTY_NO_WARNINGS -w)
endif()
# The Python bindings generated by Shiboken (Engine/Qt*/NatronEngine/*.cpp,
# Gui/Qt*/NatronGui/*.cpp) trigger these by design (method tables, init
# functions without prototypes, unused self/args parameters). All the other
# warnings stay enabled on them.
set(NATRON_BINDINGS_NO_WARNINGS)
if (NOT MSVC)
    set(NATRON_BINDINGS_NO_WARNINGS -Wno-cast-function-type -Wno-missing-field-initializers
                                    -Wno-unused-parameter -Wno-missing-declarations)
endif()

if(NATRON_SYSTEM_LIBS)
    # An installed Ceres brings its glog (or miniglog) with its CMake target.
    find_package(Ceres)
endif()

if(UNIX AND NOT APPLE)
    # XInitThreads() (AppManager); the OpenGL contexts are openfx HostSupport's, which loads EGL, libGL and
    # libX11 at run time
    find_package(X11 REQUIRED)
elseif(APPLE)
    enable_language(OBJCXX)
elseif(WIN32)
    enable_language(RC)
    add_compile_definitions(WINDOWS WIN32 _UNICODE UNICODE NOMINMAX QHTTP_SERVER_STATIC)
    if (NOT MSVC)
        if (CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|x86_64)$")
            # Natron 2.6's minimum x86-64 processor: x86-64-v2 (SSE4.2, POPCNT), on Windows as on
            # Linux, where the Rocky Linux 9 compilers already default to it. MSYS2's default is
            # -march=nocona -msahf. C and C++ only, not windres. ARM64 keeps the compiler's default.
            add_compile_options($<$<COMPILE_LANGUAGE:C,CXX>:-march=x86-64-v2>
                                $<$<COMPILE_LANGUAGE:C,CXX>:-mtune=generic>)
        endif()
        add_compile_options(-municode)
        if (CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
            # compile and link (thread-safe exception handling with MinGW-w64)
            add_compile_options(-mthreads)
            add_link_options(-mthreads)
        endif()
        # Only Natron itself is a GUI program (WIN32_EXECUTABLE in App/CMakeLists.txt,
        # which adds -mwindows). NatronRenderer, natron-python and Tests are
        # console programs.
        add_link_options(-municode)
        set(CMAKE_RC_COMPILER_INIT windres)
        set(CMAKE_RC_COMPILE_OBJECT
            "<CMAKE_RC_COMPILER> <FLAGS> -O coff <DEFINES> -i <SOURCE> -o <OBJECT>")
    endif()
endif()

set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

# The stack reserve of the main thread of the Windows executables (Natron, NatronRenderer, natron-python,
# Tests).
# The main thread of a Windows program gets the stack reserve of the executable header, set at link
# time: by default 2 MB with GNU ld (MinGW-w64), 1 MB with lld and MSVC link.exe, much less than the main
# thread of Linux and macOS programs (8 MB). Renders can run on the main thread
# (QFuture::waitForFinished() runs a queued QtConcurrent task on the waiting thread), as well as
# GUI-thread recursions such as getRegionOfDefinition() from the viewer, so with a deep node graph the
# main thread can overflow long before the render threads (#1440).
# The reserve is only address space: the main thread commits its stack pages as it touches them (the
# commit size of the header stays at its default, 4 KB). It is also the reserve of the other threads:
# Qt passes the stack size of a thread (NATRON_RENDER_THREAD_STACK_SIZE in Engine/ThreadPool.h, 4 MB on
# Windows, for the threads that render) to CreateThread() as the size committed at creation, and a
# thread whose commit is smaller than the executable's reserve reserves that, so the threads that
# render reserve 8 MB and commit 4 MB when they start. Tests gets it as a compile definition
# (DeepGraphRender.StackBounds).
set(NATRON_MAIN_THREAD_STACK_SIZE 8388608) # 8 MB
function(natron_set_main_thread_stack_size target)
    if(WIN32)
        if(MSVC) # MSVC and clang-cl
            target_link_options(${target} PRIVATE "/STACK:${NATRON_MAIN_THREAD_STACK_SIZE}")
        else() # MinGW-w64 (GNU ld or lld)
            target_link_options(${target} PRIVATE "-Wl,--stack,${NATRON_MAIN_THREAD_STACK_SIZE}")
        endif()
    endif()
endfunction()

# The processor check (Global/CpuCheck.c, #2955), in each executable: on Windows x86-64, a processor without
# SSE4.2 or POPCNT gets a message instead of an illegal instruction (Linux's loader refuses the Rocky Linux 9
# builds itself, see the file). Built for the x86-64 baseline, which comes after the compiler's default
# (x86-64-v2 on Rocky Linux 9) and -march=x86-64-v2 (MinGW, above), and without sanitizers: it runs before
# the executable's static initializers.
set(NATRON_CPU_CHECK_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/Global/CpuCheck.c")
# natron_add_cpu_check(<target> [GUI]): GUI for Natron (WIN32_EXECUTABLE), which shows the message in a box;
# the console programs only write it to stderr.
function(natron_add_cpu_check target)
    target_sources(${target} PRIVATE "${NATRON_CPU_CHECK_SOURCE}")
    if(ARGV1 STREQUAL "GUI")
        set_source_files_properties("${NATRON_CPU_CHECK_SOURCE}" TARGET_DIRECTORY ${target}
            PROPERTIES COMPILE_DEFINITIONS NATRON_CPU_CHECK_GUI)
    endif()
    if(NOT MSVC AND NOT APPLE AND CMAKE_SYSTEM_PROCESSOR MATCHES "^(AMD64|amd64|x86_64)$")
        set_source_files_properties("${NATRON_CPU_CHECK_SOURCE}" TARGET_DIRECTORY ${target}
            PROPERTIES COMPILE_OPTIONS "-march=x86-64;-mtune=generic;-fno-sanitize=all")
    endif()
endfunction()

enable_testing()

add_subdirectory(libs)

# HostSupport: openfx's OfxHost target (openfx::HostSupport), with Natron's options and the
# parametric parameters of libs/OpenFX_extensions. It links ${CMAKE_DL_LIBS} itself (dlopen in
# ofxhBinary.cpp).
# These normal variables intentionally force openfx's options: a user's -DOFX_*=... has no effect.
set(OFX_BUILD_HOSTSUPPORT ON)
set(OFX_EXTENSIONS_NATRON ON)
set(OFX_EXTENSIONS_NUKE ON)
set(OFX_EXTENSIONS_TUTTLE ON)
set(OFX_EXTENSIONS_VEGAS ON)
set(OFX_EXTENSIONS_RESOLVE ON)
set(OFX_SUPPORTS_OPENGLRENDER ON)
set(OFX_SUPPORTS_MULTITHREAD ON)
set(OFX_SUPPORTS_DIALOG ON)
set(OFX_SUPPORTS_PARAMETRIC ON)
# openfx::HostSupportOpenGL (target OfxHostOpenGL, libs/OpenFX/HostSupport/src/opengl): offscreen
# OpenGL contexts (CGL, WGL, EGL, GLX), textures and renders (#1984). EGL, libGL and libX11 are
# loaded at run time.
set(OFX_HOSTSUPPORT_OPENGL ON)
# openfx::HostSupportOpenCL (target OfxHostOpenCL): OpenCL devices, queues and renders. The OpenCL ICD loader (the
# OpenCL framework on macOS) is loaded at run time: no build dependency.
set(OFX_HOSTSUPPORT_OPENCL ON)
# openfx::HostSupportMetal (target OfxHostMetal): Metal devices, command queues and renders (Metal buffers and
# textures), macOS only. Objective-C++ with ARC inside the library; its headers are plain C++, so Natron's own sources
# stay C++. The Metal and Foundation frameworks are in every macOS SDK.
if(APPLE)
    set(OFX_HOSTSUPPORT_METAL ON)
endif()
# openfx::HostSupportCUDA (target OfxHostCUDA, libs/OpenFX/HostSupport/src/cuda): CUDA devices, streams and renders
# (#1987), on Linux and Windows; macOS has no CUDA, and nothing CUDA is built there. The CUDA driver (libcuda.so.1,
# nvcuda.dll) is loaded at run time: no CUDA toolkit is needed.
if(NOT APPLE)
    set(OFX_HOSTSUPPORT_CUDA ON)
endif()
# openfx's HostSupport Python bindings (HostSupport/python, which needs nanobind): not used by Natron
set(OFX_PYTHON_BINDINGS OFF)
add_subdirectory(libs/OpenFX EXCLUDE_FROM_ALL)
target_sources(OfxHost PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/libs/OpenFX_extensions/ofxhParametricParam.cpp)
target_include_directories(OfxHost PUBLIC $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/libs/OpenFX_extensions>)
add_library(HostSupport ALIAS OfxHost)
add_library(HostSupportOpenGL ALIAS OfxHostOpenGL)
add_library(HostSupportOpenCL ALIAS OfxHostOpenCL)
if(APPLE)
    add_library(HostSupportMetal ALIAS OfxHostMetal)
endif()
if(OFX_HOSTSUPPORT_CUDA)
    add_library(HostSupportCUDA ALIAS OfxHostCUDA)
endif()

# Release flavour, read by Global/Macros.h. Set after the bundled libs and
# HostSupport so that changing the build number does not rebuild them.
string(TOUPPER "${NATRON_BUILD_CONFIG}" _natron_build_config)
if(NOT NATRON_BUILD_NUMBER MATCHES "^[0-9]+$")
    message(FATAL_ERROR "NATRON_BUILD_NUMBER must be a non-negative integer, not '${NATRON_BUILD_NUMBER}'")
endif()
if(_natron_build_config STREQUAL "")
    # Devel build
elseif(_natron_build_config MATCHES "^(SNAPSHOT|ALPHA|BETA|RC|STABLE)$")
    add_compile_definitions(NATRON_CONFIG_${_natron_build_config})
elseif(_natron_build_config STREQUAL "CUSTOM")
    # Like tools/jenkins/build-natron.sh: a stable build that shows the user name.
    if(NATRON_CUSTOM_BUILD_USER_NAME STREQUAL "")
        message(FATAL_ERROR "NATRON_BUILD_CONFIG=CUSTOM needs NATRON_CUSTOM_BUILD_USER_NAME")
    endif()
    # Global/Macros.h stringizes the name as a preprocessor token (see below): a comma, a
    # quote, a backslash, a parenthesis, a '#' or a comment ("//", "/*") breaks that, and a
    # ';' splits the CMake list.
    if(NATRON_CUSTOM_BUILD_USER_NAME MATCHES "[,\"'\\();#]|//|/\\*")
        message(FATAL_ERROR "NATRON_CUSTOM_BUILD_USER_NAME '${NATRON_CUSTOM_BUILD_USER_NAME}' "
            "can't contain any of , \" ' \\ ( ) ; # // /*")
    endif()
    add_compile_definitions(NATRON_CONFIG_STABLE)
else()
    message(FATAL_ERROR "Unknown NATRON_BUILD_CONFIG '${NATRON_BUILD_CONFIG}': "
        "use an empty value (Devel), SNAPSHOT, ALPHA, BETA, RC, STABLE or CUSTOM")
endif()
if(NOT _natron_build_config STREQUAL "")
    message(STATUS "Natron release flavour: ${_natron_build_config}, build number ${NATRON_BUILD_NUMBER}")
endif()
add_compile_definitions(NATRON_BUILD_NUMBER=${NATRON_BUILD_NUMBER})
# only Engine/AppInstance.cpp reads it (Engine/CMakeLists.txt): a new date rebuilds that file only
if(NOT NATRON_BUILD_DATE STREQUAL "" AND NOT NATRON_BUILD_DATE MATCHES "^[1-9][0-9][0-9][0-9][01][0-9][0-3][0-9]$")
    message(FATAL_ERROR "NATRON_BUILD_DATE must be empty or a date, YYYYMMDD, not '${NATRON_BUILD_DATE}'")
endif()
if(_natron_build_config STREQUAL "CUSTOM")
    # Only for a CUSTOM build: Global/Macros.h stringizes the
    # token, so it must be the bare name. Quotes, or an empty token, would end up in the
    # name shown by the splash screen and the About window (e.g. 'Natron for ""').
    add_compile_definitions(NATRON_CUSTOM_BUILD_USER_TOKEN=${NATRON_CUSTOM_BUILD_USER_NAME})
elseif(NOT NATRON_CUSTOM_BUILD_USER_NAME STREQUAL "")
    message(WARNING "NATRON_CUSTOM_BUILD_USER_NAME is only used with NATRON_BUILD_CONFIG=CUSTOM: ignored")
endif()


# Global/GitVersion.h, generated at every build (cmake/NatronGitVersion.cmake writes it only when
# it changes: a new commit recompiles only the files that include it). Its directory comes before
# every other include directory, so that a Global/GitVersion.h left in the source tree by an older
# package build is never used. NatronEngine and NatronGui depend on the target.
find_package(Git QUIET)
set(NATRON_GIT_VERSION_DIR "${PROJECT_BINARY_DIR}/GitVersion")
add_custom_target(NatronGitVersion
    COMMAND "${CMAKE_COMMAND}" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}" "-DOUTPUT=${NATRON_GIT_VERSION_DIR}/Global/GitVersion.h"
        "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}" "-DNATRON_GIT_BRANCH=${NATRON_GIT_BRANCH}" "-DNATRON_GIT_COMMIT=${NATRON_GIT_COMMIT}"
        "-DIO_GIT_COMMIT=${NATRON_IO_GIT_COMMIT}" "-DMISC_GIT_COMMIT=${NATRON_MISC_GIT_COMMIT}"
        "-DARENA_GIT_COMMIT=${NATRON_ARENA_GIT_COMMIT}" "-DGMIC_GIT_COMMIT=${NATRON_GMIC_GIT_COMMIT}"
        -P "${PROJECT_SOURCE_DIR}/cmake/NatronGitVersion.cmake"
    BYPRODUCTS "${NATRON_GIT_VERSION_DIR}/Global/GitVersion.h"
    VERBATIM)
include_directories(BEFORE "${NATRON_GIT_VERSION_DIR}")

add_subdirectory(Engine)
add_subdirectory(GuiRecorder)

add_subdirectory(PythonBin)

add_subdirectory(Renderer)

add_subdirectory(Gui)

if(NATRON_BUILD_TESTS)
    add_subdirectory(Tests)
    # tools/normalize: the C++ SIGNAL()/SLOT() normalizer, the reference that its normalize_tool
    # test checks normalize.py (the CI and pre-commit check) against; not installed
    add_subdirectory(tools/normalize)
endif()

add_subdirectory(App)
