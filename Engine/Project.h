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

#ifndef NATRON_ENGINE_PROJECT_H
#define NATRON_ENGINE_PROJECT_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>

#include <map>
#include <optional>
#include <string>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QDateTime>
#include <QObject>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Global/GlobalDefines.h"

#include "Engine/AfterQuitProcessingI.h"
#include "Engine/Knob.h"
#include "Engine/Format.h"
#include "Engine/TimeLine.h"
#include "Engine/NodeGroup.h"
#include "Engine/ViewIdx.h"
#include "Engine/EngineFwd.h"


// Script names of project parameters that the code refers to by name
#define kProjectParamFrameRange "frameRange"
#define kProjectParamSoftwareVersion "softwareVersion"
#define kProjectParamLastAuthor "lastAuthor"
#define kProjectParamLastSaveDate "lastSaveDate"

NATRON_NAMESPACE_ENTER

struct ProjectPrivate;

/**
 * @brief A node of a project whose plug-in has a newer major installed than the node's, which the node keeps (#2951):
 * e.g. Transform 1, CornerPin 1 or the Tracker of Natron 2.5, a PyPlug node that keeps the older version that the
 * project saved (#2950), or the decoder (encoder) of a Read (Write) node. See Project::getNodesWithNewerMajors().
 **/
struct NewerMajorNode
{
    std::string name; // the fully qualified name of the node (the Read or Write node, for its decoder or encoder)
    std::string pluginID;
    int major = -1; // the node's
    int newestMajor = -1; // the newest installed major of pluginID
};

class Project
    : public KnobHolder
    , public NodeCollection
    , public AfterQuitProcessingI
    , public std::enable_shared_from_this<Project>
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON

    struct MakeSharedEnabler;

    // constructors should be privatized in any class that derives from std::enable_shared_from_this<>
    Project(const AppInstancePtr& appInstance);

