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

set(NatronRenderer_SOURCES NatronRenderer_main.cpp)
if(WIN32)
    # the icon, the version and the application manifest (NatronManifest.rc: long paths, #2039)
    list(APPEND NatronRenderer_SOURCES ../Natron.rc)
endif()
add_executable(NatronRenderer ${NatronRenderer_SOURCES})
natron_set_main_thread_stack_size(NatronRenderer)
natron_add_cpu_check(NatronRenderer)
target_link_libraries(NatronRenderer
    PRIVATE
        NatronEngine
        NatronGuiRecorder
        Qt::Core
        Qt::Concurrent
        Qt::Network
        Python3::Python
)
target_include_directories(NatronRenderer
    PRIVATE
        ..
        ../Engine
        ../Global
)

install(TARGETS NatronRenderer DESTINATION "${NATRON_INSTALL_BINDIR}")

# natron_convert_project.py, installed in Plugins/ (App/CMakeLists.txt), also in the build tree:
# ../Plugins is on the Python path of NatronRenderer and natron-python (Global/PythonUtils.cpp). So the
# tests import it from there, not from the installed location.
configure_file(../tools/natron_convert_project.py
    "${CMAKE_CURRENT_BINARY_DIR}/../Plugins/natron_convert_project.py" COPYONLY)
