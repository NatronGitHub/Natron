/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

#ifndef NATRON_GLOBAL_SOFTWAREOPENGL_H
#define NATRON_GLOBAL_SOFTWAREOPENGL_H

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>
#include <QtCore/QString>
#include <QtCore/QtGlobal>

#include "../Global/Macros.h"

NATRON_NAMESPACE_ENTER

// On Windows, the software OpenGL renderer that comes with Natron is Mesa's opengl32.dll, which the user copies from
// bin\mesa to bin, next to Natron.exe and NatronRenderer.exe, whose loads of opengl32.dll then get it rather than the
// system's. Mesa's WGL driver picks its Gallium driver when the first OpenGL context is made: GALLIUM_DRIVER if it is
// set, else d3d12 and zink (OpenGL on the graphics card, through Direct3D 12 or Vulkan) where the build has them, as
// MSYS2's has, and llvmpipe, the CPU renderer, only when they fail. The point of the software renderer is to run
// without the graphics card's driver, so set GALLIUM_DRIVER=llvmpipe when bin has an opengl32.dll, unless the user
// set GALLIUM_DRIVER (to d3d12, for instance). Call it first in main, before the first OpenGL context, when Mesa picks
// its driver (Natron.exe imports opengl32.dll, so Mesa may be loaded already); programs that Natron starts inherit the
// variable. Returns whether it set GALLIUM_DRIVER.
inline bool
preferMesaSoftwareRenderer(const QString& executableDir)
{
    if ( qEnvironmentVariableIsSet("GALLIUM_DRIVER") ) {
        return false;
    }
    if ( !QFileInfo( QDir(executableDir).filePath( QLatin1String("opengl32.dll") ) ).isFile() ) {
        return false; // the system's opengl32.dll
    }

    return qputenv("GALLIUM_DRIVER", "llvmpipe");
}

NATRON_NAMESPACE_EXIT

#endif // NATRON_GLOBAL_SOFTWAREOPENGL_H