public:
    static ProjectPtr create(const AppInstancePtr& appInstance);

    virtual ~Project();

    //these are per project thread-local data
    struct ProjectTLSData
    {
        std::vector<std::string> viewNames;
    };

    typedef std::shared_ptr<ProjectTLSData> ProjectDataTLSPtr;

    /**
     * @brief Loads the project with the given path and name corresponding to a file on disk.
     * A node whose plug-in is missing or unsupported on this machine (not installed, or it needs OpenGL and no
     * renderer is usable) is loaded as a placeholder (see PlaceholderNode). Then, as missingPluginsAction says, or as
     * AppInstance::chooseMissingPluginsAction() answers if it is none, the load fails with the list of these nodes
     * (and the project is reset), deletes them, or keeps the placeholders (#2134).
     **/
    bool loadProject(const QString & path, const QString & name, bool isUntitledAutosave = false, bool attemptToLoadAutosave = true,
                     const std::optional<MissingPluginsActionEnum>& missingPluginsAction = std::nullopt);

    /**
     * @brief Loads autoSaveName, the auto-save of a project in path, as loadProject() does when the user
     * chooses to use the auto-save of the project (in GUI mode): the project gets the name and the format
     * of the project that was auto-saved.
     **/
    bool restoreAutoSave(const QString & path, const QString & autoSaveName);


    /**
     * @brief Saves the project with the given path and name corresponding to a file on disk.
     * @param autoSave If true then it will save the project in a temporary file instead (see autoSave()).
     * @param format The format of the file, which becomes the format of the project if the save succeeds.
     * eProjectFileFormatNone: getFileFormatForSave().
     * @returns The actual filepath of the file saved
     **/
    bool saveProject(const QString & path, const QString & name, QString* newFilePath, ProjectFileFormatEnum format = eProjectFileFormatNone);


    /**
     * @brief Saves the project. A save other than the background auto-save waits for a running save to finish.
     * @param errorMessage If not null, set to the reason of the failure.
     * @param format See saveProject(). Ignored for auto-saves, which are always binary. It becomes the format
     * of the project only for a save that updates the project properties.
     * @param onlyIfModified Do nothing, and return false, if the project has no change since its last save, tested once
     * no other save runs.
     * @returns false if the project could not be saved.
     **/
    bool saveProject_imp(const QString & path, const QString & name, bool autoSave, bool updateProjectProperties, QString* newFilePath = 0, QString* errorMessage = 0,
                         ProjectFileFormatEnum format = eProjectFileFormatNone, bool onlyIfModified = false);

    /**
     * @brief True while the project is being saved (also by the background auto-save), or a save waits to start.
     * The main thread processes events while a save waits (see saveProject_imp()): the project must not be closed then.
     **/
    bool isSaveInProgress() const WARN_UNUSED_RETURN;

    /**
     * @brief Tests only: while set, every save (of any project) calls hook after rotating the backups, before the
     * new file replaces the project file. If it returns false, the file is not replaced, as if that failed: the
     * save puts the backups back, and tries 3 times before it fails. An empty hook removes it.
     **/
    static void setSaveCommitHookForTesting(const std::function<bool()>& hook);

    /**
     * @brief Same as saveProject except that it will save the project in a temporary file
     * so it doesn't overwrite the project.
     **/
    void autoSave();


    /**
     * @brief Same as autoSave() but the auto-save is run in a separate thread instead.
     **/
    void triggerAutoSave();

    /**
     * @brief Calls kOfxActionSyncPrivateData on all the OpenFX nodes of the project, as before a
     * save. Main thread only: the autosave calls it before it serializes the project in another
     * thread, where the nodes can't be synced.
     **/
    void syncOpenFXPrivateData();

    /**
     * @brief Returns the path to where the auto save files are stored on disk.
     **/
    static QString autoSavesDir() WARN_UNUSED_RETURN;


    /**
     * @brief Finds the auto-save of a project: <name>.binautosave (2.6) or <name>.autosave (2.5 and earlier).
     * If both exist, returns the most recent one, and the other one in otherAutoSaves.
     * Unless includeOlderThanProject is true, an auto-save older than the project file is ignored: it was
     * left by a crash before the project was saved again, e.g. by Natron 2.5, which ignores the binary
     * auto-saves. It is not offered, and not removed here; but, as any auto-save of the project, removeLastAutosave()
     * removes it at the first save or auto-save of the project in this session (unless --no-dialogs or --test, see canRemoveAutoSave()).
     **/
    bool findAutoSaveForProject(const QString& projectPath, const QString& projectName, QString* autoSaveFileName,
                                bool includeOlderThanProject = false, QStringList* otherAutoSaves = 0);

    /**
     * @brief Returns true if the project is currently loading.
     **/
    bool isLoadingProject() const;

    /**
     * @brief Returns true while the script of a project saved in Python format runs (Project::loadPythonProjectInternal()):
     * that load doesn't set isLoadingProject().
     **/
    bool isRunningPythonProjectScript() const;

    /**
     * @brief While the script of a Python project runs: its createNode() made the PyPlug node of another version than
     * askedVersion, which is not installed (AppInstance::createNodeInternal()). The load lists it, as a .ntp load
     * lists the PyPlugs of another version (#2950).
     **/
    void notePyPlugVersionOfPythonProject(const NodePtr& node,
                                          int askedVersion);

    /**
     * @brief While the script of a Python project runs: it restored the cache ID and the knobs age of node, with the
     * digest of its saved values (Node::setCacheKeys()). The load sets them at its end, after the work that follows
     * the script (the decoders of the Reads, the encoders of the Writes, ...), which changes the ages, so that the
     * nodes whose values are the saved ones get the hashes they had when the project was saved, and all the IDs at
     * once (see Node::releaseCacheIDForPythonProject()) (#2004).
     **/
    void noteCacheKeysOfPythonProject(const NodePtr& node,
                                      const std::string& cacheID,
                                      U64 knobsAge,
                                      U64 valuesDigest);

    /**
     * @brief A digest of the values of the project parameters that the nodes read by expressions or links (the frame
     * range, the format, ...), as a Python project writes them: a node that reads one of them is not downstream of
     * anything, and its hash doesn't include them (see Node::getCacheKeysValuesDigest()). Main thread only.
     **/
    U64 getCacheKeysSettingsDigest() const;

    /**
     * @brief The digest of getCacheKeysSettingsDigest() that a project saved (App.setProjectSettingsDigest()): if the
     * project settings differ, the nodes that read them get new knobs ages, as a change of a setting gives them in a
     * session. While a Python project loads, at the end of the load, with the other keys
     * (noteCacheKeysOfPythonProject()); else at once. Main thread only (#2004).
     **/
    void setCacheKeysSettingsDigest(U64 settingsDigest);

    /// The active nodes (internal nodes included) with a parameter that reads a project parameter, by an expression or
    /// a link
    NodesList getNodesReadingKnobs() const;

    /**
     * @brief Whether a project saved by Natron 2.5 or earlier (or by an unknown version) is loading: the items and
     * nodes made during that load keep the render of Natron 2.5 (#2393, #2394, #2398, #2416, #2418).
     **/
    bool isLoadingProjectOlderThan26() const;

    /**
     * @brief While a project saved by Natron 2.5 or earlier under the blender OpenColorIO configuration loads
     * (isLoadingProjectOlderThan26(), and its saved [OCIO] project path is a blender folder or it has none): if *value,
     * the saved value of the colorspace parameter param ("node.param") of an OpenColorIO plug-in, is a role of the
     * blender configuration of Natron 2.5 that the configuration of the nodes gives another colorspace, replaces it by
     * the colorspace of that role in blender (Natron25OcioRoles), records the change for the report at the end of the
     * load, and returns true.
     **/
    bool restoreNatron25OcioColorSpace(const std::string& param, std::string* value);

    /**
     * @brief While a project loads: value is the colorspace that a colorspace parameter of an OpenColorIO plug-in of
     * node loaded (after restoreNatron25OcioColorSpace()). The plug-in replaces a name that the configuration of the
     * node doesn't have by its default colorspace (openfx-io's GenericOCIO::fixColorspaceAtTime()), which may be the
     * colorspace of a new node: the note at the end of the load (ProjectPrivate::hasOcioNodes()) reads these names.
     **/
    void noteLoadedOcioColorSpace(const NodePtr& node, const std::string& value);

    /**
     * @brief While a project loads: the plug-in of one of its nodes changed knob values in its create instance action
     * (OfxEffectInstance::createOfxImageEffectInstance(), #2705), after the node got its saved values and its saved
     * age. As for the changes made once the inputs are restored (ProjectPrivate::restoreFromSerialization()), the nodes
     * whose render or metadata knobs changed get a new age, hence a new hash, so that no image cached for the saved
     * values is used; the nodes whose saved knobs changed are listed when the load has finished, and the project is
     * marked as modified.
     **/
    void notifyValuesChangedByCreateInstance(const KnobHolder::ValueChanges& changes);

    /**
     * @brief The nodes of the project, also in its Groups, whose plug-in (OpenFX, built-in or PyPlug) has a newer major
     * installed (activated and not deprecated) than the node's, in the order of the nodes, and the decoders (encoders)
     * of its Read (Write) nodes. Not the nodes inside a PyPlug, which are the PyPlug's: the PyPlug node itself is
     * listed.
     **/
    std::list<NewerMajorNode> getNodesWithNewerMajors() const;

    /**
     * @brief The report of a project load on the versions of its plug-ins, which the GUI shows (#2951), one node per
     * line: the nodes of getNodesWithNewerMajors(), then those of pyPlugVersions (the PyPlug nodes whose saved version
     * is not the installed one, see NodesRestoreStatus) that the first lines don't name: not installed, an older
     * version installed, or updated to the installed version in a project saved by Natron 2.5. A PyPlug node whose
     * version changed at load (updated, or another version than its Python project asked for) gets its PyPlug line,
     * not a newer-major line. Named as Find finds them, with their plug-in (Engine/ProjectLoadReport.h). Empty if none.
     **/
    QStringList getPluginVersionsReport(const std::list<PyPlugVersionNode>& pyPlugVersions) const;

    /**
     * @brief The color channels of an alpha-only image that a node gets, or renders, as RGB or RGBA
     * (Image::convertToFormat()): black, or the alpha as in Natron 2.5 and earlier, in a project saved by them (the
     * "Natron 2.5 Alpha to Color" project setting). A one-channel plane that isn't alpha-only (depth.Z) has its value
     * in every channel with both (ImagePlaneDesc::isAlphaOnly()). The live value: render code reads it from its render
     * args (EffectInstance::getAlphaToColorOfRender()).
     **/
    AlphaToColorEnum getAlphaToColor() const;

    bool isLoadingProjectInternal() const;

    /**
     * @brief True while the script of a Python project or of a PyPlug runs (KeepKeysOfNonAnimatingKnobs_RAII): the
     * knobs that don't animate keep the keyframes that it sets (Knob<T>::setValueAtTime()), which the caller then drops
     * with KnobI::dropKeyFramesIfNotAnimating(), keeping the first one by time, as an .ntp load does. The scripts and
     * the plug-ins see these keyframes until the script ends.
     **/
    bool keepsKeysOfNonAnimatingKnobs() const;

    /**
     * @brief The same for the knobs that have no holder (e.g. the brush options of the Roto items), which can't find
     * their project: true while any project's window is open.
     **/
    static bool anyProjectKeepsKeysOfNonAnimatingKnobs();

    /**
     * @brief KnobI::dropKeyFramesIfNotAnimating() on every knob of the nodes: their own and user knobs, those of the
     * decoder or encoder of a Read or a Write, and those of their Roto items.
     **/
    static void dropKeyFramesOfNonAnimatingKnobs(const NodesList& nodes);

    /**
     * @brief The same for all the nodes of the project, in groups and PyPlugs too, and for the project's knobs.
     **/
    void dropKeyFramesOfNonAnimatingKnobs();

    class KeepKeysOfNonAnimatingKnobs_RAII
    {
    public:
        explicit KeepKeysOfNonAnimatingKnobs_RAII(const ProjectPtr& project);
        ~KeepKeysOfNonAnimatingKnobs_RAII();
        KeepKeysOfNonAnimatingKnobs_RAII(const KeepKeysOfNonAnimatingKnobs_RAII&) = delete;
        KeepKeysOfNonAnimatingKnobs_RAII& operator=(const KeepKeysOfNonAnimatingKnobs_RAII&) = delete;

    private:
        ProjectPtr _project;
    };

    QString getProjectFilename() const WARN_UNUSED_RETURN;

    QString getLastAutoSaveFilePath() const;

    bool hasEverAutoSaved() const;

    QString getProjectPath() const WARN_UNUSED_RETURN;

    bool hasProjectBeenSavedByUser() const WARN_UNUSED_RETURN;

    /**
     * @brief The format of the file of this project: the format of the file it was loaded from, or the
     * one chosen when it was last saved by the user. eProjectFileFormatNone for a new project.
     * Restoring an auto-save (always binary) restores the format of the original project.
     **/
    ProjectFileFormatEnum getFileFormat() const WARN_UNUSED_RETURN;

    /**
     * @brief The format used by the next save: getFileFormat(), or the "Save projects as binary by
     * default" preference for a project that has no format yet.
     **/
    ProjectFileFormatEnum getFileFormatForSave() const WARN_UNUSED_RETURN;

    /**
     * @brief The format of a save to fileName: format, unless it is eProjectFileFormatNone; then a .py file is
     * eProjectFileFormatPython, a .ntp file has the format of the project if it is text or binary, else the
     * "Save projects as binary by default" preference, and another name getFileFormatForSave().
     **/
    ProjectFileFormatEnum getFileFormatForSave(const QString& fileName, ProjectFileFormatEnum format) const WARN_UNUSED_RETURN;

    /**
     * @brief Sets the format of the next saves, e.g. the one chosen in the "Save As..." dialog.
     **/
    void setFileFormat(ProjectFileFormatEnum format);

    /// Whether the loaded project file has GUI data (false for a new project or a background save).
    /// It describes the loaded file, saving doesn't change it. See App.projectFileHasGuiData() in App.rst.
    bool fileHasGuiData() const WARN_UNUSED_RETURN;

    /// Called when a node sets its position, size or colour (see Node::setPosition()), or a Viewer is created:
    /// while a Python project runs, its file has GUI data.
    void onGuiDataSet();

    /**
     * @brief Applies the GUI data of the project that a Python project recorded (NatronGuiRecorder): the GUI
     * restores them as from a .ntp file (AppInstance::loadProjectGui()); without a GUI, the project keeps them, to
     * save them with it, as those of a .ntp file. Once per project (see hasGuiDataFromCode()).
     **/
    void loadGuiData(const std::shared_ptr<ProjectGuiSerialization>& obj);

    /// whether loadGuiData() was called since the project was loaded or reset (it can't be called again)
    bool hasGuiDataFromCode() const WARN_UNUSED_RETURN;

    /// Whether something in the project file was not loaded, so that saving would lose it (set before
    /// afterProjectLoad; warnings don't set it). See App.projectLoadedWithErrors() in App.rst.
    bool fileLoadedWithErrors() const WARN_UNUSED_RETURN;

    /**
     * @brief Detects the format of a project file from its first bytes: an XML file starts with "<?xml"
     * (after an optional UTF-8 byte order mark and white space), a binary project with the signature of
     * PortableBinaryOArchive. Returns eProjectFileFormatNone if it is neither.
     **/
    static ProjectFileFormatEnum detectFileFormat(const char* data, std::size_t size) WARN_UNUSED_RETURN;
    static ProjectFileFormatEnum detectFileFormat(const QString& filePath) WARN_UNUSED_RETURN;

    /**
     * @brief Whether filePath is a project saved as a Python script (eProjectFileFormatPython): its first or
     * second line is NATRON_PROJECT_PYTHON_MAGIC. loadProject() loads such a file by running it if its name has the
     * .py extension, and refuses it otherwise.
     **/
    static bool isPythonProjectFile(const QString& filePath) WARN_UNUSED_RETURN;

    /**
     * @brief Whether filePath, chosen by the user (command line, macOS file-open event, drop), is opened as a project:
     * a .ntp file, or a .py file that isPythonProjectFile(). Suffixes are compared case-insensitively, as on
     * the file systems of macOS and Windows; other .py files are Python scripts (hasPythonFileExtension()).
     **/
    static bool isProjectFile(const QString& filePath) WARN_UNUSED_RETURN;

    /**
     * @brief The user name written in the project's author fields: the first of candidates that is neither null nor
     * empty (the account name, then the environment variables that name the user), else lastResort. The account name
     * is null when the user ID has no entry in the password database (a container run with a numeric --user).
     **/
    static std::string chooseUserName(const std::vector<const char*>& candidates, const std::string& lastResort) WARN_UNUSED_RETURN;

    // Whether the suffix of filePath is NATRON_PYTHON_FILE_EXT (resp. NATRON_PROJECT_FILE_EXT), case-insensitively
    static bool hasPythonFileExtension(const QString& filePath) WARN_UNUSED_RETURN;
    static bool hasProjectFileExtension(const QString& filePath) WARN_UNUSED_RETURN;

    /**
     * @brief The file written by a save in eProjectFileFormatPython: the project settings, then the nodes
     * (with the Viewers), written by the PyPlug exporter (NodeCollection::exportGroupToPython()).
     * It is defined in NodeGroup.cpp, with that exporter. The values of the file parameters go through the project
     * paths of a script saved in the folder projectFolder (empty: the folder of the project), see filePathToSave().
     **/
    QString exportToPython(const std::string& projectFolder = std::string()) WARN_UNUSED_RETURN;

    /**
     * @brief If fileName is the name of an auto-save, ending with .ntp.autosave (text, by Natron 2.5 and earlier)
     * or .ntp.binautosave (binary, by Natron 2.6 and later), possibly followed by a time hash for an untitled
     * project (".<digits>"), returns the position of ".ntp" and sets suffixSize to the size of the auto-save suffix
     * after it. Returns -1 otherwise, e.g. for the temporary file of a save (<auto-save name>.XXXXXX, see QSaveFile).
     * Natron 2.5 only looks for ".ntp.autosave", so it never offers to restore a binary auto-save, which it can't load. Its Project::clearAutoSavesDir() (when the user declines to restore one of its
     * own untitled auto-saves, and Cache > Clear all caches) still removes the untitled ones in the Autosaves directory.
     * The auto-save of a Python project (eProjectFileFormatPython) is <name>.py.binautosave: the position of ".py"
     * is returned. projectNameSize, if not null, is set to the size of the name of the project file (with its extension).
     **/
    static int findAutoSaveSuffix(const QString& fileName, int* suffixSize = 0, int* projectNameSize = 0) WARN_UNUSED_RETURN;

    bool isSaveUpToDate() const WARN_UNUSED_RETURN;

    //QDateTime getProjectAgeSinceLastSave() const WARN_UNUSED_RETURN ;

    //QDateTime getProjectAgeSinceLastAutosave() const WARN_UNUSED_RETURN;

    void getProjectDefaultFormat(Format *f) const;

    bool getProjectFormatAtIndex(int index, Format* f) const;

    void getProjectFormatEntries(std::vector<ChoiceOption>* formatStrings, int* currentValue) const;

    bool getFormatNameFromRect(const RectI& rect, double par, std::string* name) const;

    void getAdditionalFormats(std::list<Format> *formats) const;

    void setupProjectForStereo();

    void createProjectViews(const std::vector<std::string>& views);

    const std::vector<std::string>& getProjectViewNames() const;

    int getProjectViewsCount() const;

    bool isGPURenderingEnabledInProject() const;

    std::vector<std::string> getProjectDefaultLayerNames() const;
    std::list<ImagePlaneDesc> getProjectDefaultLayers() const;

    /**
     * @brief Tests only: the number of times getProjectDefaultLayers() decoded the "Default Layers" parameter
     * since the last call; resets it to 0.
     **/
    unsigned int takeDefaultLayersDecodeCountForTesting() const;

    void addProjectDefaultLayer(const ImagePlaneDesc& comps);

    /**
     * @brief Add frmt to the project formats. If the project format is still to be auto-set
     * (empty project, see the "Auto-set project format" preference), it is set to frmt.
     * If mayChangeFormat is false (e.g. during a render), the project format is only auto-set
     * if it is already equal to frmt, so that it never changes while a render is running (#1294).
     **/
    void setOrAddProjectFormat(const Format & frmt, bool skipAdd = false, bool mayChangeFormat = true);

    /**
     * @brief Called on the main thread when the metadata of a Reader is computed: if the project
     * format is still to be auto-set and the Reader could decode its file, set the project format
     * from the Reader's format (if they are equal, just disable the auto-set), before any render starts (#1294).
     * If a sequence render (Writer or playback) is running, this is postponed until it finishes.
     **/
    void autoSetProjectFormatFromReader(const NodePtr& reader);

