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

#ifndef PROJECTPRIVATE_H
#define PROJECTPRIVATE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <optional>
#include <list>
#include <atomic>
#include <memory>
#include <set>
#include <stdexcept>
#include <string>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCoreApplication>
#include <QDateTime>
#include <QString>
#include <QFuture>
#include <QFutureWatcher>
#include <QMutex>
#include <QWaitCondition>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/Format.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobFactory.h"
#include "Engine/TLSHolder.h"
#include "Engine/EngineFwd.h"
#include "Engine/Project.h"
#include "Engine/GenericSchedulerThreadWatcher.h"
#include "Engine/Natron25OcioRoles.h"


NATRON_NAMESPACE_ENTER

// A project load failed because nodes have a missing or unsupported plug-in (see Project::loadProject()): the
// project is reset, and the message lists them. listShown: the user saw the list and cancelled the load (see
// AppInstance::chooseMissingPluginsAction()): no error dialog.
class MissingPluginsError
    : public std::runtime_error
{
public:
    MissingPluginsError(const std::string& what,
                        bool listShown)
        : std::runtime_error(what)
        , _listShown(listShown)
    {
    }

    bool isListShown() const
    {
        return _listShown;
    }

private:
    bool _listShown;
};

struct ProjectPrivate
{
    Q_DECLARE_TR_FUNCTIONS(Project)

public:
    Project* _publicInterface;
    // protects the state of the project file: lastAutoSaveFilePath, autoSavesWrittenBySession,
    // hasProjectBeenSavedByUser, fileFormat, fileHasGuiData, fileLoadedWithErrors, ageSinceLastSave, lastAutoSave and
    // projectCreationTime (not the nodes or the knobs); a short lock
    mutable QMutex projectLock;
    QString lastAutoSaveFilePath GUARDED_BY(projectLock); //< absolute file path of the last auto-save file
    std::set<QString> autoSavesWrittenBySession GUARDED_BY(projectLock); //< the auto-save files this session wrote (protected by projectLock)
    // --no-dialogs kept an existing auto-save of this project: do not overwrite it. Atomic: autoSave() reads it in the
    // auto-save thread
    std::atomic<bool> autoSaveDisabled{false};
    bool hasProjectBeenSavedByUser GUARDED_BY(projectLock); //< has this project ever been saved by the user?
    ProjectFileFormatEnum fileFormat GUARDED_BY(projectLock); //< see Project::getFileFormat(), protected by projectLock
    bool fileHasGuiData GUARDED_BY(projectLock) = false; //< see Project::fileHasGuiData(), protected by projectLock
    // While a Python project runs (see Project::onGuiDataSet()). Atomic: nodes set them without the projectLock
    std::atomic<bool> runningPythonProjectScript{false};
    // While a Python project runs, the PyPlug nodes that its script asked for with a version that is not installed,
    // with that version (Project::notePyPlugVersionOfPythonProject(), main thread)
    std::list<std::pair<NodeWPtr, int> > pythonProjectPyPlugVersions;
    // While a Python project runs, the cache IDs, the knobs ages and the digests of the values that its script restored
    // (Project::noteCacheKeysOfPythonProject(), main thread)
    struct NodeCacheKeys
    {
        NodeWPtr node;
        std::string cacheID;
        U64 knobsAge{0};
        U64 valuesDigest{0};
    };
    std::list<NodeCacheKeys> pythonProjectCacheKeys;
    // and the digest of the project settings that the nodes read (Project::setCacheKeysSettingsDigest()), if it did
    std::optional<U64> pythonProjectSettingsDigest;
    // > 0 while a script replays the keyframes of a project or a PyPlug (Project::keepsKeysOfNonAnimatingKnobs())
    std::atomic<int> keepingKeysOfNonAnimatingKnobs{0};
    std::atomic<bool> pythonProjectSetGuiData{false};
    // In background mode, the ProjectGui part of the loaded file (window layout, viewer settings...) without the
    // GUI data of the nodes, which they keep (Node::getGuiDataWithoutGui()) or, for the Viewers, their group
    // (NodeCollection::getViewersWithoutGuiData()): a save writes them back (see Project::saveProjectInternal()).
    // Null if the file had none. Main thread only (background mode has no auto-save): saves don't run
    // concurrently, nor during a load.
    std::shared_ptr<ProjectGuiSerialization> guiDataWithoutGui;
    // GUI data were given in code (Project::loadGuiData()) since the project was loaded or reset: once only. Main thread only
    bool guiDataLoadedFromCode = false;
    bool fileLoadedWithErrors GUARDED_BY(projectLock) = false; //< see Project::fileLoadedWithErrors(), protected by projectLock
    QDateTime ageSinceLastSave GUARDED_BY(projectLock); //< the last time the user saved
    QDateTime lastAutoSave GUARDED_BY(projectLock); //< the last time since autosave
    unsigned int changesCount GUARDED_BY(projectLock) = 0; //< the changes of the project (markModified())
    QDateTime projectCreationTime GUARDED_BY(projectLock); //< the project creation time, see newCreationTime()
    quint32 cacheIDTag; //< see Project::getCacheIDTag()
    std::list<Format> builtinFormats;
    std::list<Format> additionalFormats GUARDED_BY(formatMutex); //< added by the user
    // protects additionalFormats and autoSetProjectFormat (builtinFormats doesn't change once the project's
    // parameters are created); held while the format menu is read (formatKnob, whose lock comes after it)
    mutable QRecursiveMutex formatMutex;

