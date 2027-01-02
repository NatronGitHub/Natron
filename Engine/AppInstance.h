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

#ifndef APPINSTANCE_H
#define APPINSTANCE_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <vector>
#include <list>
#include <map>
#include <memory> // owner_less
#include <string>
#include <utility>
#include <limits>
#include <optional>
#include <cstddef>              // for NULL

#include <QtGlobal>      // for Q_UNUSED
#include <QObject>  // for Q_OBJECT, Q_SIGNALS, Q_SLOTS
#include <QMutex>
#include <QByteArray>
#include <QString>
#include <QStringList>

#include "Global/GlobalDefines.h"
#include "Engine/RectD.h"
#include "Engine/TimeLineKeyFrames.h"
#include "Engine/EngineFwd.h"

NATRON_NAMESPACE_ENTER

struct AppInstancePrivate;

/**
 * @brief A Natron build as an update feed describes it (LATEST_VERSION.txt, LATEST_WEEKLY-<os>-<arch>.txt), or the
 * running build.
 * The file has "Tag: value" lines; '#' starts a comment and unknown tags are skipped, so that older Natrons read the
 * files with the Build date and Git commit lines too.
 **/
struct VersionFeed
{
    QString softwareVersion; // "2.6.0"
    int versionEncoded = 0; // NATRON_VERSION_ENCODE() of softwareVersion; 0 if not understood
    QString devStatus; // NATRON_DEVELOPMENT_STATUS: "Release", "RC", "Snapshot"...
    int buildNumber = 0; // the N of RC N, Beta N, Alpha N
    int buildDate = 0; // YYYYMMDD (UTC) of a snapshot or a release; 0 if unknown
    QString commit; // the Natron commit; empty if unknown

    bool isValid() const { return versionEncoded > 0; }

    // invalid if the file is not understood (another file version, a version that is not MAJOR.MINOR.REVISION, an
    // unknown status)
    static VersionFeed parse(const QByteArray& data);

    static VersionFeed runningBuild();

    // the platform of the weekly packages, and of their feed, as in their names: Linux-x86_64, Linux-aarch64,
    // macOS-arm64, macOS-x86_64, Windows-x86_64, Windows-arm64. os is Linux, macOS or Windows, cpu a
    // QSysInfo::buildCpuArchitecture() (x86_64, arm64). Empty if no weekly package is made for it.
    static QString weeklyPlatform(const QString& os, const QString& cpu);
    // the platform of the running build
    static QString weeklyPlatform();
    // the URL of the feed of the latest weekly build of platform (NATRON_WEEKLY_FEEDS_URL); empty if platform is
    // empty
    static QString weeklyFeedUrl(const QString& platform);

    // whether this build is an update of other: a later version, a later release status of the same version (Alpha,
    // Beta, RC, Release; a higher build number for the same status: 0 for a release), or a later snapshot; a release
    // is newer than a snapshot of its version made before it (or without a date)
    bool isNewerThan(const VersionFeed& other) const;
};


class FlagSetter
{
    bool* p;
    QMutex* lock; // the mutex that protects *p, held to set and to reset it (null: none)

public:

    FlagSetter(bool initialValue,
               bool* p);

    FlagSetter(bool initialValue,
               bool* p,
               QMutex* mutex);

    ~FlagSetter();
};

class FlagIncrementer
{
    int* p;
    QMutex* lock; // the mutex that protects *p, held to increment and to decrement it (null: none)

public:

    FlagIncrementer(int* p);

    FlagIncrementer(int* p,
                    QMutex* mutex);

    ~FlagIncrementer();
};


class AppInstance
    : public QObject
    , public std::enable_shared_from_this<AppInstance>
    , public TimeLineKeyFrames
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON

public:
    // TODO: enable_shared_from_this
    // constructors should be privatized in any class that derives from std::enable_shared_from_this<>

    AppInstance(int appID);

public:

    virtual ~AppInstance();

    virtual void aboutToQuit();
    virtual bool isBackground() const { return true; }


    struct RenderWork
    {
        OutputEffectInstance* writer;
        int firstFrame;
        int lastFrame;
        int frameStep;
        bool useRenderStats;
        bool isRestart;
        // the render scale (RenderScale::fromProxyScale()): 0 renders and writes full-size images to the writer's File,
        // another level writes to its Proxy File (kOfxImageEffectProxyParamName): the render fails if the writer has
        // none, or no Proxy Scale (renderScaleError() in OutputSchedulerThread.cpp), and the writer checks their values
        unsigned int mipMapLevel;

        RenderWork()
            : writer(0)
            , firstFrame(0)
            , lastFrame(0)
            , frameStep(0)
            , useRenderStats(false)
            , isRestart(false)
            , mipMapLevel(0)
        {
        }

        RenderWork(OutputEffectInstance* writer,
                   int firstFrame,
                   int lastFrame,
                   int frameStep,
                   bool useRenderStats)
            : writer(writer)
            , firstFrame(firstFrame)
            , lastFrame(lastFrame)
            , frameStep(frameStep)
            , useRenderStats(useRenderStats)
            , isRestart(false)
            , mipMapLevel(0)
        {
        }
    };

    void load(const CLArgs& cl, bool makeEmptyInstance);

