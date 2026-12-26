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

#ifndef Gui_RecentFiles_h
#define Gui_RecentFiles_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <QDir>
#include <QString>

NATRON_NAMESPACE_ENTER

// Whether two entries of the recent files are the same file, whatever the spelling of their paths: "dir//comp.ntp" and
// "dir/comp.ntp", or on Windows, whose file names ignore the case, "C:/Shots/a.ntp" and "c:/shots/a.ntp"
inline bool
isSameRecentFile(const QString& a,
                 const QString& b)
{
#ifdef __NATRON_WIN32__
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif

    return QString::compare(QDir::cleanPath(a), QDir::cleanPath(b), cs) == 0;
}

NATRON_NAMESPACE_EXIT

#endif // Gui_RecentFiles_h
