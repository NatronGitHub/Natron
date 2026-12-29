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

#ifndef Engine_PyPlugExport_h
#define Engine_PyPlugExport_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <set>

#include <QtCore/QString>
#include <QtCore/QStringList>

#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

/**
 * @brief Where Export as PyPlug writes a PyPlug, and the version of it that the export keeps.
 *
 * Exporting over the PyPlug file of another version would replace that version: the nodes of projects that keep it
 * (a node made from the Group saved in the project) would then call the new version's callbacks, which are found by
 * the module name of the file. The export then writes the new version to its own file next to it instead
 * (PyPlugExport::versionedModuleName()), with its own Ext file, a copy of the old version's in which the callback and
 * expression names that name the old module are renamed. Natron 2.5 also loads two such files side by side, each
 * with its own Ext file (the file that Natron 2.6 writes may use functions that only Natron 2.6 has).
 **/
struct PyPlugExportTarget
{
    QString filePath; // the PyPlug file to write: <directory>/<moduleName>.py
    QString moduleName; // its base name, which also names its Ext file, <moduleName>Ext.py
    QString previousFilePath; // the PyPlug file of another version that is kept, next to filePath (empty: none)
    QString previousModuleName; // its base name

    /**
     * @brief The target of an export of version `version` of the PyPlug pluginID labelled label (a script-friendly
     * name) in dirPath. fromFilePath is the PyPlug file that the exported Group was made from, if known (with or
     * without .py), and fromVersion the version of the PyPlug it was made from (0: none).
     *
     * The PyPlug files of dirPath that hold pluginID are the .py files of dirPath whose plug-in ID (registered, else
     * read) is pluginID, the first of each version in this order: fromFilePath, the registered ones, <label>.py, the
     * file of the versioned name, then the others by name. If one of them holds `version`
     * (fromFilePath first), it is the target, replaced in place. Otherwise the one that holds fromVersion, else the
     * highest version below `version`, else the lowest above it, is kept, and the target is the versioned name.
     * Without such a file, the target is <label>.py, as before (a file of another plug-in there is replaced after
     * the dialog's question). Throws std::runtime_error if a file has the versioned name but isn't the file of this
     * version: the file of another plug-in, or of another version of this one (a file renamed or edited by hand).
     **/
    static PyPlugExportTarget get(const QString& dirPath,
                                  const QString& pluginID,
                                  const QString& label,
                                  int version,
                                  const QString& fromFilePath,
                                  int fromVersion);
};

/**
 * @brief What exportGroupToPyPlugFile() did, besides writing the PyPlug file.
 **/
struct PyPlugExportReport
{
    QString extCopiedFrom, extCopiedTo; // the Ext file copied for the new version (empty: none)
    QString extKept; // the Ext file of the new version, which existed and was kept (empty: none)
    QStringList renamed; // each name renamed in a file, once: "<file>: <old>.<name> -> <new>.<name>"
};

/**
 * @brief Writes version `version` of the PyPlug of group to target (see PyPlugExportTarget), as Export as PyPlug does,
 * and, when target keeps a previous version, the Ext file of the new version, a copy of the previous version's Ext
 * file (unless it exists), in which, as in the PyPlug file, <previous module>.<name> and <previous module>Ext.<name>
 * become <module>.<name> and <module>Ext.<name> inside string constants, for each function name defined at module
 * level in the previous PyPlug or Ext file. Throws std::exception if the PyPlug can't be exported (e.g. a placeholder
 * node), if the Ext file to copy isn't UTF-8, or if a file can't be read or written; nothing is written then.
 **/
PyPlugExportReport exportGroupToPyPlugFile(NodeCollection* group,
                                           const PyPlugExportTarget& target,
                                           const QString& pluginID,
                                           const QString& pluginLabel,
                                           const QString& pluginDescription,
                                           const QString& pluginIconPath,
                                           const QString& pluginGrouping,
                                           int version);

namespace PyPlugExport {
/// The base name of the file of version `version` of the PyPlug labelled label, next to the file of another version
QString versionedModuleName(const QString& label, int version);

/// The names of the functions defined at module level in the Python source (def or async def at column 0)
std::set<QString> moduleLevelFunctions(const QString& source);

/// source, where, inside its string constants only, <oldModule>.<name> and <oldModule>Ext.<name> become
/// <newModule>.<name> and <newModule>Ext.<name> for each name of names, as whole identifiers. Each renamed name is
/// inserted into renamed: "<oldModule>.<name> -> <newModule>.<name>" (or the Ext names).
QString renameModuleInStrings(const QString& source,
                              const QString& oldModule,
                              const QString& newModule,
                              const std::set<QString>& names,
                              std::set<QString>* renamed);

/// The version of the PyPlug file filePath: that of the plug-in registered from it, or the integer that its
/// getVersion() returns (1 without getVersion()); 0 if it doesn't exist, -1 if it can't be read
int fileVersion(const QString& filePath);

/// The plug-in ID of the PyPlug file filePath: that of the plug-in registered from it, or the string that its
/// getPluginID() returns; empty if it doesn't exist or it can't be read
QString filePluginID(const QString& filePath);
} // namespace PyPlugExport

NATRON_NAMESPACE_EXIT

#endif // Engine_PyPlugExport_h