protected:

    AppInstance(const AppInstance&) = delete;

    AppInstance& operator=(const AppInstance&) = delete;

    virtual void loadInternal(const CLArgs& cl, bool makeEmptyInstance);

    void executeCommandLinePythonCommands(const CLArgs& args);

public:

    int getAppID() const;

    void exportDocs(const QString path);

    /** @brief Create a new node  in the node graph.
    **/
    NodePtr createNode(CreateNodeArgs & args);

    /**
     * @brief Makes the Group node the PyPlug savedID of version savedVersion, whose script is savedModule (a path or
     * a file name, as a project saves it), with the nodes that it has: a project, a copy or a Python script saved them,
     * and the installed script doesn't make them (#2950). See the definition.
     **/
    void setSavedGroupPyPlug(const NodePtr& node,
                             const std::string& savedModule,
                             const std::string& savedID,
                             unsigned int savedVersion);

    NodePtr createReader(const std::string& filename,
                         CreateNodeArgs& args);


    NodePtr createWriter(const std::string& filename,
                         CreateNodeArgs& args,
                         int firstFrame = std::numeric_limits<int>::min(), int lastFrame = std::numeric_limits<int>::max());

    NodePtr getNodeByFullySpecifiedName(const std::string & name) const;

    ProjectPtr getProject() const;
    TimeLinePtr getTimeLine() const;

    /*true if the user is NOT scrubbing the timeline*/
    virtual bool shouldRefreshPreview() const
    {
        return false;
    }

    virtual void connectViewersToViewerCache()
    {
    }

    virtual void disconnectViewersFromViewerCache()
    {
    }

    virtual void errorDialog(const std::string & title, const std::string & message, bool useHtml) const;
    virtual void errorDialog(const std::string & title, const std::string & message, bool* stopAsking, bool useHtml) const;
    virtual void warningDialog(const std::string & title, const std::string & message, bool useHtml) const;
    virtual void warningDialog(const std::string & title, const std::string & message, bool* stopAsking, bool useHtml) const;
    virtual void informationDialog(const std::string & title, const std::string & message, bool useHtml) const;
    virtual void informationDialog(const std::string & title, const std::string & message, bool* stopAsking, bool useHtml) const;
    virtual Natron::StandardButtonEnum questionDialog(const std::string & title,
                                                      const std::string & message,
                                                      bool useHtml,
                                                      Natron::StandardButtons buttons =
                                                          Natron::StandardButtons(Natron::StandardButtonEnum::eStandardButtonYes | Natron::StandardButtonEnum::eStandardButtonNo),
                                                      Natron::StandardButtonEnum defaultButton = Natron::StandardButtonEnum::eStandardButtonNoButton) const WARN_UNUSED_RETURN;

    /**
     * @brief Asks a question to the user and returns the reply.
     * @param stopAsking Set to true if the user do not want Natron to ask the question again.
     **/
    virtual Natron::StandardButtonEnum questionDialog(const std::string & /*title*/,
                                                      const std::string & /*message*/,
                                                      bool /*useHtml*/,
                                                      Natron::StandardButtons /*buttons*/,
                                                      Natron::StandardButtonEnum /*defaultButton*/,
                                                      bool* /*stopAsking*/)
    {
        return eStandardButtonYes;
    }

    virtual void loadProjectGui(bool /*isAutosave*/, boost::archive::xml_iarchive & /*archive*/) const
    {
    }

    virtual void loadProjectGui(bool /*isAutosave*/, PortableBinaryIArchive & /*archive*/) const
    {
    }

    /// applies the GUI data of a project (see Project::loadGuiData()): the GUI restores them, as from a .ntp file
    virtual void loadProjectGui(const ProjectGuiSerialization& /*obj*/) const
    {
    }

    virtual void saveProjectGui(boost::archive::xml_oarchive & /*archive*/)
    {
    }

    virtual void saveProjectGui(PortableBinaryOArchive & /*archive*/)
    {
    }

    virtual void setupViewersForViews(const std::vector<std::string>& /*viewNames*/)
    {
    }

    virtual void notifyRenderStarted(const QString & /*sequenceName*/,
                                     int /*firstFrame*/,
                                     int /*lastFrame*/,
                                     int /*frameStep*/,
                                     unsigned int /*mipMapLevel*/,
                                     bool /*canPause*/,
                                     OutputEffectInstance* /*writer*/,
                                     const ProcessHandlerPtr & /*process*/)
    {
    }

    virtual void notifyRenderRestarted( OutputEffectInstance* /*writer*/,
                                        const ProcessHandlerPtr & /*process*/)
    {
    }

    virtual bool isShowingDialog() const
    {
        return false;
    }

    /**
     * @brief True if a render of this project is running or queued: a viewer or Write render,
     * a node preview, or a Write render waiting in the render queue.
     * Renders that are posting their results to the main thread are not finished: the caller must
     * also process the events (see waitForRenders()).
     **/
    bool hasRenderInProgress() const;

    /**
     * @brief Processes the events, except the user input, until no render (of any project) has been
     * running for settleMs milliseconds (see hasRenderInProgress()), so that the results that the renders
     * posted to the main thread (e.g. viewer textures) are processed too: it takes at least settleMs. Returns false if this did not happen within
     * timeoutMs milliseconds (no limit if timeoutMs < 0). Must be called on the main thread.
     **/
    bool waitForRenders(int timeoutMs, int settleMs);

    /**
     * @brief Undo groups (App.beginUndoGroup(), "with app.undoGroup(text):"): the edits made from Python
     * between beginUndoGroup() and endUndoGroup() are recorded, and become one undo step on the undo stack of
     * the node graph when the outermost group ends (see PythonUndoGroupCommand). Groups nest. In background
     * mode, nothing is recorded. endUndoGroup() returns false if no group is open. Only on the main thread:
     * elsewhere they return false and the record functions do nothing. While an UndoGroupsSuspender lives, the
     * groups that were open when it was made stay open but record nothing, and a group begun meanwhile is a new
     * outermost one, whose undo step is pushed after the step of the suspended group, when that group ends.
     * getUndoGroupDepth() counts the suspended groups too; it returns 0 off the main thread. While an
     * UndoGroupsDisabler lives, a group begun records nothing.
     **/
    bool beginUndoGroup(const std::string& text); // false if not called from the main thread
    bool endUndoGroup();
    int getUndoGroupDepth() const;

    /**
     * @brief Ends the undo groups that a script left open, with a warning: when a script run by Natron ends
     * (keepEdits: the edits become one undo step), or when the project is closed (they are dropped).
     **/
    void closeUndoGroups(const std::string& reason, bool keepEdits);

    /**
     * @brief Called by the Python API before it changes a knob, the inputs of a node, or after it creates a
     * node, while an undo group that is not suspended (UndoGroupsSuspender) is open; they do nothing otherwise.
     * deleteNodeInUndoGroup() deactivates the node and returns true when a group records it; the caller destroys
     * the node otherwise.
     **/
    void recordKnobForUndoGroup(const KnobIPtr& knob);
    // What the Python API changed in a knob (recordKnobSetByProjectScript()), as bits
    enum KnobSetByScriptEnum
    {
        eKnobSetByScriptValue = 1, // its values, animation, expressions or links
        eKnobSetByScriptDefault = 2,
        eKnobSetByScriptState = 4, // visible or enabled
    };

    // Called by the Python API when it changes a knob (what: KnobSetByScriptEnum bits). While a Python project's
    // script runs, it records what the script set, which the knob keeps when the decoder of its Read reads its file,
    // and the order of the first changes, in which the decoders of a project written by hand are told of the values
    // (runPythonProjectScript()). In any script that creates nodes (a Python project, a PyPlug, a toolset), it records
    // the knobs whose state the script set, which keep it (RefreshStatesNotDerived_RAII).
    void recordKnobSetByProjectScript(const KnobIPtr& knob, int what);
    // The knobs that a script (or a load) set, with what it set (KnobSetByScriptEnum bits)
    typedef std::map<KnobIWPtr, int, std::owner_less<KnobIWPtr> > KnobsSetByScript;

    // before the change of the input inputNumber of node (-1: any of its inputs)
    void recordInputsForUndoGroup(const NodePtr& node, int inputNumber);
    void recordNodeCreatedForUndoGroup(const NodePtr& node);
    bool deleteNodeInUndoGroup(const NodePtr& node, bool autoReconnect);

    /**
     * @brief While an object of this class lives (on the main thread), the undo groups open in each app when it was
     * made record nothing: the graph edits that the *Later() functions of the Python API (Effect.destroyLater(), ...)
     * queued to the main thread are not those of the script that has a group open when they are made, and a queued
     * deletion destroys the node, as outside a group (#2527). A callback that the queued edit runs can still make its
     * own undo step: a group it begins is a new outermost one (#2550). When the object goes, a group that the
     * callback left open is ended (its edits are its undo step), and the suspended groups record again.
     **/
    class UndoGroupsSuspender
    {
    public:
        UndoGroupsSuspender();
        ~UndoGroupsSuspender();
        UndoGroupsSuspender(const UndoGroupsSuspender&) = delete;
        UndoGroupsSuspender& operator=(const UndoGroupsSuspender&) = delete;

    private:
        std::vector<AppInstanceWPtr> _apps; // the apps whose groups it suspended
    };

    /**
     * @brief While an object of this class lives (on the main thread), the undo groups begun in each app record
     * nothing, as in background mode. The undo and the redo of an undo group call the knob changed handlers, whose
     * Python callbacks (onParamChanged) may begin a group: its step would be pushed onto the undo stack that is
     * undoing or redoing, which would drop the steps to redo, and count the callback's edits as undone.
     **/
    class UndoGroupsDisabler
    {
    public:
        UndoGroupsDisabler();
        ~UndoGroupsDisabler();
        UndoGroupsDisabler(const UndoGroupsDisabler&) = delete;
        UndoGroupsDisabler& operator=(const UndoGroupsDisabler&) = delete;

    private:
        std::vector<AppInstanceWPtr> _apps; // the apps whose groups it disabled
    };

