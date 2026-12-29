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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "ProjectSerialization.h"

#include <cassert>
#include <functional>
#include <map>
#include <sstream>
#include <stdexcept>
#include <vector>

#include <QtCore/QDebug>
#include <QtCore/QDir>
#include <QtCore/QFileInfo>

#include "Global/GitVersion.h"

#include "Engine/AppManager.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h" // createKnobCopy()
#include "Engine/NodeSerialization.h"
#include "Engine/PortableBinaryArchive.h"
#include "Engine/SavedPaths.h"
#include "Engine/Project.h"
#include "Engine/RotoLayer.h"
#include "Engine/TimeLine.h"

NATRON_NAMESPACE_ENTER

std::string
ProjectSerialization::gitBranch()
{
    return GIT_BRANCH;
}

std::string
ProjectSerialization::gitCommit()
{
    return GIT_COMMIT;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// folder without its trailing separators ("/" stays)
std::string
withoutTrailingSeparators(std::string folder)
{
    while ( (folder.size() > 1) && ( (folder[folder.size() - 1] == '/') || (folder[folder.size() - 1] == '\\') ) ) {
        folder.erase(folder.size() - 1);
    }

    return folder;
}

// path (not empty) as an absolute, clean path ("." and ".." resolved, "/" separators)
QString
absoluteCleanPath(const std::string& path)
{
    return QDir::cleanPath( QFileInfo( QString::fromUtf8( path.c_str() ) ).absoluteFilePath() );
}

// path (not empty) as an absolute path as written, with its ".." (QDir::absoluteFilePath() keeps them), "/" separators
// on Windows and no trailing separator: a path with ".." (Project::hasParentFolderName()), which removing "name/.." as
// text could make another one
QString
absolutePathAsWritten(const std::string& path)
{
    QString result = QDir::fromNativeSeparators( QString::fromUtf8( path.c_str() ) );

    if ( QDir::isRelativePath(result) ) {
        result = QDir::current().absoluteFilePath(result);
    }
    while ( ( result.size() > 1 ) && result.endsWith( QLatin1Char('/') ) ) {
        result.chop(1);
    }

    return result;
}

// whether the paths a and b (not empty) name the same file or folder: as written, "/a/./b", "/a/b/" and, from the
// folder /a, "b" are the same; on Windows, so are "C:\a" and "c:/a"; a path with ".." only the one written the same
// way; else, if both exist, the same with their symbolic links resolved (a folder reached through a link, and the
// working directory's form of it, which the system gives with its links resolved)
bool
isSamePath(const std::string& a,
           const std::string& b)
{
#ifdef __NATRON_WIN32__
    const Qt::CaseSensitivity cs = Qt::CaseInsensitive;
#else
    const Qt::CaseSensitivity cs = Qt::CaseSensitive;
#endif

    if ( Project::hasParentFolderName(a) || Project::hasParentFolderName(b) ) {
        // never through the system's reading of "..", which differs (Windows removes "name\.." as text)
        return absolutePathAsWritten(a).compare(absolutePathAsWritten(b), cs) == 0;
    }
    if (absoluteCleanPath(a).compare(absoluteCleanPath(b), cs) == 0) {
        return true;
    }
    const QString canonicalA = QFileInfo( QString::fromUtf8( a.c_str() ) ).canonicalFilePath();

    return !canonicalA.isEmpty() && (canonicalA == QFileInfo( QString::fromUtf8( b.c_str() ) ).canonicalFilePath());
}

// The project paths of project, as they are now and with [Project] = projectFolder, if not empty and another folder:
// a save in the project's folder, written in another way (a relative path, "/a/./proj", "C:\proj"), keeps [Project] as
// it is, so that a value through it names the same file in both
void
projectPathsOfFolder(const Project& project,
                     const std::string& projectFolder,
                     SavedPathFolders* paths)
{
    project.getEnvironmentVariables(paths->projectPaths);
    paths->savedProjectPaths = paths->projectPaths;
    const std::string current = paths->projectPaths[NATRON_PROJECT_ENV_VAR_NAME];
    if ( !projectFolder.empty() && ( current.empty() || !isSamePath(current, projectFolder) ) ) {
        // as ProjectPrivate::autoSetProjectDirectory() sets it
        paths->savedProjectPaths[NATRON_PROJECT_ENV_VAR_NAME] = withoutTrailingSeparators(projectFolder);
    }
    paths->projectFolder = projectFolder;
}

// The folder through whose project path name the values of the files in it are saved, absolute and clean (without
// "." or "..", with "/" separators and no trailing one), as a file dialog writes a file in it, or "" if none: the folder
// must be absolute, and not "/" ([Project] written as a relative path is made absolute: the load sets it to the folder of
// the file), and have no ".." (Project::hasParentFolderName(): a value matched against the clean folder would be saved
// through a folder that is another one for the system, so values in it are saved as typed, as in 2.5)
std::string
folderToSaveThrough(const std::string& name,
                    const std::string& folder)
{
    if ( folder.empty() || (folder[0] == '[') || Project::hasParentFolderName(folder) ||
         ( (name != NATRON_PROJECT_ENV_VAR_NAME) && !QFileInfo( QString::fromUtf8( folder.c_str() ) ).isAbsolute() ) ) {
        return std::string();
    }
    const std::string result = withoutTrailingSeparators( absoluteCleanPath(folder).toStdString() );

    return (result == "/") ? std::string() : result;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

std::list<std::vector<std::string> >
projectPathsToSave(const Project& project,
                   const std::string& projectFolder)
{
    const KnobPathPtr envVars = project.getEnvVarKnob();
    std::list<std::vector<std::string> > table;
    envVars->decodeFromKnobTableFormat(envVars->getValue(), &table);
    // a value through [Project] only: a project path is not written through another one
    SavedPathFolders paths;
    projectPathsOfFolder(project, projectFolder, &paths);
    const std::string folder = folderToSaveThrough(NATRON_PROJECT_ENV_VAR_NAME, paths.savedProjectPaths[NATRON_PROJECT_ENV_VAR_NAME]);
    if ( !folder.empty() ) {
        paths.folders[NATRON_PROJECT_ENV_VAR_NAME] = folder;
    }
    for (std::list<std::vector<std::string> >::iterator row = table.begin(); row != table.end(); ) {
        if ( row->empty() || ( (*row)[0] == NATRON_PROJECT_ENV_VAR_NAME ) ||
             ( ( (*row)[0] == NATRON_OCIO_ENV_VAR_NAME ) && ( (row->size() < 2) || ( (*row)[1] == appPTR->getOCIOConfigPath() ) ) ) ) {
            row = table.erase(row);
            continue;
        }
        if (row->size() >= 2) {
            (*row)[1] = filePathToSave(paths, (*row)[1]);
        }
        ++row;
    }

    return table;
}

SavedPathFolders
savedPathFolders(const Project& project,
                 const std::string& projectFolder)
{
    SavedPathFolders paths;

    projectPathsOfFolder(project, projectFolder, &paths);
    // the project paths that the load of the file has: those it saves, [Project] (its folder), [OCIO] (the session's)
    const std::list<std::vector<std::string> > saved = projectPathsToSave(project, projectFolder);
    for (std::list<std::vector<std::string> >::const_iterator row = saved.begin(); row != saved.end(); ++row) {
        if (row->size() >= 2) {
            paths.savedProjectPaths[(*row)[0]] = (*row)[1];
        }
    }
    // [OCIO] is not a folder of the file: a project path through it is left unexpanded below, and skipped
    std::map<std::string, std::string> withoutOCIO = paths.savedProjectPaths;
    withoutOCIO.erase(NATRON_OCIO_ENV_VAR_NAME);
    for (std::map<std::string, std::string>::const_iterator it = withoutOCIO.begin(); it != withoutOCIO.end(); ++it) {
        std::string folder = it->second;
        Project::expandVariable(withoutOCIO, folder);
        // [Shots] = /data/shots/ saves /data/shots/a.exr as [Shots]/a.exr, which a [Shots] without the separator finds too
        folder = folderToSaveThrough(it->first, folder);
        if ( !folder.empty() ) {
            paths.folders[it->first] = folder;
        }
    }

    return paths;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// path, the clean form of value, with the trailing separator that QDir::cleanPath() removed from it: a folder
// ([Shots] = "/p/shots/" is saved as "[Project]/shots/", or as "/p/shots/" in a copy saved elsewhere, and its values
// stay "[Shots]a.exr")
std::string
withTrailingSeparatorOf(const std::string& value,
                        std::string path)
{
    if ( value.empty() || path.empty() ) {
        return path;
    }
    const char last = value[value.size() - 1];
#ifdef __NATRON_WIN32__
    const bool endsWithSeparator = (last == '/') || (last == '\\');
#else
    const bool endsWithSeparator = (last == '/'); // a backslash is a character of file names
#endif
    if ( endsWithSeparator && (path[path.size() - 1] != '/') ) {
        path += '/';
    }

    return path;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

std::string
filePathToSave(const SavedPathFolders& folders,
               const std::string& value)
{
    if ( value.empty() ) {
        return value;
    }
    std::string file = value;
    if (value[0] == '[') {
        // a value through a project path: the file it names now, and the one it names from the folder of the file
        std::string fromSavedFile = value;
        Project::expandVariable(folders.projectPaths, file);
        Project::expandVariable(folders.savedProjectPaths, fromSavedFile);
        if ( file.empty() || (file[0] == '[') || fromSavedFile.empty() || (fromSavedFile[0] == '[') ||
             isSamePath(file, fromSavedFile) ) {
            // the same file (the file is saved in the project's folder, or the project path is not [Project] nor
            // through it), or a project path that has no value
            return value;
        }
        // e.g. [Project]/a.exr in a copy saved in another folder: the file it names now, by its absolute path; as
        // written if it has ".." (Project::hasParentFolderName(); QFileInfo::absoluteFilePath() would remove it too)
        if ( Project::hasParentFolderName(file) ) {
            return file;
        }
        file = absoluteCleanPath(file).toStdString();
        Project::findReplaceVariable(folders.folders, file);

        return withTrailingSeparatorOf(value, file);
    } else if ( QDir::isAbsolutePath( QString::fromUtf8( file.c_str() ) ) ) {
        // matched clean, as the folders are ("C:\shots\a.exr", "/p/./a.exr"), or through symbolic links
        // (Project::findReplaceVariable()), and saved as typed if it is in none, or if it has "..", which, after a
        // symbolic link, may name another file than the clean path (as in 2.5)
        if ( Project::hasParentFolderName(file) ) {
            return value;
        }
        std::string clean = absoluteCleanPath(file).toStdString();
        Project::findReplaceVariable(folders.folders, clean);

        return (clean[0] == '[') ? withTrailingSeparatorOf(value, clean) : value;
    }
    // a relative path or a URI is in no folder
    Project::findReplaceVariable(folders.folders, file);

    return file;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// the file paths of the knobs of knobs (and of the knobs of the groups and pages in it), as a project file saves them
void
setFilePathsToSave(const std::list<KnobSerializationBasePtr>& knobs,
                   const std::function<std::string(const std::string&)>& pathToSave)
{
    for (std::list<KnobSerializationBasePtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( KnobSerialization * isKnob = dynamic_cast<KnobSerialization * >( it->get() ) ) {
            isKnob->setFilePathsToSave(pathToSave);
        } else if ( GroupKnobSerialization * isGroup = dynamic_cast<GroupKnobSerialization * >( it->get() ) ) {
            setFilePathsToSave(isGroup->getChildren(), pathToSave);
        }
    }
}

void
setFilePathsToSave(const std::list<NodeSerializationPtr>& nodes,
                   const std::function<std::string(const std::string&)>& pathToSave)
{
    for (std::list<NodeSerializationPtr>::const_iterator node = nodes.begin(); node != nodes.end(); ++node) {
        const NodeSerialization::KnobValues& values = (*node)->getKnobsValues();
        for (NodeSerialization::KnobValues::const_iterator it = values.begin(); it != values.end(); ++it) {
            (*it)->setFilePathsToSave(pathToSave);
        }
        const std::list<GroupKnobSerializationPtr>& pages = (*node)->getUserPages();
        for (std::list<GroupKnobSerializationPtr>::const_iterator it = pages.begin(); it != pages.end(); ++it) {
            setFilePathsToSave( (*it)->getChildren(), pathToSave );
        }
        // a Group's nodes, the tracks of a multi-instance
        setFilePathsToSave( (*node)->getNodesCollection(), pathToSave );
    }
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

KnobIPtr
ocioConfigKnobToSave(const Project& project,
                     const std::string& projectFolder)
{
    const KnobFilePtr knob = project.getOcioConfigKnob();
    const std::string value = project.getOcioConfigToSave(projectFolder);
    if ( value.empty() ) {
        return KnobIPtr();
    }
    if ( value == knob->getValue() ) {
        return knob;
    }
    // a copy without a holder, as for the project paths (ProjectSerialization::initialize()); if it can't be made, the
    // configuration as it is
    KnobFilePtr copy = std::dynamic_pointer_cast<KnobFile>( createKnobCopy(knob) );
    assert(copy);
    if (!copy) {
        return knob->getValue().empty() ? KnobIPtr() : knob;
    }
    copy->setName( knob->getName() );
    copy->setLabel( knob->getLabel() );
    // the state that the file saves with the value (the parameter is read-only while the OCIO environment variable at
    // startup overrides it): as the parameter saves it, so that saving the project again gives the same file
    copy->setSecretByDefault( knob->getDefaultIsSecret() );
    copy->setSecret( knob->getIsSecret() );
    copy->setDefaultEnabled( 0, knob->isDefaultEnabled(0) );
    copy->setEnabled( 0, knob->isEnabled(0) );
    copy->setValue(value);

    return copy;
}

void
ProjectSerialization::initialize(const Project* project,
                                 bool withAutomaticPaths,
                                 const std::string& projectFolder)
{
    ///All the code in this function is MT-safe

    _nodes.initialize(*project);
    if (!withAutomaticPaths) {
        // a file of a parameter in the folder of a project path is saved through that project path, as [Project]/a.exr:
        // the project file has no path of this computer that the load finds again (#3097)
        const SavedPathFolders folders = savedPathFolders(*project, projectFolder);
        // (the serializations of the nodes are this save's own; those of the Viewers of a background session are the
        // loaded ones, shared by every save, which this changes nothing in: a Viewer has no file parameter)
        setFilePathsToSave( _nodes.getNodesSerialization(), [&folders](const std::string & value) {
            return filePathToSave(folders, value);
        } );
    }

    project->getAdditionalFormats(&_additionalFormats);

    std::vector<KnobIPtr> knobs = project->getKnobs_mt_safe();
    for (U32 i = 0; i < knobs.size(); ++i) {
        KnobGroup* isGroup = dynamic_cast<KnobGroup*>( knobs[i].get() );
        KnobPage* isPage = dynamic_cast<KnobPage*>( knobs[i].get() );
        KnobButton* isButton = dynamic_cast<KnobButton*>( knobs[i].get() );
        if ( !withAutomaticPaths && ( knobs[i] == project->getOcioConfigKnob() ) ) {
            // the configuration as the file saves it, which may be the OCIO environment variable at startup
            // (ocioConfigKnobToSave())
            const KnobIPtr knob = ocioConfigKnobToSave(*project, projectFolder);
            if (knob) {
                _projectKnobs.push_back( std::make_shared<KnobSerialization>(knob) );
            }
            continue;
        }
        if ( knobs[i]->getIsPersistent() &&
             !isGroup && !isPage && !isButton &&
             knobs[i]->hasModificationsForSerialization() ) {
            KnobIPtr knob = knobs[i];
            if ( !withAutomaticPaths && ( knob == project->getEnvVarKnob() ) ) {
                // the project paths without those that the load sets (projectPathsToSave())
                const KnobPathPtr envVars = project->getEnvVarKnob();
                const std::list<std::vector<std::string> > table = projectPathsToSave(*project, projectFolder);
                if ( table.empty() ) {
                    continue;
                }
                // a copy without a holder, whose value the serialization saves (see ValueSerialization::save()); if
                // it can't be made, the project paths as they are
                KnobPathPtr copy = std::dynamic_pointer_cast<KnobPath>( createKnobCopy(envVars) );
                assert(copy);
                if (copy) {
                    copy->setName( envVars->getName() );
                    copy->setLabel( envVars->getLabel() );
                    copy->setMultiPath(true);
                    copy->setValue( envVars->encodeToKnobTableFormat(table) );
                    knob = copy;
                }
            }
            KnobSerializationPtr newKnobSer = std::make_shared<KnobSerialization>(knob);
            _projectKnobs.push_back(newKnobSer);
        }
    }

    _timelineCurrent = project->currentFrame();

    _creationDate = project->getProjectCreationTime();
    _cacheIDTag = project->getCacheIDTag();

    qint64 sourceDateEpoch;
    if ( !withAutomaticPaths && Project::getSourceDateEpoch(&sourceDateEpoch) ) {
        setReproducibleCacheKeys( project->getCacheIDPrefix() );
    }
}

void
ProjectSerialization::setReproducibleCacheKeys(const std::string& sessionPrefix)
{
    // every node, in the groups too
    std::vector<NodeSerialization*> nodes;
    std::function<void(const std::list<NodeSerializationPtr>&)> addNodes = [&](const std::list<NodeSerializationPtr>& list) {
        for (const NodeSerializationPtr& node : list) {
            if (node) {
                nodes.push_back( node.get() );
                addNodes( node->getNodesCollection() );
            }
        }
    };
    addNodes( _nodes.getNodesSerialization() );

    // The tag: a digest of the project as the file saves it (its settings, its nodes, the file paths as saved, which
    // don't depend on its folder), without the knobs ages, the cache IDs' prefixes and the tag, which are the
    // session's: two projects that differ anywhere get different tags, so that their nodes have different hashes and
    // cache IDs (#1124, #2173)
    std::vector<U64> ages;
    std::vector<std::string> cacheIDs;
    ages.reserve( nodes.size() );
    cacheIDs.reserve( nodes.size() );
    for (NodeSerialization * node : nodes) {
        ages.push_back( node->getKnobsAge() );
        cacheIDs.push_back( node->getCacheID() );
        node->setKnobsAge(0);
        if ( cacheIDs.back().compare(0, sessionPrefix.size(), sessionPrefix) == 0 ) {
            node->setCacheID( cacheIDs.back().substr( sessionPrefix.size() ) );
        }
    }
    _cacheIDTag = 0;
    std::ostringstream ss;
    try {
        PortableBinaryOArchive oArchive(ss);
        oArchive << boost::serialization::make_nvp("Project", *this);
    } catch (const std::exception& e) {
        qDebug() << "ProjectSerialization::setReproducibleCacheKeys():" << e.what();
    }
    const U64 digest = digestOfArchiveBytes( ss.str() );
    _cacheIDTag = static_cast<unsigned int>( digest ^ (digest >> 32) );

    // the cache IDs that this project gave, with the saved tag (Project::isCacheIDOfProject() of the loaded project),
    // others as they are (another project's, kept by Node::initNodeScriptName() only if no node has it)
    const std::string savedPrefix = Project::cacheIDPrefix(_creationDate, _cacheIDTag);
    for (std::size_t i = 0; i < nodes.size(); ++i) {
        nodes[i]->setKnobsAge(ages[i]);
        if ( cacheIDs[i].compare(0, sessionPrefix.size(), sessionPrefix) == 0 ) {
            nodes[i]->setCacheID( savedPrefix + cacheIDs[i].substr( sessionPrefix.size() ) );
        }
    }
    // then the knobs ages of the nodes changed in the session, made from what the file saves of them, their cache
    // IDs included (NodeSerialization::setKnobsAgesFromContents())
    for (const NodeSerializationPtr& node : _nodes.getNodesSerialization()) {
        if (node) {
            node->setKnobsAgesFromContents();
        }
    }
}

NATRON_NAMESPACE_EXIT
