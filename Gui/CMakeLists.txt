# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2023 The Natron developers
# (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

file(GLOB NatronEngine_HEADERS CONFIGURE_DEPENDS ../Engine/*.h)
file(GLOB NatronGui_HEADERS CONFIGURE_DEPENDS *.h)
file(GLOB NatronGui_SOURCES CONFIGURE_DEPENDS *.cpp)

set(PYGUI_OUT ${CMAKE_CURRENT_BINARY_DIR}/Qt${QT_VERSION_MAJOR})
set(PYGUI_INCLUDE_DIRS . .. ../Engine ../Global ../libs/OpenFX/include)
list(APPEND PYGUI_INCLUDE_DIRS ${PYSIDE_INCLUDE_DIRS} ${PYSIDE_INCLUDE_DIRS}/QtCore
    ${PYSIDE_INCLUDE_DIRS}/QtGui ${PYSIDE_INCLUDE_DIRS}/QtWidgets)
list(APPEND PYGUI_INCLUDE_DIRS ${QTCORE_INCLUDE_DIRS} ${QTGUI_INCLUDE_DIRS}
    ${QTWIDGETS_INCLUDE_DIRS} ${Python3_INCLUDE_DIRS} ${Boost_INCLUDE_DIRS})
list(TRANSFORM PYGUI_INCLUDE_DIRS PREPEND "-I" OUTPUT_VARIABLE PYGUI_INCS)
set(PYGUI_HEADER PySide${PYSIDE_VERSION_MAJOR}_Gui_Python.h)

if(NATRON_QT6)
    set(QT_OPENGLWIDGETS Qt::OpenGLWidgets)
endif()

set(shiboken_args
    "${NATRON_SHIBOKEN_STD}" "--enable-parent-ctor-heuristic" "--use-isnull-as-nb_nonzero"
    "--avoid-protected-hack" "--enable-pyside-extensions"
    ${PYGUI_INCS} ${SHIBOKEN_QT_FRAMEWORK_ARGS}
    "-T../Engine" "-T${PYSIDE_TYPESYSTEMS}" "--output-directory=${PYGUI_OUT}"
    "${PYGUI_HEADER}" "typesystem_natronGui.xml")

execute_process(COMMAND ${Python3_EXECUTABLE} ../tools/utils/sourceList.py typesystem_natronGui.xml ${PYGUI_OUT}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE PyGui_SOURCES)
set_property(SOURCE ${PyGui_SOURCES} PROPERTY SKIP_AUTOGEN ON)
set_property(SOURCE ${PyGui_SOURCES} APPEND PROPERTY COMPILE_OPTIONS ${NATRON_BINDINGS_NO_WARNINGS})
add_custom_command(OUTPUT ${PyGui_SOURCES}
    COMMAND $<TARGET_FILE:${SHIBOKEN_EXE}> ${shiboken_args}
    COMMAND ${Python3_EXECUTABLE} ../tools/utils/sourceCleanup.py typesystem_natronGui.xml ${PYGUI_OUT}
    DEPENDS ${SHIBOKEN_EXE} ${PYGUI_HEADER} ../Global/ShibokenClangCompat.h NatronEngine ${NatronGui_HEADERS} ../tools/utils/sourceCleanup.py typesystem_natronGui.xml
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

if(APPLE)
    list(APPEND NatronGui_SOURCES QtMac.mm TaskBarMac.mm)
endif()

list(APPEND NatronGui_SOURCES
    ${NatronGui_SOURCES}
    ${PyGui_SOURCES}
    GuiResources.qrc
)
add_library(NatronGui STATIC ${NatronGui_HEADERS} ${NatronGui_SOURCES})
target_link_libraries(NatronGui
    PUBLIC
        ${SHIBOKEN_LIB}
        ${PYSIDE_LIB}
        Qt::Core
        Qt::Concurrent
        Qt::Network
        Qt::Gui
        Qt::Widgets
        ${QT_OPENGLWIDGETS}
        Python3::Python # not Python3::Module, see Engine/CMakeLists.txt
        NatronEngine
    PRIVATE
        qhttpserver
)
if(APPLE)
    # QtMac.mm and TaskBarMac.mm use AppKit
    target_link_libraries(NatronGui PRIVATE "-framework AppKit")
endif()
if(NATRON_USE_OPENMP)
    # for the OpenMP version shown in the About window
    target_link_libraries(NatronGui PRIVATE OpenMP::OpenMP_CXX)
endif()
target_include_directories(NatronGui
    PRIVATE
        ${PYSIDE_INCLUDE_DIRS}/QtCore
        ${PYSIDE_INCLUDE_DIRS}/QtGui
        ${PYSIDE_INCLUDE_DIRS}/QtWidgets
        .
        ..
        ../Engine
        ../Global
        ${CMAKE_BINARY_DIR}/Engine/Qt${QT_VERSION_MAJOR}/NatronEngine
)
target_include_directories(NatronGui SYSTEM PRIVATE ../libs/SequenceParsing ../libs/qhttpserver/src)
target_compile_definitions(NatronGui
    PRIVATE
        QT_NO_KEYWORDS
)