protected:

    /// The GUI pushes the command of an undo group on the undo stack of the node graph.
    virtual void pushUndoGroupCommand(const UndoCommandPtr& /*command*/) {}

public:

    /**
     * @brief Undo / redo on the undo stack of the node graph of the project (node creation, deletion,
     * connections, moves, and the undo groups of the Python API), whatever widget has the focus. In
     * background mode, there is no undo stack: these do nothing.
     **/
    virtual void undo() {}
    virtual void redo() {}
    virtual bool canUndo() const { return false; }
    virtual bool canRedo() const { return false; }

    /**
     * @brief The texts of the commands of the node graph's undo stack, oldest first, and the number of them
     * that are done (the next redo is at that index).
     **/
    virtual std::list<std::string> getUndoHistory() const { return std::list<std::string>(); }
    virtual int getUndoIndex() const { return 0; }

    virtual bool isGuiFrozen() const { return false; }

    virtual void progressStart(const NodePtr& node,
                               const std::string &message,
                               const std::string &messageid,
                               bool canCancel = true)
    {
        Q_UNUSED(node);
        Q_UNUSED(message);
        Q_UNUSED(messageid);
        Q_UNUSED(canCancel);
    }

    virtual void progressEnd(const NodePtr& /*node*/)
    {
    }

    virtual bool progressUpdate(const NodePtr& /*node*/,
                                double /*t*/)
    {
        return true;
    }

    /**
     * @brief Checks for a new version of Natron, waiting a few seconds at most for the answer
     **/
    void checkForNewVersion() const;

    /**
     * @brief Checks for a new version of Natron with the update feed at url, and offers it if it is newer than the
     * running build: false if it got no answer (the file, or an error) within timeoutMs, after which it stops waiting
     **/
    bool checkForNewVersion(const QString& url, int timeoutMs) const;

    /**
     * @brief Reads the update feeds at urls, waiting timeoutMs at most in all: the newest of them that is newer than
     * running, invalid if none is (or none answered). Shows no dialog.
     **/
    VersionFeed findNewVersion(const QStringList& urls, int timeoutMs, const VersionFeed& running) const;

    virtual void onMaxPanelsOpenedChanged(int /*maxPanels*/)
    {
    }

    virtual void onRenderQueuingChanged(bool /*queueingEnabled*/)
    {
    }

    Natron::ViewerColorSpaceEnum getDefaultColorSpaceForBitDepth(Natron::ImageBitDepthEnum bitdepth) const;

    double getProjectFrameRate() const;

    virtual std::string openImageFileDialog() { return std::string(); }

    virtual std::string saveImageFileDialog() { return std::string(); }


    void onOCIOConfigPathChanged(const std::string& path);


    /**
     * @brief Given writer names, start rendering the given RenderRequest. If empty all Writers in the project
     * will be rendered using the frame ranges, at the render scale mipMapLevel (RenderScale::fromMipmapLevel()).
     **/
    void startWritersRenderingFromNames(bool enableRenderStats,
                                        bool doBlockingRender,
                                        const std::list<std::string>& writers,
                                        const std::list<std::pair<int, std::pair<int, int> > >& frameRanges,
                                        unsigned int mipMapLevel = 0);
    void startWritersRendering(bool doBlockingRender, const std::list<RenderWork>& writers);