    ///Project parameters (settings)
    KnobPathPtr envVars;
    KnobStringPtr projectName; //< name of the project, e.g: "Untitled.ntp"
    KnobStringPtr projectPath;  //< path of the project, e.g: /Users/Lala/Projects/
    KnobChoicePtr formatKnob; //< built from builtinFormats & additionalFormats
    KnobButtonPtr addFormatKnob;
    KnobPathPtr viewsList;
    KnobLayersPtr defaultLayersList;
    // the layers decoded from defaultLayersList by Project::getProjectDefaultLayers(), and the value they were decoded from
    mutable QMutex defaultLayersCacheMutex; //< protects defaultLayersCacheKey and defaultLayersCache
    mutable std::string defaultLayersCacheKey GUARDED_BY(defaultLayersCacheMutex);
    mutable std::list<ImagePlaneDesc> defaultLayersCache GUARDED_BY(defaultLayersCacheMutex);
    // tests only: the number of times getProjectDefaultLayers() decoded defaultLayersList, see
    // Project::takeDefaultLayersDecodeCountForTesting()
    mutable std::atomic<unsigned int> defaultLayersDecodeCount{0};
    KnobButtonPtr setupForStereoButton;
    KnobBoolPtr previewMode; //< auto or manual
    KnobChoicePtr colorSpace8u;
    KnobChoicePtr colorSpace16u;
    KnobChoicePtr colorSpace32f;
    KnobFilePtr ocioConfig; //< the OpenColorIO configuration of the project, as Settings::resolveOcioConfig() takes it
    KnobStringPtr ocioConfigOverride; //< the OCIO environment variable at startup, which overrides it (read-only)
    bool ocioConfigApplied = true; //< not while a project loads, until applyOcioConfigOfLoadedProject()
    bool ocioConfigSavedWithProject = true; //< the loaded project had its configuration
    bool ocioConfigMissingInNatron25Project = false; //< the loaded project without one was saved by Natron 2.5 or earlier
    bool ocioConfigWarnedOfNatron25Roles = false; //< reportNatron25OcioRoleChanges() showed its warning for the loaded project
    QString ocioConfigFailure; //< why the loaded project's configuration is not used (Project::useOcioConfig())
    QString ocioConfigNote; //< see Project::getOcioConfigNote()
    KnobDoublePtr frameRate;
    KnobChoicePtr gpuSupport;
    KnobBoolPtr natron25AlphaToColor; //< alpha-only images converted to color as Natron 2.5 did (getAlphaToColor())
    KnobIntPtr frameRange;
    KnobBoolPtr lockFrameRange;
    KnobStringPtr natronVersion;
    KnobStringPtr originalAuthorName, lastAuthorName;
    KnobStringPtr projectCreationDate;
    KnobStringPtr saveDate;
    KnobStringPtr onProjectLoadCB;
    KnobStringPtr onProjectSaveCB;
    KnobStringPtr onProjectCloseCB;
    KnobStringPtr onNodeCreated;
    KnobStringPtr onNodeDeleted;
    TimeLinePtr timeline; // global timeline
    bool autoSetProjectFormat GUARDED_BY(formatMutex);
    std::list<NodeWPtr> autoSetProjectFormatPendingReaders; // Readers whose format was not auto-set because a sequence render was running (#1294)
    bool autoSetProjectFormatRetryScheduled;
    mutable QMutex isLoadingProjectMutex; //< protects isLoadingProject and isLoadingProjectInternal
    bool isLoadingProject GUARDED_BY(isLoadingProjectMutex); //< true when the project is loading
    bool isLoadingProjectInternal GUARDED_BY(isLoadingProjectMutex); //< true when loading the internal project (not gui)
    // While the project loads: the nodes whose plug-in changed saved values in its create instance action, and those
    // whose saved animated values it tried to set (Project::notifyValuesChangedByCreateInstance(), #2705), in the order
    // of the changes. restoreFromSerialization() lists them with the changes of the "inputs restored" step. Main thread
    // only.
    std::vector<NodeWPtr> createInstanceChangedNodes;
    std::vector<NodeWPtr> createInstanceAnimatedNotSetNodes;
    // While a project saved by Natron 2.5 or earlier loads: whether it was saved under the blender configuration
    // (isSavedUnderBlenderOcioConfig()), the configuration of its nodes, read at the first colorspace parameter, and
    // the role names replaced by their blender colorspaces (Project::restoreNatron25OcioColorSpace()), which
    // restoreFromSerialization() reports. Main thread only.
    bool natron25SavedUnderBlender{false};
    std::unique_ptr<Natron25OcioRoles> natron25OcioRoles;
    struct Natron25OcioRoleChange
    {
        std::string param, role, colorspace;
        bool inConfig{false};
    };
    std::vector<Natron25OcioRoleChange> natron25OcioRoleChanges;
    // While a project loads: the colorspaces that the colorspace parameters of the OpenColorIO plug-ins loaded
    // (Project::noteLoadedOcioColorSpace()), which the note at the end of the load reads (hasOcioNodes()). Main thread
    // only.
    struct LoadedOcioColorSpace
    {
        NodeWPtr node;
        std::string value;
    };
    std::vector<LoadedOcioColorSpace> loadedOcioColorSpaces;
    // protects isSavingProject, savingProjectThread and waitingSaves (isSavingProjectCond)
    mutable QMutex isSavingProjectMutex;
    bool isSavingProject GUARDED_BY(isSavingProjectMutex); //< true when the project is saving
    QWaitCondition isSavingProjectCond; //< signaled when isSavingProject becomes false
    QThread* savingProjectThread GUARDED_BY(isSavingProjectMutex); //< the thread running the save while isSavingProject is true
    int waitingSaves GUARDED_BY(isSavingProjectMutex); //< number of saves waiting for the running one (protected by isSavingProjectMutex)
    std::atomic<unsigned int> resetCount; //< incremented by Project::reset(): a waiting save must not save another project
    std::shared_ptr<QTimer> autoSaveTimer;
    std::list<std::shared_ptr<QFutureWatcher<void> > > autoSaveFutures;
    mutable QMutex projectClosingMutex; //< protects projectClosing
    bool projectClosing GUARDED_BY(projectClosingMutex);
    bool resetting; // Project::reset() is running (main thread only)
    std::shared_ptr<TLSHolder<Project::ProjectTLSData> > tlsData;

