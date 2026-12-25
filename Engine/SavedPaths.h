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

#ifndef Engine_SavedPaths_h
#define Engine_SavedPaths_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <map>
#include <string>
#include <vector>

#include "Engine/EngineFwd.h"

// The paths that a project file (.ntp, or the Python script of the project) saves, so that a project whose files are
// all in [Project] has no absolute path: the paths that Natron finds again when it loads the project are saved
// without the folders of the computer that saved it. projectPathsToSave() is defined in ProjectSerialization.cpp, the
// PyPlug functions in NodeSerialization.cpp.

NATRON_NAMESPACE_ENTER

/**
 * @brief The project paths of project that a project file saved in the folder projectFolder (empty: the folder of the
 * project) saves: not [Project], the folder of the file, which the load sets; not [OCIO] when it is the folder of this
 * session's OCIO config, which the load sets to its own (a built-in config, or none, has no folder: [OCIO] is then the
 * project's own and is saved). A value in the folder of the file is saved as [Project]/...; a value through [Project]
 * that names another folder from the folder of the file (a copy saved elsewhere) by the folder it names now; any other
 * value as it is (a folder outside the project, which the user chose), see filePathToSave().
 **/
std::list<std::vector<std::string> > projectPathsToSave(const Project& project, const std::string& projectFolder);

/**
 * @brief The project paths through which a project file saved in the folder projectFolder writes the values of the file
 * parameters (savedPathFolders()): [Project] is the folder of the file, which the load sets, also for a copy saved
 * elsewhere (App.saveProjectCopy()).
 **/
struct SavedPathFolders
{
    // the folder of the file, empty for the folder of the project
    std::string projectFolder;
    // the project paths of the project, as the values of the parameters use them now
    std::map<std::string, std::string> projectPaths;
    // those that the load of the file has: [Project] = the folder of the file, and the others as the file saves them
    std::map<std::string, std::string> savedProjectPaths;
    // the folders of savedProjectPaths, without trailing separators: not [OCIO], which follows the OCIO config of each
    // session, nor a project path through it, nor one that has no folder (unset, or through an unset project path)
    std::map<std::string, std::string> folders;
};

/**
 * @brief The SavedPathFolders of project for a file saved in projectFolder (empty: the folder of the project).
 **/
SavedPathFolders savedPathFolders(const Project& project, const std::string& projectFolder);

/**
 * @brief The value that a project file saves for a file parameter whose value is value: the file it names, in the folder
 * of a project path (folders.folders), through the project path of the longest folder, e.g. [Project]/shots/a.exr; a
 * file in no such folder by its path. A value through a project path that names the same file from the file's folder
 * (savedProjectPaths) as it does now (projectPaths) is saved as it is, as is a relative path or a URI.
 **/
std::string filePathToSave(const SavedPathFolders& folders, const std::string& value);

/**
 * @brief The OpenColorIO configuration parameter of project as a project file saved in the folder projectFolder (empty:
 * the folder of the project) saves it (Project::getOcioConfigToSave()): the parameter, a copy of it with the value to
 * save, or none if the file saves no configuration.
 **/
KnobIPtr ocioConfigKnobToSave(const Project& project, const std::string& projectFolder);

/**
 * @brief The PythonModule that a project saves for the script modulePath of a PyPlug: its file name when this Natron
 * finds the same script from it (NodeCollectionSerialization::findPyPlugScript()), its path otherwise.
 **/
std::string pyPlugModuleToSave(const std::string& modulePath);

/**
 * @brief The icon that a project saves for a PyPlug converted to a Group (pyPlugID, version: the PyPlug's): its file
 * name when it is the icon of the installed PyPlug, its path otherwise; pyPlugIconToLoad() gives the path back.
 **/
std::string pyPlugIconToSave(const std::string& pyPlugID, int version, const std::string& iconFilePath);
std::string pyPlugIconToLoad(const std::string& pyPlugID, int version, const std::string& savedIcon);

NATRON_NAMESPACE_EXIT

#endif // Engine_SavedPaths_h