private:
    /// true if a sequence render (other than the one of ignoredEngine) is running; connects to their renderFinished signal
    bool isSequenceRenderRunning(const QObject* ignoredEngine);

    /// auto-set the project format from the first pending Reader, once no sequence render is running
    void applyPendingAutoSetProjectFormat(const QObject* ignoredEngine);

    /// set (or add) the project format from the Reader's output format
    void setProjectFormatFromReader(const NodePtr& reader);

    /// check the pending Readers again in 100 ms (at most one check is scheduled at a time)
    void scheduleAutoSetProjectFormatRetry();

public:

    bool isAutoSetProjectFormatEnabled() const;

    void setAutoSetProjectFormatEnabled(bool enabled);

    bool isAutoPreviewEnabled() const;

    void toggleAutoPreview();

    TimeLinePtr getTimeLine() const WARN_UNUSED_RETURN;

    int currentFrame() const WARN_UNUSED_RETURN;


    /**
     * @brief Returns true if the project is considered as irrelevant and shouldn't be autosaved anyway.
     * Such a graph is for example a simple Viewer.
     **/
    bool isGraphWorthLess() const;

    bool tryLock() const;

    void unlock() const;

    /**
     * @brief Sets the creation time and the cache ID tag that a project saved, the time in ms since the epoch, which
     * the hashes of the nodes, the keys of their cached images, include (App.setProjectCreationTime(), which a Python
     * project calls, as a .ntp load sets them, #2004; a tag of 0 for a script that gives none, as for a .ntp saved
     * before the tag). Gives every node a new knobs age, hence a new hash. Main thread only.
     **/
    void setProjectCreationTime(qint64 msecsSinceEpoch, quint32 cacheIDTag);

    /**
     * @brief The creation time of the project, in ms since the epoch, saved in the project file. The projects that a
     * process creates (or resets) get increasing creation times, also within one tick of the clock.
     **/
    qint64 getProjectCreationTime() const;

    /**
     * @brief A random number that the process which created (or reset) the project drew, saved in the project file
     * with the creation time: two processes that create a project in the same ms give them different tags.
     **/
    quint32 getCacheIDTag() const;

    /**
     * @brief The start of the cache IDs of the nodes of this project (see Node::getCacheID()), made from its creation
     * time and its cache ID tag, which are saved in the project file. The viewer cache and the disk cache keep their
     * entries across sessions, by cache ID: the cache IDs of two projects must differ, else a node of one removes the
     * entries of the node with the same name in the other one (#2173). Two loads of one project file (or of its
     * copies) share it by design.
     **/
    std::string getCacheIDPrefix() const;

    /// The start of the cache IDs of a project created at creationTime (ms since the epoch) with that cache ID tag
    static std::string cacheIDPrefix(qint64 creationTime, quint32 tag);

    /// True if the cache ID starts with getCacheIDPrefix(): this project gave it
    bool isCacheIDOfProject(const std::string& cacheID) const;

    /**
     * @brief The clock that the creation times are read from, in ms since the epoch (QDateTime by default). A test
     * sets one that stands still, as within one tick of the clock. Returns the previous clock.
     **/
    typedef qint64 (*CreationClock)();
    static CreationClock setCreationClockForTesting(CreationClock clock);

    /**
     * @brief The time that the environment variable SOURCE_DATE_EPOCH gives, in seconds since the epoch
     * (https://reproducible-builds.org/specs/source-date-epoch/): false if it is not set, or not a number of seconds.
     * While it is set, the same project saved twice, in two sessions, gives the same file: a new project is created at
     * that time (getProjectCreationTime()), a save gives it as the date of the save, saves a cache ID tag made from the
     * whole project as the file saves it instead of the random one of the session (getCacheIDTag(); the cache IDs of
     * the nodes are saved with it), and saves, for each node changed in the session, a knobs age made from what the
     * file saves of the node instead of the age of the session, which is random (#3111). Two projects that differ
     * anywhere get different tags, so they never share cached images or cache IDs (#1124, #2173). A malformed value
     * is ignored, with a warning, once per process.
     **/
    static bool getSourceDateEpoch(qint64* secsSinceEpoch);


    /**
     * @brief Called exclusively by the Node class when it needs to retrieve the shared ptr
     * from the "this" pointer.
     **/
    ViewerColorSpaceEnum getDefaultColorSpaceForBitDepth(ImageBitDepthEnum bitdepth) const;


    /**
     * @brief Remove all the autosave files from the disk.
     **/
    static void clearAutoSavesDir();

    /**
     * @brief Removes the auto-saves of the folder dirPath, as clearAutoSavesDir() does for the auto-saves folder.
     **/
    static void clearAutoSaves(const QString& dirPath);

    void removeLastAutosave();

    /**
     * @brief Can removeLastAutosave() remove this auto-save file? Always, except with
     * --no-dialogs, where only the auto-saves this session wrote may be removed.
     **/
    bool canRemoveAutoSave(const QString& filePath) const;

    /// Did this project write this auto-save file during this session (--no-dialogs only)?
    bool wroteAutoSave(const QString& filePath) const;

    /// Did a project of this session write this auto-save file (--no-dialogs only)?
    static bool isAutoSaveOfThisSession(const QString& filePath);