    // only used on the main-thread
    struct RenderWatcher
    {
        NodeRenderWatcherPtr watcher;
        AfterQuitProcessingI* receiver;
    };

    std::list<RenderWatcher> renderWatchers;

    // The missingPluginsAction of the load in progress (see Project::loadProject()), main thread only
    std::optional<MissingPluginsActionEnum> missingPluginsAction;

    ProjectPrivate(Project* project);

    NodesRestoreStatus restoreFromSerialization(const ProjectSerialization & obj, const QString& name, const QString& path) WARN_UNUSED_RETURN;

    bool findFormat(int index, Format* format) const REQUIRES(formatMutex);
    bool findFormat(const std::string& formatSpec, Format* format) const;
    /**
     * @brief The index in the formats of the project format menu of the format of index savedIndex in that menu before
     * Natron 2.2, which added formats to the built-in ones; -1 if there is none
     **/
    int formatIndexFromBefore22(int savedIndex) const;
    /**
     * @brief Auto fills the project directory parameter given the project file path
     **/
    void autoSetProjectDirectory(const QString& path);

    std::string runOnProjectSaveCallback(const std::string& filename, bool autoSave);

    void runOnProjectCloseCallback();

    void runOnProjectLoadCallback();

    /**
     * @brief Shows "Natron 2.5 Alpha to Color" in the Project Settings panel if it is on, at the end of a load (#2792).
     **/
    void showNatron25AlphaToColorIfOn();

