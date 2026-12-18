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

include(FindPkgConfig)

pkg_check_modules(Cairo REQUIRED IMPORTED_TARGET cairo fontconfig)

file(GLOB NatronEngine_HEADERS CONFIGURE_DEPENDS *.h)
file(GLOB NatronEngine_SOURCES CONFIGURE_DEPENDS *.cpp)

set(PYENGINE_OUT ${CMAKE_CURRENT_BINARY_DIR}/Qt${QT_VERSION_MAJOR})
set(PYENGINE_INCLUDE_DIRS ${PYSIDE_INCLUDE_DIRS} ${PYSIDE_INCLUDE_DIRS}/QtCore)
list(APPEND PYENGINE_INCLUDE_DIRS ${QTCORE_INCLUDE_DIRS} ${Python3_INCLUDE_DIRS} ${Boost_INCLUDE_DIRS})
list(TRANSFORM PYENGINE_INCLUDE_DIRS PREPEND "-I" OUTPUT_VARIABLE PYENGINE_INCS)
set(PYENGINE_HEADER PySide${PYSIDE_VERSION_MAJOR}_Engine_Python.h)

set(shiboken_args
    "${NATRON_SHIBOKEN_STD}" "--enable-parent-ctor-heuristic" "--use-isnull-as-nb_nonzero"
    "--avoid-protected-hack" "--enable-pyside-extensions"
    "-I." "-I.." "-I../Global" "-I../libs/OpenFX/include" ${PYENGINE_INCS} ${SHIBOKEN_QT_FRAMEWORK_ARGS}
    "-T${PYSIDE_TYPESYSTEMS}" "--output-directory=${PYENGINE_OUT}"
    "${PYENGINE_HEADER}" "typesystem_engine.xml")