public:

    void addInvalidExpressionKnob(const KnobIPtr& knob);
    void removeInvalidExpressionKnob(const KnobI* knob);
    // whether knob has an invalid expression in at least one dimension
    bool isInvalidExpressionKnob(const KnobI* knob) const;
    void recheckInvalidExpressions();

    virtual void clearViewersLastRenderedTexture() {}

    virtual void toggleAutoHideGraphInputs() {}

    /**
     * @brief In Natron v1.0.0 plug-in IDs were lower case only due to a bug in OpenFX host support.
     * To be able to load projects created in Natron v1.0.0 we must identity that the project was created in this version
     * and try to load plug-ins with their lower case ID instead.
     **/
    void setProjectWasCreatedWithLowerCaseIDs(bool b);
    bool wasProjectCreatedWithLowerCaseIDs() const;

    bool isCreatingPythonGroup() const;

    /// The plug-ins are being told of the knobs that the scripts of PyPlugs or toolsets set
    /// (addKnobSetByPythonGroupScript()), maybe within a script that still runs (a Python project's): their changes are
    /// handled, as outside a script (#2423)
    bool isNotifyingKnobsSetByScript() const;

    /// While a script runs (a Python project, a PyPlug, a toolset; isCreatingPythonGroup()): records node, a node that
    /// the script created, or whose mask and layer states Node::onEffectKnobValueChanged() didn't derive from a value
    /// that the script set. Once the outermost script has ended, these states are derived from the final values where
    /// the script didn't set them (Node::refreshStatesDerivedFromSelectors(), #3026). Main thread: returns false, and
    /// records nothing, on another thread.
    bool addNodeWithStatesNotDerived(const NodePtr& node);

    /// While a PyPlug's or a toolset's script runs (createNodeFromPythonModule()): a knob of a Read (Write) node or of
    /// its decoder (encoder), or of an OpenColorIO node, that it set, whose plug-in is not told then
    /// (EffectInstance::onKnobValueChanged_public()), but once the outermost script has ended. Ignored in the other
    /// scripts (a Python project) (#2423)
    void addKnobSetByPythonGroupScript(const KnobIPtr& knob);

    /// the createInstance() of a PyPlug (not a toolset's, nor a script's) is running
    bool isCreatingPyPlug() const;

    /// the script of a PyPlug that Natron 2.5 or earlier exported is running: the nodes and the items that it creates
    /// get the defaults of Natron 2.5 where they changed in Natron 2.6
    bool isCreatingPyPlugExportedBefore26() const;

    /// The script of a file that Natron 2.6 or later saved is running (main thread): a PyPlug or a toolset that it
    /// exported, or a Python project. The callback texts that the Python API sets then must be function names
    /// (KnobString::isCallbackNameOnly()).
    bool isRunningScriptOfNatron26File() const;

    bool isCreatingNodeTree() const;

    /**
     * @brief Called by CreatingNodeTreeFlag_RAII. When the outermost node tree creation ends, computes the hashes of the
     * nodes given to computeHashAfterNodeTreeCreation() meanwhile.
     **/
    void setIsCreatingNodeTree(bool b);

    /**
     * @brief The inputs of node changed: if a node tree is created, compute its hashes when the outermost tree creation
     * ends (except on project load) and return true, otherwise return false (see Node::computeHashAfterInputChange()).
     **/
    bool computeHashAfterNodeTreeCreation(const NodePtr& node) WARN_UNUSED_RETURN;

    /**
     * @brief Tell the effects whose inputs were connected while the last node tree was created (a paste, a clone, a
     * PyPlug instance, a Python project), when Node::onInputChanged() doesn't call their action, that their inputs are
     * connected, as after a project load (Node::onInputsRestoredAfterProjectLoad(), #1100). Call it once the input
     * related data of the tree are computed: NodeCollection::forceComputeInputDependentDataOnAllTrees() does. Does
     * nothing while a node tree is created.
     **/
    void notifyInputsConnectedInNodeTree();

    /**
     * @brief Calls notify on each node of nodes that belongs to this app and whose effect wants to be told that its
     * inputs are connected (Node::wantsInputsRestoredAfterProjectLoad()): notify calls
     * Node::onInputsRestoredAfterProjectLoad(). Upstream nodes first, so that an effect sees the metadata of its inputs
     * as refreshed after their own action: the nodes upstream of each root (a node of nodes that no node of nodes
     * reads), and the nodes inside a Group before it. The render thread storage that the actions need is set once on
     * the tree of each root, not once per effect: setting it walks the whole upstream tree, so once per effect costs
     * O(n^2) on a chain of n effects (#1447, #2289). notify returns true if the action changed a knob that affects the
     * render (the hashes changed): the storage is set again for the next action. Setting it may wait for an OpenGL
     * context of the pool, as in Node::onInputChanged().
     **/
    void notifyInputsRestored(const NodesList& nodes, const std::function<bool(const NodePtr&)>& notify);

    /**
     * @brief Forget the nodes that notifyInputsConnectedInNodeTree() would tell: their tree creation failed, or the
     * project is reset. Does nothing while a node tree is created.
     **/
    void discardInputsConnectedInNodeTree();

    virtual void appendToScriptEditor(const std::string& str);
    // Same as appendToScriptEditor(), for plain text (e.g. Python output), which must not be taken for HTML
    virtual void appendPlainTextToScriptEditor(const std::string& str);
    virtual void printAutoDeclaredVariable(const std::string& str);

    void getFrameRange(double* first, double* last) const;

    virtual void setLastViewerUsingTimeline(const NodePtr& /*node*/) {}

    virtual ViewerInstance* getLastViewerUsingTimeline() const { return 0; }

    bool loadPythonScript(const QFileInfo& file);

    /**
     * @brief Runs a project saved in eProjectFileFormatPython (see Project::exportToPython()), with "app" set to this app. Its nodes are
     * created as a PyPlug's (no file dialogs, no node created callback flagged as user-created).
     * @returns false, with the Python error in error, if the script raised an exception.
     **/
    bool runPythonProjectScript(const QString& filePath, std::string* error);
    virtual void queueRedrawForAllViewers() {}

    virtual void renderAllViewers(bool /* canAbort*/) {}

    /**
     * @brief Called before the viewers and the previews render because a parameter, a shape or a track of node changed
     * (EffectInstance::evaluate()). Returns true if the GUI holds these renders back, because the change comes from the
     * drag of an overlay and the user wants a render only at its end: the GUI then starts them itself.
     **/
    virtual bool holdRenders(const NodePtr& /*node*/) { return false; }

    virtual void abortAllViewers() {}

    virtual void refreshAllPreviews() {}

    virtual void declareCurrentAppVariable_Python();

    void execOnProjectCreatedCallback();

    virtual void createLoadProjectSplashScreen(const QString& /*projectFile*/) {}

    virtual void updateProjectLoadStatus(const QString& /*str*/) {}

    virtual void closeLoadProjectSplashScreen() {}

    std::string getAppIDString() const;

    // "app = <getAppIDString()>\n", the line that makes "app" this instance in the project callbacks, or nothing in
    // background mode, where "app" stays app1, also for a Precomp's instance (see getAppIDString())
    std::string getAppVariableAssignment() const;
    const std::list<NodePtr>& getNodesBeingCreated() const;
    virtual bool isDraftRenderEnabled() const { return false; }

    virtual void setDraftRenderEnabled(bool /*b*/) {}

    virtual void setUserIsPainting(const NodePtr& /*rotopaintNode*/,
                                   const RotoStrokeItemPtr& /*stroke*/,
                                   bool /*isPainting*/) {}

    virtual void getActiveRotoDrawingStroke(NodePtr* /*node*/,
                                            RotoStrokeItemPtr* /*stroke*/,
                                            bool* /*isPainting*/) const { }

    virtual bool isRenderStatsActionChecked() const { return false; }

    // format: see Project::saveProject(). For saveTemp(), it doesn't change the format of the project.
    virtual bool saveTemp(const std::string& filename, ProjectFileFormatEnum format = eProjectFileFormatNone);
    virtual bool save(const std::string& filename, ProjectFileFormatEnum format = eProjectFileFormatNone);
    virtual bool saveAs(const std::string& filename, ProjectFileFormatEnum format = eProjectFileFormatNone);
    // Loads filename in place of the current project (with a GUI, see GuiAppInstance::loadProject()).
    // missingPluginsAction: what to do with its nodes whose plug-in is missing or unsupported, none to ask
    // chooseMissingPluginsAction() (see Project::loadProject()).
    virtual AppInstancePtr loadProject(const std::string& filename,
                                       const std::optional<MissingPluginsActionEnum>& missingPluginsAction = std::nullopt);

    /**
     * @brief What to do with the nodes of the project file projectFile whose plug-in is missing or unsupported, for a
     * load that wasn't told (see Project::loadProject()). They are placeholders until the load applies the answer.
     * In background mode, the --missing-plugins option of the command line (eMissingPluginsActionFail without it).
     * *listShown: set to true if the user saw the list and chose eMissingPluginsActionFail (Cancel): the load then
     * fails without an error dialog.
     **/
    virtual MissingPluginsActionEnum chooseMissingPluginsAction(const QString& projectFile,
                                                                const std::list<MissingPluginNode>& nodes,
                                                                bool* listShown);

    /**
     * @brief Called when projectFile is loaded, with the PyPlug nodes whose saved version is not the installed one
     * (NodesRestoreStatus::pyPlugVersions): the GUI shows the load report (Engine/ProjectLoadReport.h) at each load
     * that has one, in a window that isn't modal and in the Script Editor (#2951, #3164); --no-dialogs prints it.
     * Nothing in background mode, where the Script Editor lines of the load list the PyPlugs (their majors are kept).
     **/
    virtual void showPluginVersionsReport(const QString& /*projectFile*/,
                                          const std::list<PyPlugVersionNode>& /*pyPlugVersions*/) {}

    ///Close the current project but keep the window
    virtual bool resetProject();

    ///Reset + close window, quit if last window
    virtual bool closeProject();

    ///Opens a new window
    virtual AppInstancePtr newProject();
    virtual void* getOfxHostOSHandle() const { return NULL; }

    virtual void updateLastPaintStrokeData(int /*newAge*/,
                                           const std::list<std::pair<Point, double> >& /*points*/,
                                           const RectD& /*lastPointsBbox*/,
                                           int /*strokeIndex*/) {}

    virtual void getLastPaintStrokePoints(std::list<std::list<std::pair<Point, double> > >* /*strokes*/,
                                          int* /*strokeIndex*/) const {}

    virtual int getStrokeLastIndex() const { return -1; }

    virtual void getStrokeAndMultiStrokeIndex(RotoStrokeItemPtr* /*stroke*/,
                                              int* /*strokeIndex*/) const {}

    virtual void getRenderStrokeData(RectD* /*lastStrokeMovementBbox*/,
                                     std::list<std::pair<Point, double> >* /*lastStrokeMovementPoints*/,
                                     double */*distNextIn*/,
                                     ImagePtr* /*strokeImage*/) const {}

    virtual void updateStrokeImage(const ImagePtr& /*image*/,
                                   double /*distNextOut*/,
                                   bool /*setDistNextOut*/) {}

    virtual RectD getLastPaintStrokeBbox() const { return RectD(); }

    virtual RectD getPaintStrokeWholeBbox() const { return RectD(); }

    void removeRenderFromQueue(OutputEffectInstance* writer);

    /**
     * @brief Forgets the renders of the project's writers once its nodes stopped processing because the project
     * is closed (Project::reset(), closeProject_blocking()), before it deletes them: the queued renders, and the
     * active renders run in this process. A render in a separate process keeps running, and its item is removed
     * when the process finishes.
     **/
    void removeRendersOfClosedProject();

    virtual void reloadScriptEditorFonts() {}

    const ProjectBeingLoadedInfo& getProjectBeingLoadedInfo() const;
    void setProjectBeingLoadedInfo(const ProjectBeingLoadedInfo& info);

    /**
     * @brief Called when this instance starts quitting (AppManager::quit()), which in GUI mode is
     * done later, from the event loop: no node may be created in it any more (#1554).
     **/
    void setQuitPending();
    bool isQuitPending() const;