private:
    void forgetAutoSave(const QString& filePath);

    /// --no-dialogs: do not auto-save if an auto-save of another session exists for this project
    void refreshAutoSaveDisabled();

public:

    /**
     * @brief Stops the pending auto-save and waits for the one in progress, if any, so that
     * no auto-save is written afterwards (e.g. before removeLastAutosave() when quitting).
     * While it waits, it processes the events except user input (the auto-save may need the main
     * thread), as saveProject_imp() does.
     **/
    void stopAutoSave();

    QString getLockAbsoluteFilePath() const;
    void createLockFile();
    void removeLockFile();
    /**
     * @brief Removes the lock file of the project if this process wrote it: when the project is closed, and when
     * the application that loaded it fails (an error exit of NatronRenderer, which closes no project).
     **/
    void removeOwnLockFile();
    bool getLockFileInfos(const QString& projectPath, const QString& projectName, QString* authorName, QString* lastSaveDate, QString* host, qint64* appPID) const;

    virtual bool isProject() const OVERRIDE
    {
        return true;
    }

    /**
     * @brief Returns the user environment variables for the project
     **/
    void getEnvironmentVariables(std::map<std::string, std::string>& env) const;

    /**
     * @brief Expands the project path variable of env that str starts with, as long as there is one (a variable's
     * value may start with another variable, up to NATRON_PROJECT_ENV_VAR_MAX_RECURSION times). "[Name]" alone is the
     * value of Name, "[Name]rest" is the value followed by rest; an unknown [Name] stays as it is. The second
     * function expands one variable and returns true if str started with it.
     **/
    static void expandVariable(const std::map<std::string, std::string>& env, std::string& str);
    static bool expandVariable(const std::string& varName, const std::string& varValue, std::string& str);

    /**
     * @brief Replaces the start of str by [Name], for the variable of env with the longest value that is str itself or
     * a folder that contains it, matched on whole folder names ('/' or '\'): with [Project] = /a/b, /a/b gives
     * [Project], /a/b/x gives [Project]/x, and /a/bc stays as it is. Values that start with a variable are not
     * expanded first. Symbolic links (the same rule on every system, with no special folder): a path in a folder as
     * written is matched as written, also through a link in the folder ([Shots]/latest/a.exr). A path in no folder as
     * written is matched once resolved: its first folder as written (from the root, the path itself last) that is one
     * of the folders, or in one, once the symbolic links of both are resolved (QFileInfo::canonicalFilePath(); for a
     * path that doesn't exist yet, its deepest existing folder followed by the rest), then the rest of the path as
     * written; that path gets the same match, the longest resolved folder that contains it. A folder that doesn't
     * exist, or a relative one, and a path with ".." (hasParentFolderName()) match only as written.
     **/
    static void findReplaceVariable(const std::map<std::string, std::string>& env, std::string& str);

    /**
     * @brief Makes the path str relative to the folder varValue, as [varName]...: the folder itself gives [varName],
     * a path in it [varName]/rest, and any other path [varName]/<relative path> (e.g. [varName]/../x). Symbolic links:
     * a path in the folder as written stays as written; else, if it is in the folder once resolved, as
     * findReplaceVariable() resolves it (never a path with ".."), the rest after the folder ([varName]/latest/a.exr
     * through the link latest stays so); else, on macOS and Linux, the relative path goes from the resolved folder
     * (after a link to a folder, ".." is the parent of its target; a folder that doesn't exist yet through its deepest
     * existing folder) to the path through the folder that both share as written, resolved, then the rest of the path
     * as written (a path with ".." first has its folders up to its last ".." resolved, or its ".." is read as text
     * when they don't exist); on Windows, which removes "name\.." as text, from the folder as written. str is
     * unchanged when varValue is empty or when there is no relative path (another drive or share on Windows).
     **/
    static void makeRelativeToVariable(const std::string& varName, const std::string& varValue, std::string& str);
    static bool isRelative(const std::string& str);


    /**
     * @brief If str is relative it will canonicalize the path, i.e expand all variables and '.' and '..' that may
     * be. When returning from this function str will be an absolute path.
     * It internally uses expandVariable
     **/
    void canonicalizePath(std::string& str);

    /**
     * @brief The file that str names, as the user gave it: its project paths expanded and, if it is relative, after
     * the folder of [Project] (if the project has one), and nothing else, unlike canonicalizePath(): its symbolic
     * links are not resolved (a file opened through a link keeps the link's folder), and "." and ".." are left for
     * the system to resolve (removed as text, "link/.." would name another file than the system finds).
     **/
    void expandFilePath(std::string& str) const;

    /**
     * @brief "Make absolute": expandFilePath(), then cleaned ("." removed, '\' as '/' on Windows) unless it has ".."
     * (hasParentFolderName()), with its symbolic links not resolved, so that "Make relative" gives the path back
     * ([Project]/latest/a.exr through the link latest, not the folder it points to).
     **/
    void makeAbsolute(std::string& str) const;

    /**
     * @brief Whether path has a ".." folder name ('/' separators, and '\' on Windows). On macOS and Linux, after a
     * symbolic link to a folder, ".." is the parent of the link's target, so removing "name/.." as text
     * (QDir::cleanPath()) may name another file than the system finds: such a path is kept as it is written, on every
     * OS (Windows removes "name\.." as text itself, so it makes no difference there), as in 2.5.
     **/
    static bool hasParentFolderName(const std::string& path);

    /**
     * @brief Tries to find any variable that str could start with and simplify the given path with the longest
     * variable matching. It internally uses findReplaceVariable, with the folders of getProjectPathFolders(), and with
     * str expanded first (unless it uses an unset [Project]): [Project]/shots/a.exr is [Shots]/a.exr when [Shots] is
     * [Project]/shots. A str that no project path contains is left as it is, and so is one through a project path
     * whose folder is as long as the one found (the same folder: [Shots] = [Project] keeps [Shots]).
     **/
    void simplifyPath(std::string& str);

    /**
     * @brief The folders of the project paths, by name: each value expanded (a project path defined through another
     * one, such as [Shots] = [Project]/shots, is its folder), without those that use an unset [Project], which have
     * no folder (usesUnsetProjectPath())
     **/
    void getProjectPathFolders(std::map<std::string, std::string>& folders) const;

    /**
     * @brief Same as simplifyPath but will only try with the [Project] variable
     **/
    void makeRelativeToProject(std::string& str);

    /**
     * @brief Returns true if filePath starts with the [Project] path, directly or through another project path
     * (e.g. [Shots] = [Project]/shots), while [Project] has no value, which is the case until the project is
     * saved: the path would then be in the root folder of the file system. File parameters refuse such a path
     * (#1539); unsetProjectPathMessage() is the message to show.
     **/
    bool usesUnsetProjectPath(const std::string& filePath) const WARN_UNUSED_RETURN;
    static QString unsetProjectPathMessage(const std::string& filePath) WARN_UNUSED_RETURN;

    bool fixFilePath(const std::string& projectPathName, const std::string& newProjectPath,
                     std::string& filePath);


    void onOCIOConfigPathChanged(const std::string& path, bool blockevaluation);

    /**
     * @brief Makes the OpenColorIO configuration config, as the project saves it (Settings::resolveOcioConfig()), the
     * one that the plug-ins use (Settings::setCurrentOcioConfig()). Returns false, with the reason in *reason, if it
     * is not found, or if the OpenColorIO plug-ins of this process already use another configuration
     * (AppManager::isOCIOConfigUsedByPlugins()). If the OCIO environment variable was set when Natron started
     * (Settings::getOcioEnvAtStartup()), it is used instead of config, and this returns true.
     **/
    bool useOcioConfig(const std::string& config, QString* reason);

    /**
     * @brief The OpenColorIO configuration of a new project: the one of the preferences
     * (Settings::getOcioConfigForNewProjects()), if the plug-ins can use it, else the one they use. None (an empty
     * value, which the project doesn't save) if the OCIO environment variable at startup overrides it.
     **/
    void setOcioConfigOfNewProject();

    /**
     * @brief A loaded project uses its saved OpenColorIO configuration, before its nodes are made: called after its
     * parameters are restored (an .ntp file), or before the first node of its script (a Python project). A project
     * saved without one (by Natron 2.5 or earlier) gets the configuration of new projects. Once per load.
     **/
    void applyOcioConfigOfLoadedProject();

    /**
     * @brief The note that the last load gave about the OpenColorIO configuration of the project (it was saved with
     * another one than its nodes use), or an empty string.
     **/
    QString getOcioConfigNote() const;

    /**
     * @brief The OpenColorIO configuration that a project file saved in the folder fileFolder (empty: the project's
     * folder) saves (ocioConfigKnobToSave()), as the file parameters are saved (filePathToSave()): the project's, a
     * file in the folder of a project path through it (such as [Project]/...), and in a copy saved elsewhere
     * (App.saveProjectCopy()) a value through [Project] by the file it names now; or, when the project has none because
     * the OCIO environment variable at startup overrides it, that variable only if its file is in the folder of the
     * file, as [Project]/....
     * Empty: the file saves no configuration.
     **/
    std::string getOcioConfigToSave(const std::string& fileFolder = std::string()) const;
    KnobFilePtr getOcioConfigKnob() const;

    // a new project that has no node but Viewers and was never saved: it follows the OpenColorIO configuration of the
    // preferences
    bool isNewAndEmpty() const;


    static std::string escapeXML(const std::string &input);
    static std::string unescapeXML(const std::string &input);

    double getProjectFrameRate() const;

    KnobPathPtr getEnvVarKnob() const;
    // the project's callbacks; nameOnly (if not null): KnobString::isCallbackNameOnly()
    std::string getOnProjectLoadCB(bool* nameOnly = 0) const;
    std::string getOnProjectSaveCB(bool* nameOnly = 0) const;
    std::string getOnProjectCloseCB(bool* nameOnly = 0) const;
    std::string getOnNodeCreatedCB(bool* nameOnly = 0) const;
    std::string getOnNodeDeleteCB(bool* nameOnly = 0) const;

    bool isProjectClosing() const;

    bool isFrameRangeLocked() const;

    void getFrameRange(double* first, double* last) const;
    void setFrameRange(int first, int last);

    void unionFrameRangeWith(int first, int last);

    void recomputeFrameRangeFromReaders();

    void createViewer();

    void resetProject();


    /**
     * @brief Calls quitAnyProcessing for all nodes in the group and in each subgroup
     * This is called only when calling AppManager::abortAnyProcessing()
     * @returns True if a node is in the project and a watcher was installed, false otherwise
     **/
    bool quitAnyProcessingForAllNodes(AfterQuitProcessingI* receiver, const GenericWatcherCallerArgsPtr& args);

    void refreshOpenGLRenderingFlagOnNodes();

