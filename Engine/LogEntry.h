/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#ifndef LOGENTRY_H
#define LOGENTRY_H


// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QString>
#include <QDateTime>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

class LogEntry
{
public:
    struct LogEntryColor {
        double r,g,b;
        bool colorSet;

        LogEntryColor()
        : r(0)
        , g(0)
        , b(0)
        , colorSet(false) {}
    };
    // A String identifying the context of the message, e.g: the name of a node or when loading a project, etc..
    QString context;

    QDateTime date; //!< The date at which the message was issued

    // The actual message
    QString message;

    // If true, the message is assumed to using html syntax
    bool isHtml;

    // Color identifying the entry
    LogEntryColor color;

    // Already printed: when it was written (AppManager::writeToErrorLog_mt_safe() in background mode, or by its
    // caller), or by a showErrorLog() that prints the log. showErrorLog() doesn't print it again
    bool printed = false;

};

NATRON_NAMESPACE_EXIT


#endif // LOGENTRY_H