public Q_SLOTS:

    void quit();

    void quitNow();

    virtual void redrawAllViewers() {}

    void triggerAutoSave();

    void clearOpenFXPluginsCaches();

    void clearAllLastRenderedImages();

    void onBackgroundRenderProcessFinished();

    // the end of a render of the render queue (RenderEngine::renderEnded())
    void onQueuedRenderEnded();


Q_SIGNALS:

    void pluginsPopulated();

protected:

    virtual void onGroupCreationFinished(const NodePtr& node, const NodeSerializationPtr& serialization, bool autoConnect);
    virtual void createNodeGui(const NodePtr& /*node*/,
                               const NodePtr& /*parentmultiinstance*/,
                               const CreateNodeArgs& /*args*/)
    {
    }

private:

    // the update check: reads the feed at url into *feed (invalid if not understood), waiting timeoutMs at most;
    // false without an answer
    bool downloadVersionFeed(const QString& url, int timeoutMs, VersionFeed* feed) const;
    // the "New version" dialog about update, if it is valid
    void showNewVersionDialog(const VersionFeed& update) const;

    // UndoGroupsSuspender: sets aside the open undo group (no group is open then), and puts it back
    void suspendUndoGroup();
    void resumeUndoGroup();

    /// finishedProcess: the process of a render run in a separate process, else NULL
    void startNextQueuedRender(OutputEffectInstance* finishedWriter, const ProcessHandler* finishedProcess = NULL);


    void getWritersWorkForCL(const CLArgs& cl, std::list<AppInstance::RenderWork>& requests);


    NodePtr createNodeInternal(CreateNodeArgs& args);

    void setGroupLabelIDAndVersion(const NodePtr& node,
                                   const QString& pythonModulePath,
                                   const QString &pythonModule);

    NodePtr createNodeFromPythonModule(Plugin* plugin,
                                       const CreateNodeArgs& args);

    std::unique_ptr<AppInstancePrivate> _imp;
};