private:

    Project(const Project&) = delete;

    Project& operator=(const Project&) = delete;

    virtual void afterQuitProcessingCallback(const GenericWatcherCallerArgsPtr& args) OVERRIDE FINAL;

    /// Stops the processing of all the nodes and waits for it, without the Python GIL (#1575).
    void quitAnyProcessingForAllNodes_blocking();

public:

    struct TreeOutput
    {
        NodePtr node;
        std::list<std::pair<int, NodeWPtr> > outputs;
    };

    struct TreeInput
    {
        NodePtr node;
        std::vector<NodePtr> inputs;
    };

    struct NodesTree
    {
        TreeOutput output;
        std::list<TreeInput> inputs;
        NodesList inbetweenNodes;
    };

    static void extractTreesFromNodes(const NodesList& nodes, std::list<Project::NodesTree>& trees);

    void closeProject_blocking(bool aboutToQuit);

    /**
     * @brief Adds the format of formatSpec ("name widthxheight [pixel aspect ratio]") to the project formats.
     * Returns false if formatSpec is invalid; *error (if not null) then says why, with the expected form.
     **/
    bool addFormat(const std::string& formatSpec, std::string* error = nullptr);

    void setTimeLine(const TimeLinePtr& timeline);


    /**
     * @brief Resets the project state clearing all nodes and the project name.
     **/
    void reset(bool aboutToQuit, bool blocking);