    /**
     * @brief Whether obj, a project saved by Natron 2.5 or earlier, was saved under the blender OpenColorIO
     * configuration: its [OCIO] project path, which these versions set to the folder of the configuration of the
     * session, is a blender folder, or it has none.
     **/
    bool isSavedUnderBlenderOcioConfig(const ProjectSerialization& obj) const;

    void reportNatron25OcioRoleChanges(const QString& projectName);

    // the start of a load: the OpenColorIO configuration is the one of the file, empty if it has none
    // (Project::applyOcioConfigOfLoadedProject())
    void beginOcioConfigLoad();
    // the project has its configuration (after a reset): its edits apply
    void endOcioConfigLoad();

    // the end of a load: the note about the OpenColorIO configuration (Project::getOcioConfigNote()), shown in a
    // warning
    void reportOcioConfigOfLoadedProject();
    QString ocioConfigNoteOfLoadedProject() const;

    // whether a node of the project (also in a Group) has an OpenColorIO parameter (see
    // OfxHost::getPluginContextAndDescribe())
    bool hasOcioNodes() const;

    /**
     * @brief Marks the project modified, unless it is already. The project is up to date when ageSinceLastSave and
     * lastAutoSave are equal (Project::isSaveUpToDate()), and all invalid QDateTimes are equal: lastAutoSave becomes
     * invalid, or the current time if ageSinceLastSave is invalid (e.g. a project that loaded modified). The change is
     * counted (changesCount) in any case: a save leaves the project modified if a change came after it started to
     * write the project (Project::saveProjectInternal()). Returns whether it was up to date. Takes projectLock.
     **/
    bool markModified();

    void setProjectFilename(const std::string& filename);
    std::string getProjectFilename() const;

    void setProjectPath(const std::string& path);
    std::string getProjectPath() const;
    // A creation time for a new (or reset) project: the time of the clock (Project::setCreationClockForTesting()), but later
    // than every creation time that this process gave before, so that two projects created within one clock tick
    // (about 15.6 ms on Windows) don't share their cache ID prefix (Project::getCacheIDPrefix()). Thread-safe.
    static qint64 newCreationTime();

    // The cache ID tag of the projects that this process creates (Project::getCacheIDTag()), drawn once
    static quint32 processCacheIDTag();

    static QString generateStringFromFormat(const Format & f)
    {
        QString formatStr;

        if (!f.getName().empty()) {
            formatStr.append( QString::fromUtf8( f.getName().c_str() ) );
            formatStr.append( QLatin1Char(' ') );
        }
        formatStr.append( QString::number( f.width() ) );
        formatStr.append( QLatin1Char('x') );
        formatStr.append( QString::number( f.height() ) );
        double par = f.getPixelAspectRatio();
        if (par != 1.) {
            formatStr.append( QLatin1Char(' ') );
            formatStr.append( QString::number( f.getPixelAspectRatio(), 'f', 2 ) );
        }

        return formatStr;
    }
};

NATRON_NAMESPACE_EXIT

#endif // PROJECTPRIVATE_H