/// Tells an OpenColorIO node of openfx-io (kOcioNameParams, Engine/ProjectLoadReport.h), whose plug-in handled none of
/// the values of knobsSetByScript (set by a Python project's script, a PyPlug's, or a project load over a PyPlug's
/// script), of its configuration file and its names, so that it loads the configuration and sets its menus from the
/// names, as when it is created from an .ntp file, which gives it the saved values; the knobs keep what was set in
/// them, the names that the configuration doesn't have included. notify tells the plug-in of a knob, with
/// eValueChangedReasonPluginEdited.
void notifyOcioKnobsSetByScript(const NodePtr& ocioNode, const AppInstance::KnobsSetByScript& knobsSetByScript,
                                const std::function<void(const KnobIPtr&)>& notify);

class CreatingNodeTreeFlag_RAII
{
    AppInstanceWPtr _app;

public:

    CreatingNodeTreeFlag_RAII(const AppInstancePtr& app)
        : _app(app)
    {
        app->setIsCreatingNodeTree(true);
    }

    ~CreatingNodeTreeFlag_RAII()
    {
        AppInstancePtr a = _app.lock();

        if (a) {
            a->setIsCreatingNodeTree(false);
        }
    }
};

/**
 * @brief Unless keep() was called, discards on destruction the nodes that the node tree creations during its lifetime
 * queued for AppInstance::notifyInputsConnectedInNodeTree(): the tree creation failed (a Python error, a paste error),
 * and nothing will tell them (#1100). keep() leaves them to the caller's refresh
 * (NodeCollection::forceComputeInputDependentDataOnAllTrees(), which tells them). Declare it before the
 * CreatingNodeTreeFlag_RAII, so that it is destroyed after it. Does nothing within a larger node tree creation: the
 * outermost one queues them.
 **/