execute_process(COMMAND ${Python3_EXECUTABLE} ../tools/utils/sourceList.py typesystem_engine.xml ${PYENGINE_OUT}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE PyEngine_SOURCES)
set_property(SOURCE ${PyEngine_SOURCES} PROPERTY SKIP_AUTOGEN ON)
set_property(SOURCE ${PyEngine_SOURCES} APPEND PROPERTY COMPILE_OPTIONS ${NATRON_BINDINGS_NO_WARNINGS})
add_custom_command(OUTPUT ${PyEngine_SOURCES}
    COMMAND $<TARGET_FILE:${SHIBOKEN_EXE}> ${shiboken_args}
    COMMAND ${Python3_EXECUTABLE} ../tools/utils/sourceCleanup.py typesystem_engine.xml ${PYENGINE_OUT}
    DEPENDS ${SHIBOKEN_EXE} ${PYENGINE_HEADER} ../Global/ShibokenClangCompat.h ${NatronEngine_HEADERS} ../tools/utils/sourceCleanup.py typesystem_engine.xml
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

if(UNIX AND NOT APPLE)
    set(XDG_LIBS ${X11_LIBRARIES})
endif()


list(APPEND NatronEngine_SOURCES
    ${NatronEngine_SOURCES}
    ${PyEngine_SOURCES}
    ../Global/glad_source.c
    ../Global/FStreamsSupport.cpp
    ../Global/ProcInfo.cpp
    ../Global/PythonUtils.cpp
    ../Global/StrUtils.cpp
    ../libs/SequenceParsing/SequenceParsing.cpp
)
add_library(NatronEngine STATIC ${NatronEngine_HEADERS} ${NatronEngine_SOURCES})
# Global/GitVersion.h (see CMakeLists.txt)
add_dependencies(NatronEngine NatronGitVersion)
# ThreadSanitizer builds with Qt 5 on Linux: ThreadSanitizer is told about the locks of Qt's mutexes,
# which it can't see (see Global/QtThreadSanitizer.cpp), in each executable that links the Engine
# (an INTERFACE source of the executables only: each of them compiles it, and its definitions come
# before libQt5Core's; it includes and calls QtConcurrent)
if(NATRON_SANITIZE MATCHES "(^|,)thread(,|$)" AND CMAKE_SYSTEM_NAME STREQUAL "Linux")
    if(NATRON_QT6)
        message(FATAL_ERROR "TODO(Qt6): port Global/QtThreadSanitizer.cpp to Qt 6 (its QWaitCondition, QReadWriteLock and QSemaphore; Qt 6 annotates QMutex itself)")
    endif()
    target_sources(NatronEngine INTERFACE
        "$<$<STREQUAL:$<TARGET_PROPERTY:TYPE>,EXECUTABLE>:${CMAKE_CURRENT_SOURCE_DIR}/../Global/QtThreadSanitizer.cpp>")
    target_link_libraries(NatronEngine INTERFACE Qt::Concurrent)
endif()
# the date of a snapshot build, for the update check (see the top-level CMakeLists.txt)
if(NOT NATRON_BUILD_DATE STREQUAL "")
    set_property(SOURCE AppInstance.cpp APPEND PROPERTY COMPILE_DEFINITIONS NATRON_BUILD_DATE=${NATRON_BUILD_DATE})
endif()
# The bundled libraries come first: their include directories are SYSTEM, and
# SYSTEM include directories are searched in this order, so their headers stay
# ahead of an installed copy (e.g. ceres or glog in /opt/local/include).
target_link_libraries(NatronEngine
    PRIVATE
        ceres
        md4c
        mv
        tess
)
target_link_libraries(NatronEngine
    PUBLIC
        HostSupport
        HostSupportOpenGL
        HostSupportOpenCL
        Boost::headers
        Boost::serialization
        PkgConfig::Cairo
    PRIVATE
        ${SHIBOKEN_LIB}
        ${PYSIDE_LIB}
        Qt::Core
        Qt::Concurrent
        Qt::Network
        # Python3::Python, not Python3::Module: on macOS, Module brings
        # "-undefined dynamic_lookup", which the executables inherit, so a missing
        # library becomes a crash at run time instead of a link error.
        Python3::Python
        ${XDG_LIBS}
        # LibraryBinary.cpp and glad use dlopen/dlsym:
        # libdl is separate in glibc < 2.34
        ${CMAKE_DL_LIBS}
)

if(APPLE)
    # Engine/GPURenderMetal.h (openfx::HostSupportMetal, macOS only)
    target_link_libraries(NatronEngine PUBLIC HostSupportMetal)
    target_compile_definitions(NatronEngine PUBLIC NATRON_HAVE_METAL)
endif()
if(TARGET HostSupportCUDA)
    # CUDA renders (GPURenderCUDA.cpp): Linux and Windows; NATRON_HAVE_CUDA is public, for the tests
    target_link_libraries(NatronEngine PUBLIC HostSupportCUDA)
    target_compile_definitions(NatronEngine PUBLIC NATRON_HAVE_CUDA)
endif()

if(WIN32)
    #System library is required on windows to map network share names from drive letters
    target_link_libraries(NatronEngine PRIVATE mpr)
endif()
if(APPLE)
    # Global/ProcInfo.cpp uses CoreFoundation; the OpenGL framework is glad's (and HostSupport's CGL backend's)
    target_link_libraries(NatronEngine PRIVATE "-framework CoreFoundation" "-framework OpenGL")
endif()

target_include_directories(NatronEngine
    PUBLIC
        ../Global/glad$<IF:$<CONFIG:Debug>,Deb,Rel>/include
    PRIVATE
        ${PYSIDE_INCLUDE_DIRS}/QtCore
        .
        ..
        ../Global
        ${X11_INCLUDE_DIR}
)
target_include_directories(NatronEngine SYSTEM PRIVATE ../libs/SequenceParsing)
# bundled third-party code (see NATRON_THIRD_PARTY_NO_WARNINGS)
set_property(SOURCE ../libs/SequenceParsing/SequenceParsing.cpp
    APPEND PROPERTY COMPILE_OPTIONS ${NATRON_THIRD_PARTY_NO_WARNINGS})
target_compile_definitions(NatronEngine
    PUBLIC
        # Engine/GPURenderOpenCL.h (openfx::HostSupportOpenCL)
        NATRON_HAVE_OPENCL
    PRIVATE
        QT_NO_KEYWORDS
)
