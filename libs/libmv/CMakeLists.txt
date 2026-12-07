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

# files.txt (written by mkfiles.sh) lists the bundled files: the sources that
# Natron compiles and the libmv headers they include.
file(STRINGS files.txt mv_FILES)
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS files.txt)
set(mv_SOURCES ${mv_FILES})
list(FILTER mv_SOURCES INCLUDE REGEX "\\.cc$")
set(mv_HEADERS ${mv_FILES})
list(FILTER mv_HEADERS INCLUDE REGEX "\\.h$")
add_library(mv STATIC ${mv_HEADERS} ${mv_SOURCES})
target_include_directories(mv SYSTEM PUBLIC .)
target_compile_options(mv PRIVATE ${NATRON_THIRD_PARTY_NO_WARNINGS})
target_link_libraries(mv PUBLIC Ceres::ceres)
set_target_properties(mv PROPERTIES POSITION_INDEPENDENT_CODE ON)