class InputsConnectedInNodeTree_RAII
{
public:
    explicit InputsConnectedInNodeTree_RAII(AppInstance* app)
        : _app(app)
    {
    }

    InputsConnectedInNodeTree_RAII(const InputsConnectedInNodeTree_RAII&) = delete;
    InputsConnectedInNodeTree_RAII& operator=(const InputsConnectedInNodeTree_RAII&) = delete;

    ~InputsConnectedInNodeTree_RAII();

    void keep()
    {
        _keep = true;
    }

private:
    AppInstance* const _app;
    bool _keep = false;
};

/**
 * @brief On destruction, computes the previews of the nodes that were added to the collection during the
 * lifetime of this object (and, for groups, of the nodes inside them), including on error paths.
 * Previews are not computed while a node tree is being created (see NodeGui::forceComputePreview() and #814):
 * declare this object before the CreatingNodeTreeFlag_RAII, so that it is destroyed after it.
 * Does nothing if this is part of a larger node tree: the outermost one refreshes the previews once complete.
 **/
class RefreshPreviewsOfCreatedNodes_RAII
{
    AppInstanceWPtr _app;
    NodeCollectionWPtr _collection;
    NodesList _nodesBefore;

public:

    RefreshPreviewsOfCreatedNodes_RAII(const AppInstancePtr& app,
                                       const NodeCollectionPtr& collection);

    ~RefreshPreviewsOfCreatedNodes_RAII();
};

/**
 * @brief Computes the previews of the nodes (and, for groups, of the nodes inside them), as
 * RefreshPreviewsOfCreatedNodes_RAII does for the nodes that it saw created. Does nothing in a background app or
 * while a node tree is being created: the outermost tree creation refreshes them once complete.
 **/
void refreshPreviewsOfNodes(const AppInstancePtr& app, const NodesList& nodes);

NATRON_NAMESPACE_EXIT

#endif // APPINSTANCE_H