public Q_SLOTS:

    void onQuitAnyProcessingWatcherTaskFinished(int taskID, const GenericWatcherCallerArgsPtr& args);

    void onAutoSaveTimerTriggered();

    void onAutoSaveFutureFinished();

    void onProjectFormatPopulated();

    void onSequenceRenderFinishedAutoSetProjectFormat();

    void onAutoSetProjectFormatRetry();

Q_SIGNALS:

    void mustCreateFormat();

    void formatChanged(Format);

    void frameRangeChanged(int, int);

    void autoPreviewChanged(bool);

    void projectNameChanged(QString name, bool modified);

    void knobsInitialized();

    void projectViewsChanged();

    // the project was reset to a new one (doResetEnd(): New Project, Close Project, or before a load), with the default
    // settings: the edits of the previous project's settings can't be undone any more (#2812)
    void projectReset();

private:

    /*Returns the index of the format*/
    int tryAddProjectFormat(const Format & f, bool* existed);

    void setProjectDefaultFormat(const Format & f);

    // After a failed load: the auto-save it used is not removed by this project (see removeLastAutosave())
    void forgetLoadedAutoSave();

    bool loadProjectImpl(const QString & path, const QString & name, bool isUntitledAutosave, bool attemptToLoadAutosave, bool isNamedAutoSave,
                         const std::optional<MissingPluginsActionEnum>& missingPluginsAction);
    NodesRestoreStatus loadProjectInternal(const QString & path, const QString & name, bool isAutoSave,
                                           bool isUntitledAutosave) WARN_UNUSED_RETURN;

    // Loads a project saved in eProjectFileFormatPython (see loadProjectImpl()): the PyPlug nodes that its script asked
    // for with a version that is not installed
    std::list<PyPlugVersionNode> loadPythonProjectInternal(const QString & path, const QString & name) WARN_UNUSED_RETURN;
    // the cache keys that the script of a Python project restored (noteCacheKeysOfPythonProject())
    void restoreCacheKeysOfPythonProject();

    // The end of both loads: takes the project lock (a lock file), unless an auto-save was loaded, and processes the
    // pending events, while an .ntp project still counts as loading (isLoadingProject()). The afterProjectLoad callback
    // (ProjectPrivate::runOnProjectLoadCallback()) runs after the load, in loadProjectImpl(), once the project no
    // longer counts as loading.
    void finishLoad(bool isAutoSave);

    QString saveProjectInternal(const QString & path, const QString & name, bool autosave, bool updateProjectProperties, QStringList* warnings,
                                ProjectFileFormatEnum format);



    // An error stopped the load (see fileLoadedWithErrors())
    void setFileLoadedWithErrors();

    void doResetEnd(bool aboutToQuit);

    /**
     * @brief Must be implemented to initialize any knob using the
     * KnobFactory.
     **/
    virtual void initializeKnobs() OVERRIDE FINAL;

    /**
     * @brief Used to bracket a series of call to onKnobValueChanged(...) in case many complex changes are done
     * at once. If not called, onKnobValueChanged() will call automatically bracket its call be a begin/end
     * but this can lead to worse performance. You can overload this to make all changes to params at once.
     **/
    virtual void beginKnobsValuesChanged(ValueChangedReasonEnum reason) OVERRIDE FINAL;

    /**
     * @brief Used to bracket a series of call to onKnobValueChanged(...) in case many complex changes are done
     * at once. If not called, onKnobValueChanged() will call automatically bracket its call be a begin/end
     * but this can lead to worse performance. You can overload this to make all changes to params at once.
     **/
    virtual void endKnobsValuesChanged(ValueChangedReasonEnum reason)  OVERRIDE FINAL;

    /**
     * @brief Called whenever a param changes. It calls the virtual
     * portion paramChangedByUser(...) and brackets the call by a begin/end if it was
     * not done already.
     **/
    virtual bool onKnobValueChanged(KnobI* k,
                                    ValueChangedReasonEnum reason,
                                    double time,
                                    ViewSpec view,
                                    bool originatedFromMainThread)  OVERRIDE FINAL;

    NodesRestoreStatus load(const ProjectSerialization & obj, const QString& name, const QString& path) WARN_UNUSED_RETURN;


    std::unique_ptr<ProjectPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_PROJECT_H
