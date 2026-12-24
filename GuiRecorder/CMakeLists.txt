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

# The NatronGuiRecorder library and Python module (GuiRecorder.h): the GUI data that the GUI part of a Python
# project records. It depends on the Engine only, never on the Gui: NatronRenderer links it as Natron does.

set(NatronGuiRecorder_HEADERS GuiRecorder.h)
set(NatronGuiRecorder_SOURCES GuiRecorder.cpp)

set(PYGUIRECORDER_OUT ${CMAKE_CURRENT_BINARY_DIR}/Qt${QT_VERSION_MAJOR})
set(PYGUIRECORDER_INCLUDE_DIRS . .. ../Engine ../Global ../libs/OpenFX/include)
list(APPEND PYGUIRECORDER_INCLUDE_DIRS ${PYSIDE_INCLUDE_DIRS} ${PYSIDE_INCLUDE_DIRS}/QtCore)
list(APPEND PYGUIRECORDER_INCLUDE_DIRS ${QTCORE_INCLUDE_DIRS} ${Python3_INCLUDE_DIRS} ${Boost_INCLUDE_DIRS})
list(TRANSFORM PYGUIRECORDER_INCLUDE_DIRS PREPEND "-I" OUTPUT_VARIABLE PYGUIRECORDER_INCS)
set(PYGUIRECORDER_HEADER PySide${PYSIDE_VERSION_MAJOR}_GuiRecorder_Python.h)

set(shiboken_args
    "${NATRON_SHIBOKEN_STD}" "--enable-parent-ctor-heuristic" "--use-isnull-as-nb_nonzero"
    "--avoid-protected-hack" "--enable-pyside-extensions"
    ${PYGUIRECORDER_INCS} ${SHIBOKEN_QT_FRAMEWORK_ARGS}
    "-T../Engine" "-T${PYSIDE_TYPESYSTEMS}" "--output-directory=${PYGUIRECORDER_OUT}"
    "${PYGUIRECORDER_HEADER}" "typesystem_guiRecorder.xml")

execute_process(COMMAND ${Python3_EXECUTABLE} ../tools/utils/sourceList.py typesystem_guiRecorder.xml ${PYGUIRECORDER_OUT}
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
    OUTPUT_VARIABLE PyGuiRecorder_SOURCES)
set_property(SOURCE ${PyGuiRecorder_SOURCES} PROPERTY SKIP_AUTOGEN ON)
set_property(SOURCE ${PyGuiRecorder_SOURCES} APPEND PROPERTY COMPILE_OPTIONS ${NATRON_BINDINGS_NO_WARNINGS})
add_custom_command(OUTPUT ${PyGuiRecorder_SOURCES}
    COMMAND $<TARGET_FILE:${SHIBOKEN_EXE}> ${shiboken_args}
    COMMAND ${Python3_EXECUTABLE} ../tools/utils/sourceCleanup.py typesystem_guiRecorder.xml ${PYGUIRECORDER_OUT}
    DEPENDS ${SHIBOKEN_EXE} ${PYGUIRECORDER_HEADER} Pyside_GuiRecorder_Python.h ../Global/ShibokenClangCompat.h NatronEngine
        ${NatronGuiRecorder_HEADERS} ../tools/utils/sourceCleanup.py typesystem_guiRecorder.xml
    WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR})

add_library(NatronGuiRecorder STATIC ${NatronGuiRecorder_HEADERS} ${NatronGuiRecorder_SOURCES} ${PyGuiRecorder_SOURCES})
target_link_libraries(NatronGuiRecorder
    PUBLIC
        NatronEngine
    PRIVATE
        ${SHIBOKEN_LIB}
        ${PYSIDE_LIB}
        Qt::Core
        Python3::Python # not Python3::Module, see Engine/CMakeLists.txt
)
target_include_directories(NatronGuiRecorder
    PUBLIC
        .
    PRIVATE
        ${PYSIDE_INCLUDE_DIRS}/QtCore
        ..
        ../Engine
        ../Global
        ${CMAKE_BINARY_DIR}/Engine/Qt${QT_VERSION_MAJOR}/NatronEngine
)
# Engine/KnobSerialization.h includes SequenceParsing.h, as for the Gui
target_include_directories(NatronGuiRecorder SYSTEM PRIVATE ../libs/SequenceParsing)
target_compile_definitions(NatronGuiRecorder
    PRIVATE
        QT_NO_KEYWORDS
)
