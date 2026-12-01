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

set(NatronPython_SOURCES
    python_main.cpp
    ../Global/FStreamsSupport.cpp
    ../Global/PythonUtils.cpp
    ../Global/ProcInfo.cpp
    ../Global/StrUtils.cpp 
)
if(WIN32)
    # the application manifest: long paths (#2039)
    list(APPEND NatronPython_SOURCES ../NatronManifest.rc)
endif()
add_executable(NatronPython ${NatronPython_SOURCES})
natron_set_main_thread_stack_size(NatronPython)
set_target_properties(NatronPython PROPERTIES OUTPUT_NAME "natron-python")
target_link_libraries(NatronPython
    PRIVATE
        Python3::Python
)
target_include_directories(NatronPython
    PRIVATE
        ..
        ../Global
)
if(APPLE)
    find_library(COREFOUNDATION_LIBRARY CoreFoundation)
    target_link_libraries(NatronPython PRIVATE ${COREFOUNDATION_LIBRARY})
endif()
install(TARGETS NatronPython DESTINATION "${NATRON_INSTALL_BINDIR}")
