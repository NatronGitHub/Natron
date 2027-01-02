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
#undef Py_LIMITED_API  // Needed for PyRun_SimpleString
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "AppInstance.h"

#include <algorithm> // std::max, std::find_if, std::none_of
#include <fstream>
#include <functional> // std::function
#include <iostream>
#include <iterator> // std::distance, std::size
#include <atomic>
#include <limits>
#include <list>
#include <map>
#include <unordered_set>
#include <memory> // owner_less
#include <set>
#include <cassert>
#include <cctype> // std::isdigit
#include <optional>
#include <stdexcept>
#include <sstream> // stringstream

#include <QAbstractEventDispatcher>
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QFuture>
#include <QDateTime>
#include <QDir>
#include <QTextStream>
#include <QtConcurrentMap> // QtConcurrent
#include <QUrl>
#include <QFileInfo>
#include <QEventLoop>
#include <QSettings>
#include <QMutex>
#include <QSysInfo>
#include <QThread>
#include <QThreadPool>
#include <QTimer>
#include <QWaitCondition>
#include <QNetworkReply>

// ofxhPropertySuite.h:565:37: warning: 'this' pointer cannot be null in well-defined C++ code; comparison may be assumed to always evaluate to true [-Wtautological-undefined-compare]
// clang-format off
CLANG_DIAG_OFF(unknown-pragmas)
CLANG_DIAG_OFF(tautological-undefined-compare) // appeared in clang 3.5
#include <ofxhImageEffect.h>
CLANG_DIAG_ON(tautological-undefined-compare)
CLANG_DIAG_ON(unknown-pragmas)
// clang-format on

#include "Global/QtCompat.h" // removeFileExtension
#include "Global/PythonUtils.h"

#include "Engine/BlockingBackgroundRender.h"
#include "Engine/CLArgs.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/FileDownloader.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GroupInput.h"
#include "Engine/GroupOutput.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/DiskCacheNode.h"
#include "Engine/DocumentationGroups.h"
#include "Engine/ProjectSerialization.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/NodeSerialization.h"
#include "Engine/NodeUpgrade.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ProjectLoadReport.h"
#include "Engine/ProcessHandler.h"
#include "Engine/PythonObjectRef.h"
#include "Engine/PythonUndoGroup.h"
#include "Engine/ReadNode.h"
#include "Engine/Settings.h"
#include "Engine/TrackerContext.h"
#include "Engine/TrackMarker.h"
#include "Engine/WriteNode.h"

#include "Global/GitVersion.h" // GIT_COMMIT

NATRON_NAMESPACE_ENTER

NATRON_NAMESPACE_ANONYMOUS_ENTER

// the longest wait of the update check at launch (checkForNewVersion())
constexpr int updateCheckTimeoutMs = 5000;

NATRON_NAMESPACE_ANONYMOUS_EXIT

FlagSetter::FlagSetter(bool initialValue,
                       bool* p)
    : p(p)
    , lock(0)
{
    *p = initialValue;
}

FlagSetter::FlagSetter(bool initialValue,
                       bool* p,
                       QMutex* mutex)
    : p(p)
    , lock(mutex)
{
    lock->lock();
    *p = initialValue;
    lock->unlock();
}

FlagSetter::~FlagSetter()
{
    if (lock) {
        lock->lock();
    }
    *p = !*p;
    if (lock) {
        lock->unlock();
    }
}

FlagIncrementer::FlagIncrementer(int* p)
    : p(p)
    , lock(0)
{
    *p = *p + 1;
}

FlagIncrementer::FlagIncrementer(int* p,
                                 QMutex* mutex)
    : p(p)
    , lock(mutex)
{
    lock->lock();
    *p = *p + 1;
    lock->unlock();
}

FlagIncrementer::~FlagIncrementer()
{
    if (lock) {
        lock->lock();
    }
    *p = *p - 1;
    if (lock) {
        lock->unlock();
    }
}

struct RenderQueueItem
{
    AppInstance::RenderWork work;
    // work.writer, which may be freed while the render waits in the queue (its node destroyed)
    OutputEffectInstanceWPtr writerAlive;
    QString sequenceName;
    QString savePath;
    ProcessHandlerPtr process;
};

// The knobs that a Python project's script set, with what it set (AppInstance::KnobSetByScriptEnum bits)
typedef AppInstance::KnobsSetByScript KnobsSetByScript;

// While a Python project's script runs (AppInstance::runPythonProjectScript(), main thread): the Read and Write nodes
// that it creates itself, not those that the script of a PyPlug or a toolset creates (createNodeFromPythonModule(),
// which tells their plug-ins of its values, #2423), and the knobs that it sets, in the order of their first change
// (recordKnobSetByProjectScript())
struct ProjectScriptRecord
{
    std::vector<NodeWPtr> ioNodes;
    std::vector<KnobIWPtr> knobsInOrder;
};

struct AppInstancePrivate
{
    Q_DECLARE_TR_FUNCTIONS(AppInstance)

public:
    AppInstance* _publicInterface;
    ProjectPtr _currentProject; //< ptr to the project
    int _appID; //< the unique ID of this instance (or window)
    bool _projectCreatedWithLowerCaseIDs;
    mutable QMutex creatingGroupMutex;

    //When a pyplug is created
    int _creatingGroup;
    int _creatingPyPlug; // the createInstance() of a PyPlug (not of a toolset) is running: isCreatingPyPlug()
    std::atomic<bool> runningScriptOfNatron26File; // isRunningScriptOfNatron26File(): set on the main thread, read on any
    // while the script of a PyPlug that a Natron older than 2.6 exported runs (createNodeFromPythonModule(), or
    // loadPythonScript() for a PyPlug given as the script), main thread
    std::atomic<bool> creatingPyPlugExportedBefore26;
    // True when a pyplug is being created internally without being shown to the user
    bool _creatingInternalNode;
    bool quitPending; // see AppInstance::setQuitPending()

    //When a node is created, it gets appended to this list (since for a PyPlug more than 1 node can be created)
    std::list<NodePtr> _creatingNodeQueue;

    //When a node tree is created
    int _creatingTree;
    // The nodes whose inputs changed while the node tree was created: their hashes are computed at the end
    // (see Node::computeHashAfterInputChange()). Protected by creatingGroupMutex.
    std::vector<NodeWPtr> nodesToHashAfterTreeCreation;
    // The same nodes, once the outermost tree creation ended, until their effects are told that their inputs are
    // connected (see notifyInputsConnectedInNodeTree()). Protected by creatingGroupMutex.
    std::vector<NodeWPtr> nodesToNotifyAfterTreeCreation;
    // The nodes created by a node tree creation outside a project load (a paste, a PyPlug): their load ends when the
    // tree is created and connected (see notifyInputsConnectedInNodeTree()). Protected by creatingGroupMutex.
    std::vector<NodeWPtr> nodesCreatedInTree;
    // The knobs that the scripts of the PyPlugs or toolsets being created set (addKnobSetByPythonGroupScript()), and
    // the number of createNodeFromPythonModule() calls running (NotifyKnobsSetByScript_RAII): the knobs are recorded
    // only in them, not in the other scripts that raise _creatingGroup (a Python project, loadPythonScript()).
    // Protected by creatingGroupMutex.
    std::vector<KnobIWPtr> knobsSetByPythonGroupScript;
    int creatingPythonModule = 0;
    // While the plug-ins are told of the knobs that the scripts set (NotifyKnobsSetByScript_RAII), main thread: also
    // within a script that is still running (a PyPlug that a Python project's script creates), whose
    // isCreatingPythonGroup() would keep them from being told (EffectInstance::onKnobValueChanged_public(), which may
    // read it on another thread)
    std::atomic<int> notifyingKnobsSetByScript{0};
    // The nodes that a script created, or whose mask and layer states were not derived from the values that it set
    // (addNodeWithStatesNotDerived()), and the knobs whose state the scripts set (recordKnobSetByProjectScript()), until
    // the outermost script has ended (RefreshStatesNotDerived_RAII, #3026). Main thread.
    std::vector<NodeWPtr> nodesWithStatesNotDerived;
    std::set<KnobIWPtr, std::owner_less<KnobIWPtr> > knobsWithStateSetByScript;
    // While a Python project's script runs (runPythonProjectScript(), main thread): the knobs that the script set,
    // with what it set in each (KnobSetByScriptEnum bits)
    KnobsSetByScript* knobsSetByProjectScript;
    ProjectScriptRecord* projectScriptRecord = nullptr; // installed with knobsSetByProjectScript
    mutable QMutex renderQueueMutex;
    std::list<RenderQueueItem> renderQueue, activeRenders;
    mutable QMutex invalidExprKnobsMutex;
    std::list<KnobIWPtr> invalidExprKnobs;

    ProjectBeingLoadedInfo projectBeingLoaded;

    // the undo group open in Python (beginUndoGroup()), its nesting level, and its command (only in the GUI)
    int undoGroupDepth;
    std::shared_ptr<PythonUndoGroupCommand> undoGroup;
    // the steps of the groups that callbacks began and ended while the group was set aside, to push after its own
    PythonUndoGroupCommands undoGroupLater;
    // the groups set aside by the UndoGroupsSuspender objects alive, innermost last
    struct SuspendedUndoGroup
    {
        int depth;
        std::shared_ptr<PythonUndoGroupCommand> group;
        PythonUndoGroupCommands later;
    };
    std::vector<SuspendedUndoGroup> suspendedUndoGroups;
    // the UndoGroupsDisabler objects alive: while there is one, a group begun records nothing
    int undoGroupsDisabled;

    AppInstancePrivate(int appID,
                       AppInstance* app)

        : _publicInterface(app)
        , _currentProject()
        , _appID(appID)
        , _projectCreatedWithLowerCaseIDs(false)
        , creatingGroupMutex()
        , _creatingGroup(0)
        , _creatingPyPlug(0)
        , runningScriptOfNatron26File(false)
        , creatingPyPlugExportedBefore26(false)
        , _creatingInternalNode(false)
        , quitPending(false)
        , _creatingNodeQueue()
        , _creatingTree(0)
        , nodesToHashAfterTreeCreation()
        , nodesToNotifyAfterTreeCreation()
        , nodesCreatedInTree()
        , knobsSetByProjectScript(0)
        , renderQueueMutex()
        , renderQueue()
        , activeRenders()
        , invalidExprKnobsMutex()
        , invalidExprKnobs()
        , projectBeingLoaded()
        , undoGroupDepth(0)
        , undoGroup()
        , undoGroupLater()
        , suspendedUndoGroups()
        , undoGroupsDisabled(0)
    {
    }

    void declareCurrentAppVariable_Python();


    void executeCommandLinePythonCommands(const CLArgs& args);

    bool validateRenderOptions(const AppInstance::RenderWork& w,
                               int* firstFrame,
                               int* lastFrame,
                               int* frameStep);

    // Says why the render of writer cannot start. In background mode, the exit status becomes 1, as for a
    // render that fails (#817).
    static void reportRenderNotStarted(const OutputEffectInstance* writer, const QString& reason);

    // A Write node whose input is not connected: its render would write black frames (#817)
    static bool hasNoInput(const OutputEffectInstance* writer);

    // the file name that the render of writer at the render scale mipMapLevel writes to: its File, or its Proxy File at
    // a reduced scale
    void getSequenceNameFromWriter(const OutputEffectInstance* writer, unsigned int mipMapLevel, QString* sequenceName);

    void startRenderingFullSequence(bool blocking, const RenderQueueItem& writerWork);

    void renderBlockingOnMainThread(std::list<RenderQueueItem>& items);
};

AppInstance::AppInstance(int appID)
    : QObject()
    , _imp( new AppInstancePrivate(appID, this) )
{
}

AppInstance::~AppInstance()
{
    _imp->_currentProject->clearNodesBlocking();
}

const ProjectBeingLoadedInfo&
AppInstance::getProjectBeingLoadedInfo() const
{
    assert(QThread::currentThread() == qApp->thread());
    return _imp->projectBeingLoaded;
}

void
AppInstance::setProjectBeingLoadedInfo(const ProjectBeingLoadedInfo& info)
{
    assert(QThread::currentThread() == qApp->thread());
    _imp->projectBeingLoaded = info;
}

const std::list<NodePtr>&
AppInstance::getNodesBeingCreated() const
{
    assert( QThread::currentThread() == qApp->thread() );

    return _imp->_creatingNodeQueue;
}

RefreshPreviewsOfCreatedNodes_RAII::RefreshPreviewsOfCreatedNodes_RAII(const AppInstancePtr& app,
                                                                       const NodeCollectionPtr& collection)
    : _app(app)
    , _collection(collection)
    , _nodesBefore()
{
    if (collection) {
        _nodesBefore = collection->getNodes();
    }
}

RefreshPreviewsOfCreatedNodes_RAII::~RefreshPreviewsOfCreatedNodes_RAII()
{
    AppInstancePtr app = _app.lock();
    NodeCollectionPtr collection = _collection.lock();

    if (!app || !collection) {
        return;
    }
    std::set<NodePtr> nodesBefore( _nodesBefore.begin(), _nodesBefore.end() );
    NodesList created;
    const NodesList nodes = collection->getNodes();
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( *it && ( nodesBefore.find(*it) == nodesBefore.end() ) ) {
            created.push_back(*it);
        }
    }
    refreshPreviewsOfNodes(app, created);
}

void
refreshPreviewsOfNodes(const AppInstancePtr& app,
                       const NodesList& nodes)
{
    if ( !app || app->isBackground() || app->isCreatingNodeTree() ) {
        return;
    }
    const double time = app->getTimeLine()->currentFrame();
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if (!*it) {
            continue;
        }
        // NodeGui::forceComputePreview() checks that the preview is enabled and the node is activated
        (*it)->computePreviewImage(time);
        NodeGroup* isGrp = (*it)->isEffectGroup();
        if (isGrp) {
            isGrp->forceRefreshPreviews();
        }
    }
}

bool
AppInstance::isCreatingNodeTree() const
{
    QMutexLocker k(&_imp->creatingGroupMutex);

    return _imp->_creatingTree;
}

void
AppInstance::setIsCreatingNodeTree(bool b)
{
    std::vector<NodeWPtr> nodesToHash;
    {
        QMutexLocker k(&_imp->creatingGroupMutex);

        if (b) {
            ++_imp->_creatingTree;
        } else {
            if (_imp->_creatingTree >= 1) {
                --_imp->_creatingTree;
            } else {
                _imp->_creatingTree = 0;
            }
            if (_imp->_creatingTree == 0) {
                nodesToHash.swap(_imp->nodesToHashAfterTreeCreation);
                _imp->nodesToNotifyAfterTreeCreation.insert( _imp->nodesToNotifyAfterTreeCreation.end(),
                                                             nodesToHash.begin(), nodesToHash.end() );
            }
        }
    }
    // The tree is complete: compute the hashes, in the order of the connections, without the lock (the hashes of the
    // nodes downstream are computed too, and a node whose hash doesn't change stops the propagation, so that a tree
    // connected from its top is walked once)
    for (std::vector<NodeWPtr>::const_iterator it = nodesToHash.begin(); it != nodesToHash.end(); ++it) {
        const NodePtr node = it->lock();
        if (node) {
            // The actions run while the tree was created (e.g. a RoD asked by a PyPlug's createInstance()) cached their
            // results under the hash the node had before its inputs changed, which it gets again if they are
            // disconnected: forget them, as the project load does (Node::refreshAllInputRelatedData())
            const EffectInstancePtr effect = node->getEffectInstance();
            if (effect) {
                effect->clearActionsCache();
            }
            node->computeHashAfterInputChange();
        }
    }
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The nodes that appendUpstreamFirst() visits before node: its inputs (Node::getInput() already redirects a Group to
// its GroupOutput's input, a GroupInput to the input of its Group, and a Precomp to its output node, which belongs to
// the Precomp's own app), then, for a GroupInput, the input of its Group (redundant with the redirections, but it keeps
// a GroupInput after the input of its Group if getInput() is not redirected, e.g. when the Group has no GroupOutput),
// then the nodes inside it for a Group.
std::vector<NodePtr>
getNodesBefore(const NodePtr& node)
{
    std::vector<NodePtr> before;

    for (int i = 0; i < node->getNInputs(); ++i) {
        before.push_back( node->getInput(i) );
    }
    if ( dynamic_cast<GroupInput * >( node->getEffectInstance().get() ) ) {
        NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( node->getGroup() );
        if (group) {
            std::vector<NodePtr> groupInputs;
            group->getInputs(&groupInputs, false);
            for (std::size_t i = 0; i < groupInputs.size(); ++i) {
                if (groupInputs[i] == node) {
                    before.push_back( group->getNode()->getInput( (int)i ) );
                }
            }
        }
    }
    NodeGroup* isGroup = node->isEffectGroup();
    if (isGroup) {
        NodesList children = isGroup->getNodes();
        for (NodesList::iterator it = children.begin(); it != children.end(); ++it) {
            if ( (*it)->isActivated() ) {
                before.push_back(*it);
            }
        }
    }

    return before;
}

// Append to ordered the nodes of app from root upstream, each once (visited: the nodes already walked through), a
// node after the nodes of getNodesBefore(). The order of the recursion
//     void append(node) { if (node is visited) return; visit node; for (n : getNodesBefore(node)) append(n); ordered += node; }
// without its stack frame per node, which would overflow the stack on a deep graph.
void
appendUpstreamFirst(const NodePtr& root,
                    const AppInstance* app,
                    std::set<Node*>* visited,
                    NodesList* ordered)
{
    struct Frame
    {
        NodePtr node;
        std::vector<NodePtr> before;
        std::size_t next; // the next node of before to append
    };
    std::vector<Frame> stack;
    const auto enter = [app, visited, &stack](const NodePtr & node) {
        if ( node && (node->getApp().get() == app) && visited->insert( node.get() ).second ) {
            stack.push_back( Frame{node, getNodesBefore(node), 0} );
        }
    };

    enter(root);
    while ( !stack.empty() ) {
        Frame& frame = stack.back();
        if ( frame.next < frame.before.size() ) {
            const NodePtr node = frame.before[frame.next++]; // a copy: enter() may move the frame
            enter(node);
        } else {
            ordered->push_back( std::move(frame.node) );
            stack.pop_back();
        }
    }
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

void
AppInstance::notifyInputsRestored(const NodesList& nodes,
                                  const std::function<bool(const NodePtr&)>& notify)
{
    // The roots: the nodes that no node of nodes reads, then any node they don't reach
    std::set<Node*> toNotify;
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->getApp().get() == this ) {
            toNotify.insert( it->get() );
        }
    }
    NodesList roots;
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( !toNotify.count( it->get() ) ) {
            continue;
        }
        NodesList outputs;
        (*it)->getOutputsWithGroupRedirection(outputs);
        bool isRoot = true;
        for (NodesList::const_iterator o = outputs.begin(); o != outputs.end() && isRoot; ++o) {
            isRoot = !toNotify.count( o->get() );
        }
        if (isRoot) {
            roots.push_back(*it);
        }
    }
    roots.insert( roots.end(), nodes.begin(), nodes.end() );

    std::set<Node*> visited;
    for (NodesList::const_iterator root = roots.begin(); root != roots.end(); ++root) {
        NodesList tree;
        appendUpstreamFirst(*root, this, &visited, &tree);
        ParallelRenderArgsSetterPtr renderArgs;
        for (NodesList::const_iterator it = tree.begin(); it != tree.end(); ++it) {
            if ( !toNotify.count( it->get() ) || !(*it)->wantsInputsRestoredAfterProjectLoad() ) {
                continue;
            }
            if (!renderArgs) {
                renderArgs = (*root)->createRenderArgsForInstanceChanged();
            }
            if ( notify(*it) ) {
                renderArgs.reset();
            }
        }
    }
} // AppInstance::notifyInputsRestored

InputsConnectedInNodeTree_RAII::~InputsConnectedInNodeTree_RAII()
{
    if ( !_keep && !_app->isCreatingNodeTree() ) {
        _app->discardInputsConnectedInNodeTree();
    }
}

void
AppInstance::discardInputsConnectedInNodeTree()
{
    QMutexLocker k(&_imp->creatingGroupMutex);
    if (_imp->_creatingTree == 0) {
        _imp->nodesToNotifyAfterTreeCreation.clear();
    }
}

void
AppInstance::notifyInputsConnectedInNodeTree()
{
    std::vector<NodeWPtr> nodes;
    std::vector<NodeWPtr> created;
    {
        QMutexLocker k(&_imp->creatingGroupMutex);
        if (_imp->_creatingTree > 0) {
            // the outermost tree creation tells them when it ends
            return;
        }
        nodes.swap(_imp->nodesToNotifyAfterTreeCreation);
        created.swap(_imp->nodesCreatedInTree);
    }
    // the tree is created and connected: its nodes don't need the saved options of their menus after the
    // instanceChanged actions below
    struct ForgetSavedChoiceOptions
    {
        const std::vector<NodeWPtr>& nodes;
        ~ForgetSavedChoiceOptions()
        {
            for (std::vector<NodeWPtr>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
                const NodePtr node = it->lock();
                if (node) {
                    node->forgetSavedChoiceOptions();
                }
            }
        }
    } forgetCreated{created}, forgetNotified{nodes};
    if ( nodes.empty() ) {
        return;
    }
    NodesList pending;
    for (std::vector<NodeWPtr>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        const NodePtr node = it->lock();
        if ( node && node->isActivated() && (node->getApp().get() == this) ) {
            pending.push_back(node);
        }
    }
    notifyInputsRestored(pending, [](const NodePtr & node) {
        // the knob changed handlers are called (the project is not loading): a knob that affects the render gives
        // the node a new age, and its hash changes, which the render thread storage of its tree has
        KnobHolder::ValueChanges changes;
        // an exception from a plug-in action must not keep the next nodes from being told
        try {
            KnobHolder::ValueChangesRecorder recorder(&changes);
            node->onInputsRestoredAfterProjectLoad();
        } catch (const std::exception& e) {
            std::cerr << node->getFullyQualifiedName() << ": instanceChanged after the node tree creation failed: "
                      << e.what() << std::endl;
        } catch (...) {
            std::cerr << node->getFullyQualifiedName() << ": instanceChanged after the node tree creation failed"
                      << std::endl;
        }

        return !changes.significant.empty();
    });
}

bool
AppInstance::computeHashAfterNodeTreeCreation(const NodePtr& node)
{
    // On project load, the hashes are computed from the saved knobs ages when the input-related data are refreshed
    // (Node::refreshAllInputRelatedData())
    const bool loadingProject = getProject()->isLoadingProject();
    QMutexLocker k(&_imp->creatingGroupMutex);

    if (_imp->_creatingTree <= 0) {
        return false;
    }
    if (!loadingProject) {
        _imp->nodesToHashAfterTreeCreation.push_back(node);
    }

    return true;
}

void
AppInstance::checkForNewVersion() const
{
    // the latest stable release; a snapshot is also told about a newer weekly build of its platform
    QStringList urls( QString::fromUtf8(NATRON_LATEST_VERSION_URL) );
    const QString weeklyUrl = VersionFeed::weeklyFeedUrl( VersionFeed::weeklyPlatform() );
    if ( ( QString::fromUtf8(NATRON_DEVELOPMENT_STATUS) == QString::fromUtf8(NATRON_DEVELOPMENT_SNAPSHOT) ) &&
         !weeklyUrl.isEmpty() ) {
        urls.push_back(weeklyUrl);
    }
    showNewVersionDialog( findNewVersion(urls, updateCheckTimeoutMs, VersionFeed::runningBuild()) );
}

void
AppInstance::showNewVersionDialog(const VersionFeed& update) const
{
    if ( !update.isValid() ) {
        return;
    }

    const bool snapshot = update.devStatus == QString::fromUtf8(NATRON_DEVELOPMENT_SNAPSHOT);
    QString latest = update.devStatus;
    if (snapshot && update.buildDate > 0) {
        latest += QChar::fromLatin1(' ') + QString::number(update.buildDate);
    }
    // the page of natron-weekly starts with the links to the latest weekly build of each platform
    const QString site = snapshot ? QString::fromUtf8("github.com/NatronGitHub/Natron/releases/tag/natron-weekly") :
                         QString::fromUtf8("natrongithub.github.io");
    const QString url = snapshot ? QString::fromUtf8("https://") + site :
                        QString::fromUtf8("https://natrongithub.github.io/#download");
    const QString link = QString::fromUtf8("<a href=\"%1\">%2</a>").arg(url, site);
    const QString popen = QString::fromUtf8("<p>");
    const QString pclose = QString::fromUtf8("</p>");
    QString text =  popen
                    + tr("Updates for %1 are now available for download.")
                    .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) )
                    + pclose
                    + popen
                    + tr("You are currently using %1 version %2 - %3.")
                    .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) )
                    .arg( QString::fromUtf8(NATRON_VERSION_STRING) )
                    .arg( QString::fromUtf8(NATRON_DEVELOPMENT_STATUS) )
                    + pclose
                    + popen
                    + tr("The latest version of %1 is version %4 - %5.")
                    .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) )
                    .arg(update.softwareVersion)
                    .arg(latest)
                    + pclose
                    + popen
                    + tr("You can download it from %1.")
                    .arg(link)
                    + pclose;
    Dialogs::informationDialog( tr("New version").toStdString(), text.toStdString(), true );
}

VersionFeed
AppInstance::findNewVersion(const QStringList& urls,
                            int timeoutMs,
                            const VersionFeed& running) const
{
    VersionFeed newest;
    QElapsedTimer elapsed;
    elapsed.start();
    for (const QString& url : urls) {
        // one wait of timeoutMs at most in all: without network, the launch waits once
        const qint64 left = timeoutMs - elapsed.elapsed();
        if (left <= 0) {
            break;
        }
        VersionFeed feed;
        downloadVersionFeed(url, static_cast<int>(left), &feed);
        if ( feed.isNewerThan(running) && ( !newest.isValid() || feed.isNewerThan(newest) ) ) {
            newest = feed;
        }
    }

    return newest;
}

bool
AppInstance::checkForNewVersion(const QString& url,
                                int timeoutMs) const
{
    VersionFeed feed;
    const bool answered = downloadVersionFeed(url, timeoutMs, &feed);
    if ( feed.isNewerThan( VersionFeed::runningBuild() ) ) {
        showNewVersionDialog(feed);
    }

    return answered;
}

bool
AppInstance::downloadVersionFeed(const QString& url,
                                 int timeoutMs,
                                 VersionFeed* feed) const
{
    // deleted at the end of the check, with its reply
    std::unique_ptr<FileDownloader> downloader = std::make_unique<FileDownloader>(QUrl(url), false);
    QNetworkReply* reply = downloader->getReply();

    // read while the downloader lives; disconnected below (its context is this app)
    FileDownloader* const d = downloader.get();
    QObject::connect(d, &FileDownloader::downloaded, this, [d, feed]() {
        *feed = VersionFeed::parse( d->downloadedData() );
    });

    if ( !reply->isFinished() ) {
        // make the call blocking, for timeoutMs at most: without an answer (no network, a server or a firewall that
        // does not answer), the launch goes on
        AppManager::NestedEventLoopRAII nestedLoop; // natron.quit() waits for the end of this loop
        QEventLoop loop;
        QTimer timeout;
        timeout.setSingleShot(true);
        QObject::connect( &timeout, SIGNAL(timeout()), &loop, SLOT(quit()) );
        // (an error is followed by finished(); quitting on the error, before the reply finished, would abort it)
        QObject::connect( reply, SIGNAL(finished()), &loop, SLOT(quit()) );
        timeout.start(timeoutMs);
        loop.exec();
    }

    const bool answered = reply->isFinished();
    // no slot of this app is called once the check ended: abort() emits the signals of the reply
    QObject::disconnect(downloader.get(), nullptr, this, nullptr);
    if (!answered) {
        reply->abort();
    }

    return answered;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// the order of the release statuses of a version: 0 for the others (Devel, Snapshot, unknown)
int
releaseStatusRank(const QString& status)
{
    if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_ALPHA) ) {
        return 1;
    } else if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_BETA) ) {
        return 2;
    } else if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_RELEASE_CANDIDATE) ) {
        return 3;
    } else if ( status == QString::fromUtf8(NATRON_DEVELOPMENT_RELEASE_STABLE) ) {
        return 4;
    }

    return 0;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

VersionFeed
VersionFeed::parse(const QByteArray& bytes)
{
    QString extractedFileVersionStr, extractedSoftwareVersionStr, extractedDevStatusStr, extractedBuildNumberStr;
    QString extractedBuildDateStr, extractedCommitStr;
    QString fileVersionTag( QString::fromUtf8("File version: ") );
    QString softwareVersionTag( QString::fromUtf8("Software version: ") );
    QString devStatusTag( QString::fromUtf8("Development status: ") );
    QString buildNumberTag( QString::fromUtf8("Build number: ") );
    QString buildDateTag( QString::fromUtf8("Build date: ") );
    QString commitTag( QString::fromUtf8("Git commit: ") );
    QString data( QString::fromUtf8(bytes) );
    QTextStream ts(&data);
    // the value after the tag, up to the first space
    auto extract = [](const QString & line, const QString & tag, QString * value) {
        int i = tag.size();
        while ( i < line.size() && !line.at(i).isSpace() ) {
            value->push_back( line.at(i) );
            ++i;
        }
    };

    while ( !ts.atEnd() ) {
        QString line = ts.readLine();
        if ( line.startsWith( QChar::fromLatin1('#') ) || line.startsWith( QChar::fromLatin1('\n') ) ) {
            continue;
        }

        if ( line.startsWith(fileVersionTag) ) {
            extract(line, fileVersionTag, &extractedFileVersionStr);
        } else if ( line.startsWith(softwareVersionTag) ) {
            extract(line, softwareVersionTag, &extractedSoftwareVersionStr);
        } else if ( line.startsWith(devStatusTag) ) {
            extract(line, devStatusTag, &extractedDevStatusStr);
        } else if ( line.startsWith(buildNumberTag) ) {
            extract(line, buildNumberTag, &extractedBuildNumberStr);
        } else if ( line.startsWith(buildDateTag) ) {
            extract(line, buildDateTag, &extractedBuildDateStr);
        } else if ( line.startsWith(commitTag) ) {
            extract(line, commitTag, &extractedCommitStr);
        }
    }

    VersionFeed feed;
    if ( extractedFileVersionStr.isEmpty() || (extractedFileVersionStr.toInt() < NATRON_LAST_VERSION_FILE_VERSION) ) {
        //The file cannot be decoded here
        return feed;
    }

    QStringList versionDigits = extractedSoftwareVersionStr.split( QChar::fromLatin1('.') );

    ///we only understand 3 digits formed version numbers
    if (versionDigits.size() != 3) {
        return feed;
    }

    int digits[3];
    for (int i = 0; i < 3; ++i) {
        bool ok = false;
        digits[i] = versionDigits[i].toInt(&ok);
        if ( !ok || (digits[i] < 0) ) {
            return feed;
        }
    }
    // the dialog shows the status: only the known ones
    if ( (releaseStatusRank(extractedDevStatusStr) == 0) &&
         ( extractedDevStatusStr != QString::fromUtf8(NATRON_DEVELOPMENT_SNAPSHOT) ) ) {
        return feed;
    }

    feed.softwareVersion = extractedSoftwareVersionStr;
    feed.versionEncoded = NATRON_VERSION_ENCODE(digits[0], digits[1], digits[2]);
    feed.devStatus = extractedDevStatusStr;
    feed.buildNumber = extractedBuildNumberStr.toInt();
    feed.buildDate = extractedBuildDateStr.toInt(); // 0 if missing or not a number
    feed.commit = extractedCommitStr;

    return feed;
}

VersionFeed
VersionFeed::runningBuild()
{
    VersionFeed feed;
    feed.softwareVersion = QString::fromUtf8(NATRON_VERSION_STRING);
    feed.versionEncoded = NATRON_VERSION_ENCODED;
    feed.devStatus = QString::fromUtf8(NATRON_DEVELOPMENT_STATUS);
    feed.buildNumber = NATRON_BUILD_NUMBER;
#ifdef NATRON_BUILD_DATE
    feed.buildDate = NATRON_BUILD_DATE; // CMake's NATRON_BUILD_DATE (YYYYMMDD), set by the snapshot builds
#endif
    feed.commit = QString::fromUtf8(GIT_COMMIT);

    return feed;
}

QString
VersionFeed::weeklyPlatform(const QString& os,
                            const QString& cpu)
{
    if ( ( os != QString::fromUtf8("Linux") ) && ( os != QString::fromUtf8("macOS") ) &&
         ( os != QString::fromUtf8("Windows") ) ) {
        return QString();
    }
    if ( cpu == QString::fromUtf8("x86_64") ) {
        return os + QString::fromUtf8("-x86_64");
    } else if ( cpu == QString::fromUtf8("arm64") ) {
        // the Linux packages name it as uname -m does
        return os + ( os == QString::fromUtf8("Linux") ? QString::fromUtf8("-aarch64") : QString::fromUtf8("-arm64") );
    }

    return QString();
}

QString
VersionFeed::weeklyPlatform()
{
#if defined(Q_OS_MACOS)
    const QString os = QString::fromUtf8("macOS");
#elif defined(Q_OS_WIN)
    const QString os = QString::fromUtf8("Windows");
#elif defined(Q_OS_LINUX)
    const QString os = QString::fromUtf8("Linux");
#else
    const QString os; // no weekly package
#endif

    return weeklyPlatform( os, QSysInfo::buildCpuArchitecture() );
}

QString
VersionFeed::weeklyFeedUrl(const QString& platform)
{
    if ( platform.isEmpty() ) {
        return QString();
    }

    return QString::fromUtf8(NATRON_WEEKLY_FEEDS_URL "LATEST_WEEKLY-") + platform + QString::fromUtf8(".txt");
}

bool
VersionFeed::isNewerThan(const VersionFeed& other) const
{
    if ( !isValid() || !other.isValid() ) {
        return false;
    }
    if (versionEncoded != other.versionEncoded) {
        return versionEncoded > other.versionEncoded;
    }
    const QString snapshotStatus = QString::fromUtf8(NATRON_DEVELOPMENT_SNAPSHOT);
    const bool snapshot = devStatus == snapshotStatus;
    const bool otherSnapshot = other.devStatus == snapshotStatus;
    if (snapshot || otherSnapshot) {
        // a snapshot, and a snapshot or a release of the same version: the later one
        if ( !commit.isEmpty() && (commit == other.commit) ) {
            return false;
        }
        if ( (buildDate > 0) && (other.buildDate > 0) ) {
            return buildDate > other.buildDate;
        }

        // without both dates, only a release is newer than a snapshot of its version
        return !snapshot && otherSnapshot && releaseStatusRank(devStatus) > 0;
    }
    const int rank = releaseStatusRank(devStatus);
    const int otherRank = releaseStatusRank(other.devStatus);
    if ( (rank == 0) || (otherRank == 0) ) {
        // Devel, or not understood
        return false;
    }
    if (rank != otherRank) {
        return rank > otherRank;
    }

    // RC 2 after RC 1 (a release and its feed have the build number 0)
    return buildNumber > other.buildNumber;
}

void
AppInstance::getWritersWorkForCL(const CLArgs& cl,
                                 std::list<AppInstance::RenderWork>& requests)
{
    const std::list<CLArgs::WriterArg>& writers = cl.getWriterArgs();

    for (std::list<CLArgs::WriterArg>::const_iterator it = writers.begin(); it != writers.end(); ++it) {
        NodePtr writerNode;
        if (!it->mustCreate) {
            std::string writerName = it->name.toStdString();
            writerNode = getNodeByFullySpecifiedName(writerName);

            if (!writerNode) {
                QString s = tr("%1 does not belong to the project file. Please enter a valid Write node script-name.").arg(it->name);
                throw std::invalid_argument( s.toStdString() );
            } else {
                if ( !writerNode->isOutputNode() ) {
                    QString s = tr("%1 is not an output node! It cannot render anything.").arg(it->name);
                    throw std::invalid_argument( s.toStdString() );
                }
            }

            if ( !it->filename.isEmpty() ) {
                KnobIPtr fileKnob = writerNode->getKnobByName(kOfxImageEffectFileParamName);
                if (fileKnob) {
                    KnobOutputFile* outFile = dynamic_cast<KnobOutputFile*>( fileKnob.get() );
                    if (outFile) {
                        outFile->setValue( it->filename.toStdString() );
                    }
                }
            }
        } else {
            CreateNodeArgs args(PLUGINID_NATRON_WRITE, getProject());
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
            args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
            writerNode = createWriter( it->filename.toStdString(), args );
            if (!writerNode) {
                throw std::runtime_error( tr("Failed to create writer for %1.").arg(it->filename).toStdString() );
            }

            //Connect the writer to the corresponding Output node input
            NodePtr output = getProject()->getNodeByFullySpecifiedName( it->name.toStdString() );
            if (!output) {
                throw std::invalid_argument( tr("%1 is not the name of a valid Output node of the script").arg(it->name).toStdString() );
            }
            GroupOutput* isGrpOutput = dynamic_cast<GroupOutput*>( output->getEffectInstance().get() );
            if (!isGrpOutput) {
                throw std::invalid_argument( tr("%1 is not the name of a valid Output node of the script").arg(it->name).toStdString() );
            }
            NodePtr outputInput = output->getRealInput(0);
            if (outputInput) {
                writerNode->connectInput(outputInput, 0);
            }
        }

        assert(writerNode);
        OutputEffectInstance* effect = dynamic_cast<OutputEffectInstance*>( writerNode->getEffectInstance().get() );

        if ( cl.hasFrameRange() ) {
            const std::list<std::pair<int, std::pair<int, int> > >& frameRanges = cl.getFrameRanges();
            for (std::list<std::pair<int, std::pair<int, int> > >::const_iterator it2 = frameRanges.begin(); it2 != frameRanges.end(); ++it2) {
                AppInstance::RenderWork r( effect, it2->second.first, it2->second.second, it2->first, cl.areRenderStatsEnabled() );
                r.mipMapLevel = cl.getRenderMipmapLevel();
                requests.push_back(r);
            }
        } else {
            AppInstance::RenderWork r( effect, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), std::numeric_limits<int>::min(), cl.areRenderStatsEnabled() );
            r.mipMapLevel = cl.getRenderMipmapLevel();
            requests.push_back(r);
        }
    }
} // AppInstance::getWritersWorkForCL

void
AppInstancePrivate::executeCommandLinePythonCommands(const CLArgs& args)
{
    const std::list<std::string>& commands = args.getPythonCommands();

    for (std::list<std::string>::const_iterator it = commands.begin(); it != commands.end(); ++it) {
        std::string err;
        std::string output;
        bool ok  = NATRON_PYTHON_NAMESPACE::interpretPythonScript(*it, &err, &output);
        if (!ok) {
            const QString sp( QString::fromUtf8(" ") );
            QString m = tr("Failed to execute the following Python command:") + sp +
                        QString::fromUtf8( it->c_str() ) + sp +
                        tr("Error:") + sp +
                        QString::fromUtf8( err.c_str() );
            throw std::runtime_error( m.toStdString() );
        } else if ( !output.empty() ) {
            std::cout << output << std::endl;
        }
    }
}

void
AppInstance::executeCommandLinePythonCommands(const CLArgs& args)
{
    _imp->executeCommandLinePythonCommands(args);
}

void
AppInstance::load(const CLArgs& cl,
                  bool makeEmptyInstance)
{
    // Initialize the knobs of the project before loading anything else.
    assert(!_imp->_currentProject); // < This function may only be called once per AppInstance
    _imp->_currentProject = Project::create( shared_from_this() );
    _imp->_currentProject->initializeKnobsPublic();

    loadInternal(cl, makeEmptyInstance);
}

void
AppInstance::loadInternal(const CLArgs& cl,
                          bool makeEmptyInstance)
{
    try {
        declareCurrentAppVariable_Python();
    } catch (const std::exception& e) {
        throw std::runtime_error( e.what() );
    }

    if (makeEmptyInstance) {
        return;
    }

    executeCommandLinePythonCommands(cl);

    QString exportDocPath = cl.getExportDocsPath();
    if ( !exportDocPath.isEmpty() ) {
        exportDocs(exportDocPath);

        return;
    }

    ///if the app is a background project autorun and the project name is empty just throw an exception.
    if ( ( (appPTR->getAppType() == AppManager::eAppTypeBackgroundAutoRun) ||
           ( appPTR->getAppType() == AppManager::eAppTypeBackgroundAutoRunLaunchedFromGui) ) ) {
        const QString& scriptFilename =  cl.getScriptFilename();

        if ( scriptFilename.isEmpty() ) {
            // cannot start a background process without a file
            throw std::invalid_argument( tr("Project file name is empty.").toStdString() );
        }


        QFileInfo info(scriptFilename);
        if ( !info.exists() ) {
            throw std::invalid_argument( tr("%1: No such file.").arg(scriptFilename).toStdString() );
        }

        // sys.exit() in the script finalizes Python: close the projects before (#1253)
        appPTR->registerCloseProjectsAtPythonExit();

        std::list<AppInstance::RenderWork> writersWork;


        if ( Project::isProjectFile( info.absoluteFilePath() ) ) {
            ///Load the project (a .ntp file, or a project saved as a Python script)
            if ( !_imp->_currentProject->loadProject( info.path(), info.fileName() ) ) {
                throw std::invalid_argument( tr("Project file loading failed.").toStdString() );
            }
        } else if ( Project::hasPythonFileExtension( info.fileName() ) ) {
            ///Load the python script
            // A Python error stops the run, so that the exit status is not 0 (#1276)
            if ( !loadPythonScript(info) ) {
                throw std::invalid_argument( tr("%1: Python script failed.").arg(scriptFilename).toStdString() );
            }
        } else {
            throw std::invalid_argument( tr("%1 only accepts python scripts or .ntp project files.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ).toStdString() );
        }

        // exec the python script specified via --onload
        const QString& extraOnProjectCreatedScript = cl.getDefaultOnProjectLoadedScript();
        if ( !extraOnProjectCreatedScript.isEmpty() ) {
            QFileInfo cbInfo(extraOnProjectCreatedScript);
            if ( cbInfo.exists() ) {
                if ( !loadPythonScript(cbInfo) ) {
                    throw std::invalid_argument( tr("%1: Python script failed.").arg(extraOnProjectCreatedScript).toStdString() );
                }
            }
        }


        // --upgrade-nodes: the nodes are upgraded and the project saved, nothing renders
        const QString& upgradedPath = cl.getUpgradeNodesPath();
        if ( !upgradedPath.isEmpty() ) {
            if ( appPTR->isQuitRequested() ) {
                return;
            }
            for (const NodeUpgradeResult& result : upgradeNodesToLatestMajors( getProject() )) {
                std::cout << describeNodeUpgrade(result).toStdString() << std::endl;
            }
            const QFileInfo upgraded(upgradedPath);
            QString savedPath;
            if ( !getProject()->saveProject(upgraded.path() + QLatin1Char('/'), upgraded.fileName(), &savedPath) ) {
                throw std::invalid_argument( tr("%1: the upgraded project could not be saved.").arg(upgradedPath).toStdString() );
            }
            std::cout << tr("The upgraded project is saved as %1.").arg(savedPath).toStdString() << std::endl;

            return;
        }

        getWritersWorkForCL(cl, writersWork);


        ///Set reader parameters if specified from the command-line
        const std::list<CLArgs::ReaderArg>& readerArgs = cl.getReaderArgs();
        for (std::list<CLArgs::ReaderArg>::const_iterator it = readerArgs.begin(); it != readerArgs.end(); ++it) {
            std::string readerName = it->name.toStdString();
            NodePtr readNode = getNodeByFullySpecifiedName(readerName);

            if (!readNode) {
                std::string exc( tr("%1 does not belong to the project file. Please enter a valid Read node script-name.").arg( QString::fromUtf8( readerName.c_str() ) ).toStdString() );
                throw std::invalid_argument(exc);
            } else {
                if ( !readNode->getEffectInstance()->isReader() ) {
                    std::string exc( tr("%1 is not a Read node! It cannot render anything.").arg( QString::fromUtf8( readerName.c_str() ) ).toStdString() );
                    throw std::invalid_argument(exc);
                }
            }

            if ( it->filename.isEmpty() ) {
                std::string exc( tr("%1: Filename specified is empty but [-i] or [--reader] was passed to the command-line.").arg( QString::fromUtf8( readerName.c_str() ) ).toStdString() );
                throw std::invalid_argument(exc);
            }
            KnobIPtr fileKnob = readNode->getKnobByName(kOfxImageEffectFileParamName);
            if (fileKnob) {
                KnobFile* outFile = dynamic_cast<KnobFile*>( fileKnob.get() );
                if (outFile) {
                    outFile->setValue( it->filename.toStdString() );
                }
            }
        }

        // Set the Proxy Files given on the command line (--proxy-file), after the Files of -w, whose change may
        // replace the encoder of a Write node
        const std::list<CLArgs::ProxyFileArg>& proxyFileArgs = cl.getProxyFileArgs();
        for (std::list<CLArgs::ProxyFileArg>::const_iterator it = proxyFileArgs.begin(); it != proxyFileArgs.end(); ++it) {
            const NodePtr writerNode = getNodeByFullySpecifiedName( it->name.toStdString() );
            if (!writerNode) {
                throw std::invalid_argument( tr("%1 does not belong to the project file. Please enter a valid Write node script-name.").arg(it->name).toStdString() );
            }
            if ( !writerNode->isOutputNode() ) {
                throw std::invalid_argument( tr("%1 is not an output node! It cannot render anything.").arg(it->name).toStdString() );
            }
            // any string parameter, as getSequenceNameFromWriter() reads it
            KnobStringBase* proxyKnob = dynamic_cast<KnobStringBase*>( writerNode->getKnobByName(kOfxImageEffectProxyParamName).get() );
            if (!proxyKnob) {
                throw std::invalid_argument( tr("%1 has no Proxy File parameter: it cannot render at a render scale.").arg(it->name).toStdString() );
            }
            proxyKnob->setValue( it->filename.toStdString() );
        }

        ///launch renders, unless natron.quit() was called by one of the scripts above
        if ( appPTR->isQuitRequested() ) {
            return;
        }
        if ( !writersWork.empty() ) {
            startWritersRendering(false, writersWork);
        } else {
            std::list<std::string> writers;
            startWritersRenderingFromNames( cl.areRenderStatsEnabled(), false, writers, cl.getFrameRanges(), cl.getRenderMipmapLevel() );
        }
    } else if (appPTR->getAppType() == AppManager::eAppTypeInterpreter) {
        // sys.exit() in the script, or Py_Main(), finalizes Python: close the projects before (#1253)
        appPTR->registerCloseProjectsAtPythonExit();
        // A script that is missing or raises an exception makes the exit status 1, unless natron.quit() or the
        // prompt sets another one; the interpreter still starts, so that the error can be inspected (#2371)
        const QString& scriptFilename = cl.getScriptFilename();
        QFileInfo info(scriptFilename);
        if ( info.exists() ) {
            if ( Project::isProjectFile( info.absoluteFilePath() ) ) {
                if ( !_imp->_currentProject->loadProject( info.path(), info.fileName() ) ) {
                    throw std::invalid_argument( tr("Project file loading failed.").toStdString() );
                }
            } else if ( Project::hasPythonFileExtension( info.fileName() ) ) {
                if ( !loadPythonScript(info) ) {
                    appPTR->setInterpreterScriptFailed();
                }
            }
        } else if ( !scriptFilename.isEmpty() ) {
            Dialogs::errorDialog( NATRON_APPLICATION_NAME, tr("%1: No such file.").arg(scriptFilename).toStdString(), false );
            appPTR->setInterpreterScriptFailed();
        }

        // exec the python script specified via --onload
        const QString& extraOnProjectCreatedScript = cl.getDefaultOnProjectLoadedScript();
        if ( !extraOnProjectCreatedScript.isEmpty() ) {
            QFileInfo cbInfo(extraOnProjectCreatedScript);
            if ( cbInfo.exists() && !loadPythonScript(cbInfo) ) {
                appPTR->setInterpreterScriptFailed();
            }
        }


        // natron.quit() called by one of the scripts above ends the session
        if ( !appPTR->isQuitRequested() ) {
            appPTR->launchPythonInterpreter();
        }
    } else {
        execOnProjectCreatedCallback();

        // exec the python script specified via --onload
        const QString& extraOnProjectCreatedScript = cl.getDefaultOnProjectLoadedScript();
        if ( !extraOnProjectCreatedScript.isEmpty() ) {
            QFileInfo cbInfo(extraOnProjectCreatedScript);
            if ( cbInfo.exists() ) {
                loadPythonScript(cbInfo);
            }
        }
    }
} // AppInstance::load

NATRON_NAMESPACE_ANONYMOUS_ENTER

// A new Python dictionary, released with the GIL taken when it goes out of scope, even through an exception
// (C++ Core Guidelines R.1). get() is null if it could not be created.
PythonObjectRef
newPythonDictionary()
{
    PythonGILLocker pgl;
    PythonObjectRef dict( PyDict_New() ); // a new reference

    if ( !dict.get() ) {
        PyErr_Clear();
    }

    return dict;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

namespace {
// The scope of a script that creates nodes (a Python project, a PyPlug, a toolset, a script that loadPythonScript()
// runs as a group), declared before its FlagIncrementer of _creatingGroup, so that it ends after it, also on an early
// return. When the outermost one ends: the nodes whose handlers didn't derive the states of their masks and layers
// while the scripts ran (Node::onEffectKnobValueChanged()) get them from their final values, where the scripts didn't
// set them (Node::refreshStatesDerivedFromSelectors(), #3026).
class RefreshStatesNotDerived_RAII
{
    AppInstancePrivate* const _imp;

public:
    explicit RefreshStatesNotDerived_RAII(AppInstancePrivate* imp)
        : _imp(imp)
    {
    }

    RefreshStatesNotDerived_RAII(const RefreshStatesNotDerived_RAII&) = delete;
    RefreshStatesNotDerived_RAII& operator=(const RefreshStatesNotDerived_RAII&) = delete;

    // a destructor doesn't throw (C.36, C.37)
    ~RefreshStatesNotDerived_RAII()
    {
        {
            QMutexLocker k(&_imp->creatingGroupMutex);
            if (_imp->_creatingGroup > 0) {
                return; // within another script, which does it when it ends
            }
        }
        std::vector<NodeWPtr> nodes;
        nodes.swap(_imp->nodesWithStatesNotDerived);
        std::set<KnobIWPtr, std::owner_less<KnobIWPtr> > knobs;
        knobs.swap(_imp->knobsWithStateSetByScript);
        std::set<const Node*> done;
        for (const NodeWPtr& weak : nodes) {
            const NodePtr node = weak.lock();
            if ( !node || !done.insert( node.get() ).second ) {
                continue;
            }
            // each node in turn: one that throws doesn't keep the others from theirs
            try {
                node->refreshStatesDerivedFromSelectors([&knobs](const KnobIPtr & knob) {
                    return knobs.count(knob) > 0;
                });
            } catch (const std::exception& e) {
                qDebug() << "refreshStatesDerivedFromSelectors():" << node->getScriptName_mt_safe().c_str() << e.what();
            } catch (...) {
                qDebug() << "refreshStatesDerivedFromSelectors():" << node->getScriptName_mt_safe().c_str() << "unknown exception";
            }
        }
    }
};

// Sets *flag to value while it lives, then gives it back the value it had (nested scripts)
class ScopedFlag
{
    std::atomic<bool>* _flag;
    const bool _saved;

public:

    ScopedFlag(std::atomic<bool>* flag,
               bool value)
        : _flag(flag)
        , _saved(*flag)
    {
        *_flag = value;
    }

    ScopedFlag(const ScopedFlag&) = delete;
    ScopedFlag& operator=(const ScopedFlag&) = delete;

    ~ScopedFlag()
    {
        *_flag = _saved;
    }
};

// The version of the PyPlug exporter of Natron 2.6, the first one whose PyPlugs are files of Natron 2.6 (Natron 2.5
// wrote 10)
const int kPyPlugExporterVersionNatron26 = 11;

// The version N of the exporter that wrote the PyPlug (or toolset) file, from its line "# This file was automatically
// generated by Natron PyPlug exporter version N." (Natron 2.5 wrote 10, Natron 2.6 kPyPlugExporterVersionNatron26 or
// more); -1 for a PyPlug written by hand, which has none
int
pyPlugExporterVersion(const QString& filePath)
{
    QFile file(filePath);
    if ( !file.open(QIODevice::ReadOnly | QIODevice::Text) ) {
        return -1;
    }
    const QByteArray prefix(NATRON_PYPLUG_GENERATED NATRON_APPLICATION_NAME " PyPlug exporter version ");
    // the line follows the coding, the "DO NOT EDIT" and the magic lines (NodeCollection::exportGroupToPython())
    for (int i = 0; i < 10 && !file.atEnd(); ++i) {
        const QByteArray line = file.readLine();
        if ( line.startsWith(prefix) ) {
            int end = prefix.size();
            while ( (end < line.size()) && std::isdigit( static_cast<unsigned char>(line[end]) ) ) {
                ++end;
            }

            return line.mid( prefix.size(), end - prefix.size() ).toInt();
        }
    }

    return -1;
}

// While it lives, the script of a PyPlug whose exporter wrote exporterVersion (pyPlugExporterVersion()) runs with the
// rules of the Natron that exported it, and those of the outer script come back after it (nested PyPlugs): the
// callbacks that a PyPlug exported by Natron 2.6 or later sets must be function names (runningScriptOfNatron26File),
// and the nodes of a PyPlug that an older Natron (2.5) exported get the values that it gave them where it doesn't set
// them (creatingPyPlugExportedBefore26, createNodeInternal()). A PyPlug written by hand (-1) gets neither.
class PyPlugExporterRules
{
    const ScopedFlag _natron26File;
    const ScopedFlag _pyPlugBefore26;

public:

    PyPlugExporterRules(std::atomic<bool>* runningScriptOfNatron26File,
                        std::atomic<bool>* creatingPyPlugExportedBefore26,
                        int exporterVersion)
        : _natron26File(runningScriptOfNatron26File, exporterVersion >= kPyPlugExporterVersionNatron26)
        , _pyPlugBefore26( creatingPyPlugExportedBefore26, (exporterVersion >= 0) && (exporterVersion < kPyPlugExporterVersionNatron26) )
    {
    }
};
} // anonymous namespace

bool
AppInstance::addNodeWithStatesNotDerived(const NodePtr& node)
{
    if ( !node || ( QThread::currentThread() != qApp->thread() ) ) {
        return false;
    }
    _imp->nodesWithStatesNotDerived.push_back(node);

    return true;
}

bool
AppInstance::loadPythonScript(const QFileInfo& file)
{
    // a directory name may contain quotes or backslashes (#2785)
    const std::string addToPythonPath = "sys.path.append(" +
                                        NATRON_PYTHON_NAMESPACE::pythonStringLiteral( file.path() ).toStdString() + ")\n";

    std::string err;
    bool ok  = NATRON_PYTHON_NAMESPACE::interpretPythonScript(addToPythonPath, &err, 0);
    assert(ok);
    if (!ok) {
        throw std::runtime_error("AppInstance::loadPythonScript(" + file.path().toStdString() + "): interpretPythonScript(" + addToPythonPath + " failed!");
    }

    std::string s = "app = app1\n";
    ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(s, &err, 0);
    assert(ok);
    if (!ok) {
        throw std::runtime_error("AppInstance::loadPythonScript(" + file.path().toStdString() + "): interpretPythonScript(" + s + " failed!");
    }

    QFile f( file.absoluteFilePath() );
    if ( !f.open(QIODevice::ReadOnly) ) {
        return false;
    }
    QTextStream ts(&f);
    QString content = ts.readAll();
    bool hasCreateInstance = content.contains( QString::fromUtf8("def createInstance") );
    /*
       The old way of doing it was

        QString hasCreateInstanceScript = QString("import sys\n"
        "import %1\n"
        "ret = True\n"
        "if not hasattr(%1,\"createInstance\") or not hasattr(%1.createInstance,\"__call__\"):\n"
        "    ret = False\n").arg(filename);


        ok = interpretPythonScript(hasCreateInstanceScript.toStdString(), &err, 0);


       which is wrong because it will try to import the script first.
       But we in the case of regular scripts, we allow the user to access externally declared variables such as "app", "app1" etc...
       and this would not be possible if the script was imported. Importing the module would then fail because it could not
       find the variables and the script could not be executed.
     */

    if (hasCreateInstance) {
        QString moduleName = file.fileName();
        int lastDotPos = moduleName.lastIndexOf( QChar::fromLatin1('.') );
        if (lastDotPos != -1) {
            moduleName = moduleName.left(lastDotPos);
        }

        // Load the module from this file, not by its name (#2785): the file name need not be a valid module name
        // (my-script.py), and the first module of that name on sys.path may be another one (from the standard
        // library, or a PyPlug). As after "import <name>", the module is in sys.modules and in __main__ under that
        // name, and a later load of the same file reuses it: its top-level code runs once per process. The name is
        // not taken in sys.modules when it is already another module's (os.py must not replace the os module, nor
        // sys.py the built-in sys, which has no __file__): such a script runs again at each load. Nor in __main__
        // when it is another variable there (app.py must not replace app). SourceFileLoader, so that a script whose
        // name doesn't end with .py loads too. The loader's own variables go into a dictionary of their own.
        const std::string name = NATRON_PYTHON_NAMESPACE::pythonStringLiteral(moduleName).toStdString();
        std::stringstream ss;
        ss << "import importlib.machinery, importlib.util, sys\n"
           << "name = " << name << "\n"
           << "path = " << NATRON_PYTHON_NAMESPACE::pythonStringLiteral( file.absoluteFilePath() ).toStdString() << "\n"
           << "module = sys.modules.get(name)\n"
           << "register = name not in sys.modules or getattr(module, '__file__', None) == path\n"
           << "if not register or module is None:\n"
           << "    spec = importlib.util.spec_from_loader(name, importlib.machinery.SourceFileLoader(name, path))\n"
           << "    module = importlib.util.module_from_spec(spec)\n"
           << "    if register:\n"
           << "        sys.modules[name] = module\n"
           << "    try:\n"
           << "        spec.loader.exec_module(module)\n"
           << "    except BaseException:\n"
           << "        if register:\n"
           // the name was free: nothing to put back
           << "            sys.modules.pop(name, None)\n"
           << "        raise\n"
           << "if register and (name not in globals() or getattr(globals()[name], '__file__', None) == path):\n"
           << "    globals()[name] = module\n"
           << "module.createInstance(app, app)\n";

        {
            // Declared before createNodeTree, so that the previews are refreshed once the tree is created.
            RefreshPreviewsOfCreatedNodes_RAII refreshPreviews( shared_from_this(), getProject() );
            const RefreshStatesNotDerived_RAII refreshStates( _imp.get() );
            {
                std::string output;
                FlagIncrementer flag(&_imp->_creatingGroup, &_imp->creatingGroupMutex);
                InputsConnectedInNodeTree_RAII inputsConnected(this);
                CreatingNodeTreeFlag_RAII createNodeTree( shared_from_this() );
                const PythonObjectRef locals = newPythonDictionary();
                if ( !locals.get() ) {
                    return false;
                }
                // a PyPlug given as the script runs its script and the createInstanceExt() of its extension module
                // with the rules of its exporter, as an installed one (createNodeFromPythonModule())
                const PyPlugExporterRules exporterRules( &_imp->runningScriptOfNatron26File, &_imp->creatingPyPlugExportedBefore26,
                                                         pyPlugExporterVersion( file.absoluteFilePath() ) );
                const bool created = NATRON_PYTHON_NAMESPACE::interpretPythonScript(ss.str(), &err, &output, NULL, locals.get() );
                if (!created) {
                    if ( !err.empty() ) {
                        Dialogs::errorDialog(tr("Python").toStdString(), err);
                    }

                    return false;
                } else {
                    inputsConnected.keep(); // told by forceComputeInputDependentDataOnAllTrees() below
                    if ( !output.empty() ) {
                        if ( appPTR->isBackground() ) {
                            std::cout << output << std::endl;
                        } else {
                            appendPlainTextToScriptEditor(output);
                        }
                    }
                }
            } // CreatingNodeTreeFlag_RAII createNodeTree: the hashes of the new nodes are computed

            // after the tree creation, which skips the refresh of every node (Node::refreshInputRelatedDataRecursiveInternal())
            getProject()->forceComputeInputDependentDataOnAllTrees();
        } // RefreshPreviewsOfCreatedNodes_RAII refreshPreviews
    } else {
        // Its failure is given by its result, not by what it or other code wrote to sys.stderr; its output
        // goes to the Script Editor (#1489)
        std::string error;
        if ( !NATRON_PYTHON_NAMESPACE::runPythonScriptFile(content.toStdString(), &error, 0) ) {
            QString message( QString::fromUtf8("Failed to load ") );
            message.append( file.absoluteFilePath() );
            message.append( QString::fromUtf8(": ") );
            message.append( QString::fromUtf8( error.c_str() ) );
            if ( appPTR->isBackground() ) {
                // sys.stderr is not captured: on stderr, where PyErr_Print() printed the traceback before #1489
                std::cerr << message.toStdString() << std::endl;
            } else {
                appendPlainTextToScriptEditor( message.toStdString() );
            }

            return false;
        }
    }

    return true;
} // AppInstance::loadPythonScript

NATRON_NAMESPACE_ANONYMOUS_ENTER

// Installs the record of the knobs that a Python project's script sets (AppInstance::recordKnobSetByProjectScript())
// and of the Read and Write nodes that it creates (ProjectScriptRecord) while it exists, and the outer ones after it
class KnobsSetByScriptScope
{
    KnobsSetByScript** _installed;
    KnobsSetByScript* const _outer;
    ProjectScriptRecord** _installedRecord;
    ProjectScriptRecord* const _outerRecord;

public:

    KnobsSetByScriptScope(KnobsSetByScript** installed,
                          KnobsSetByScript* knobs,
                          ProjectScriptRecord** installedRecord,
                          ProjectScriptRecord* record)
        : _installed(installed)
        , _outer(*installed)
        , _installedRecord(installedRecord)
        , _outerRecord(*installedRecord)
    {
        *_installed = knobs;
        *_installedRecord = record;
    }

    ~KnobsSetByScriptScope()
    {
        *_installed = _outer;
        *_installedRecord = _outerRecord;
    }

    KnobsSetByScriptScope(const KnobsSetByScriptScope&) = delete;
    KnobsSetByScriptScope& operator=(const KnobsSetByScriptScope&) = delete;
};

// A knob that a Python project's script set: a copy of it as the script left it (its serialization refers to the
// knob), what the script set in it (AppInstance::KnobSetByScriptEnum bits), and the option of a menu (activeOptionOf()),
// which the copy doesn't have when the menu has fixed options and doesn't have it (KnobChoice::getPendingOptionID()),
// and whether that option is not the one at the index of the menu (pending): the plug-in may add it later
struct SavedKnob
{
    KnobIPtr knob;
    KnobSerializationPtr saved;
    int setByScript;
    ChoiceOption option;
    bool pending = false;
};

typedef std::list<std::pair<NodePtr, std::list<SavedKnob> > > SavedKnobs;

// The option of knob if it is a menu that has one, else none: the option that a script set in a menu restored by its
// saved index, which the menu didn't have (KnobChoice::getSavedOptionID(): the menu shows the option at the index until
// the plug-in sets other options, #2728), else its active option (KnobChoice::getActiveEntryIfSet())
ChoiceOption
activeOptionOf(const KnobIPtr& knob)
{
    const KnobChoice* isChoice = dynamic_cast<const KnobChoice*>( knob.get() );
    if (!isChoice) {
        return ChoiceOption();
    }
    const std::string saved = isChoice->getSavedOptionID();

    return saved.empty() ? isChoice->getActiveEntryIfSet() : ChoiceOption(saved);
}

// The SavedKnob of knob, with its copy
SavedKnob
savedKnobOf(const KnobIPtr& knob,
            const KnobSerializationPtr& copy,
            int setByScript)
{
    const ChoiceOption option = activeOptionOf(knob);
    KnobChoice* isChoice = dynamic_cast<KnobChoice*>( knob.get() );
    const bool pending = isChoice && !option.id.empty() && ( isChoice->getEntryID_mt_safe( isChoice->getValue() ) != option.id );

    return SavedKnob { knob, copy, setByScript, option, pending };
}

// Whether the decoder (encoder) of a Read (Write) node is one of a saved project (a Python project that Natron wrote,
// exportKnobValues()): it sets ParamExistingInstance (openfx-io's GenericReader and GenericWriter), which says whether
// the plug-in already set its parameters from its file, as an .ntp saves it. A project written by hand doesn't set it,
// nor does a Read (Write) that the user added by hand to a file that Natron saved. A decoder (encoder) without that
// parameter (a plug-in outside openfx-io and openfx-arena) is one of a saved project when the file is one that Natron
// saved (projectSavedByNatron, isPythonProjectSavedByNatron()).
bool
isEmbeddedPluginOfSavedProject(const NodePtr& embedded,
                               const KnobsSetByScript& knobsSetByScript,
                               bool projectSavedByNatron)
{
    const KnobIPtr guessed = embedded->getKnobByName(kOfxIOParamExistingInstance);

    return guessed ? (knobsSetByScript.count(guessed) > 0) : projectSavedByNatron;
}

// The parameters of the decoders of the Read nodes, and the labels of the Read nodes, that a Python project's
// script set (see runPythonProjectScript()): all the parameters of a decoder of a saved project, as the script left
// them, as an .ntp loader keeps the values of a decoder that the file doesn't set
SavedKnobs
saveReadKnobsSetByScript(const NodesList& nodes,
                         const KnobsSetByScript& knobsSetByScript,
                         bool projectSavedByNatron)
{
    SavedKnobs saved;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        const ReadNode* isRead = dynamic_cast<const ReadNode*>( (*it)->getEffectInstance().get() );
        const NodePtr decoder = isRead ? isRead->getEmbeddedReader() : NodePtr();
        if (!decoder) {
            continue;
        }
        // the decoder's parameters (the Decoder menu of the Read node would replace the decoder), and the label of
        // the Read node, which shows the file at the current frame
        const KnobIPtr label = (*it)->getKnobByName(kUserLabelKnobName);
        const bool savedProject = isEmbeddedPluginOfSavedProject(decoder, knobsSetByScript, projectSavedByNatron);
        for (const NodePtr& node : { decoder, *it }) {
            std::list<SavedKnob> knobs;
            const KnobsVec& nodeKnobs = node->getKnobs();
            for (KnobsVec::const_iterator k = nodeKnobs.begin(); k != nodeKnobs.end(); ++k) {
                const bool isSaved = (node == decoder) ? (*k)->isDeclaredByPlugin() : (*k == label);
                const KnobsSetByScript::const_iterator found = knobsSetByScript.find(*k);
                const bool setByScript = found != knobsSetByScript.end();
                if ( isSaved && (*k)->getIsPersistent() && !dynamic_cast<KnobPage * >( k->get() ) && !dynamic_cast<KnobGroup * >( k->get() ) &&
                     ( setByScript || (savedProject && (node == decoder) ) ) ) {
                    const int all = AppInstance::eKnobSetByScriptValue | AppInstance::eKnobSetByScriptDefault | AppInstance::eKnobSetByScriptState;
                    int setBy = (savedProject && (node == decoder) ) ? all : found->second;
                    if (node == decoder) {
                        // the hidden and enabled states of the decoder's parameters are the ones it set when it read
                        // its file, as after an .ntp load (#2408)
                        setBy &= ~AppInstance::eKnobSetByScriptState;
                    }
                    // a copy, which doesn't follow the knob (none on an archive error: the knob keeps what the decoder
                    // set)
                    if ( const KnobSerializationPtr copy = makeDetachedKnobSerialization(*k) ) {
                        knobs.push_back( savedKnobOf(*k, copy, setBy) );
                    }
                }
            }
            if ( !knobs.empty() ) {
                saved.push_back( std::make_pair( node, knobs ) );
            }
        }
    }

    return saved;
}

// The encoder of node, a Write node with a file, and its file parameter; null otherwise. A Write without a file keeps the
// parameters that its encoder shows for no file, as after an .ntp load (and as a Read whose decoder is the placeholder
// of no file, which gets no decoder).
NodePtr
encoderWithFile(const NodePtr& node,
                KnobIPtr* fileKnob)
{
    const WriteNode* isWrite = dynamic_cast<const WriteNode*>( node->getEffectInstance().get() );
    const NodePtr encoder = isWrite ? isWrite->getEmbeddedWriter() : NodePtr();
    *fileKnob = encoder ? encoder->getKnobByName(kOfxImageEffectFileParamName) : KnobIPtr();
    KnobStringBase* file = dynamic_cast<KnobStringBase*>( fileKnob->get() );
    if ( !file || file->getValue().empty() ) {
        fileKnob->reset();

        return NodePtr();
    }

    return encoder;
}

// The parameters of the encoders of the Write nodes with a file that a Python project's script set (see
// runPythonProjectScript()), with what it set in them but their hidden and enabled states, which are the ones that the
// encoder sets for its file, as after an .ntp load (#2408, #2433)
SavedKnobs
saveWriteKnobsSetByScript(const NodesList& nodes,
                          const KnobsSetByScript& knobsSetByScript)
{
    SavedKnobs saved;

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        KnobIPtr fileKnob;
        const NodePtr encoder = encoderWithFile(*it, &fileKnob);
        if (!encoder) {
            continue;
        }
        std::list<SavedKnob> knobs;
        const KnobsVec& encoderKnobs = encoder->getKnobs();
        for (KnobsVec::const_iterator k = encoderKnobs.begin(); k != encoderKnobs.end(); ++k) {
            const KnobsSetByScript::const_iterator found = knobsSetByScript.find(*k);
            if ( (found != knobsSetByScript.end() ) && (*k)->isDeclaredByPlugin() && (*k)->getIsPersistent() &&
                 !dynamic_cast<KnobPage * >( k->get() ) && !dynamic_cast<KnobGroup * >( k->get() ) ) {
                if ( const KnobSerializationPtr copy = makeDetachedKnobSerialization(*k) ) {
                    knobs.push_back( savedKnobOf(*k, copy, found->second & ~AppInstance::eKnobSetByScriptState) );
                }
            }
        }
        if ( !knobs.empty() ) {
            saved.push_back( std::make_pair( encoder, knobs ) );
        }
    }

    return saved;
}

// Gives the saved knobs back what the script set in them (their values, defaults or state; not the state of the
// decoder's parameters), as the .ntp loader restores the saved knobs (Node::loadKnob()), and keeps what the decoder set
// in the rest (e.g. the default First Frame of the file, when the script only set its value), without telling the
// plug-in, which would set other parameters from them (e.g. the output premultiplication from the file's)
void
restoreSavedKnobs(const SavedKnobs& saved)
{
    for (SavedKnobs::const_iterator it = saved.begin(); it != saved.end(); ++it) {
        for (std::list<SavedKnob>::const_iterator k = it->second.begin(); k != it->second.end(); ++k) {
            const KnobIPtr& knob = k->knob;
            setQueuedValuesBeforeLoad(knob);
            const KnobSerializationPtr read = makeDetachedKnobSerialization(knob); // as the decoder set it
            if (!read) {
                // an archive error: the knob keeps what the decoder set
                continue;
            }
            const KnobIPtr readKnob = read->getKnob();
            knob->blockValueChanges();
            it->first->loadKnob( knob, std::list<KnobSerializationPtr>( 1, k->saved ), it->first->getMajorVersion(), it->first->getMinorVersion() );
            KnobChoice* isChoice = dynamic_cast<KnobChoice*>( knob.get() );
            if ( isChoice && (k->setByScript & AppInstance::eKnobSetByScriptValue) && !k->option.id.empty() ) {
                const std::vector<ChoiceOption> options = isChoice->getEntries_mt_safe();
                const std::vector<ChoiceOption>::const_iterator found =
                std::find_if( options.begin(), options.end(), [k](const ChoiceOption & o) { return o.id == k->option.id; } );
                if ( found == options.end() ) {
                    // the option that the script set, which the menu doesn't have (e.g. the layer of WriteOIIO's
                    // outputChannels, before the menu gets its options): it stays the active entry, as after an
                    // .ntp load, and the project saves it (#2433); a menu without option IDs whose options stay
                    // those of the describe keeps the option at its index (#3038)
                    isChoice->setMissingOptionFromScript(k->option);
                } else if ( k->pending && !isChoice->isAnimated(0) ) {
                    // the plug-in added it when it handled its file, after the script set it (e.g. the option of a
                    // missing profile of ReadPSD's ICC menus, which the describe doesn't have): the menu selects it,
                    // as after an .ntp load, where the plug-in adds it in its create instance action (#2728)
                    isChoice->setValue( static_cast<int>( std::distance(options.begin(), found) ) );
                }
            }
            if ( (k->setByScript & AppInstance::eKnobSetByScriptValue) ) {
                // while the node renders, after the values that the plug-in set (also from the file: a Read's frame
                // range), with the option that the menu now has
                queueLoadedValues(knob);
            }
            if ( !(k->setByScript & AppInstance::eKnobSetByScriptValue) ) {
                knob->cloneAndUpdateGui( readKnob.get() );
            }
            if ( !(k->setByScript & AppInstance::eKnobSetByScriptDefault) ) {
                knob->cloneDefaultValues( readKnob.get() );
            }
            if ( !(k->setByScript & AppInstance::eKnobSetByScriptState) ) {
                knob->setSecret( readKnob->getIsSecret() );
                for (int i = 0; i < knob->getDimension(); ++i) {
                    knob->setEnabled( i, readKnob->isEnabled(i) );
                }
            }
            knob->unblockValueChanges();
        }
        // a label without the text of the node (the file): the node writes it, as when it is loaded (Node::load())
        it->first->restoreSublabel();
    }
}

// The parameters of node that a script set (knobsSetByScript): the persistent ones that the plug-in declared, with
// what the script set in them but their hidden and enabled states, which the plug-in sets (as for the encoders,
// saveWriteKnobsSetByScript())
SavedKnobs
saveKnobsSetByScript(const NodePtr& node,
                     const KnobsSetByScript& knobsSetByScript,
                     const std::function<bool(const KnobIPtr&)>& only = nullptr)
{
    std::list<SavedKnob> knobs;
    const KnobsVec& nodeKnobs = node->getKnobs();
    for (KnobsVec::const_iterator k = nodeKnobs.begin(); k != nodeKnobs.end(); ++k) {
        const KnobsSetByScript::const_iterator found = knobsSetByScript.find(*k);
        if ( (found != knobsSetByScript.end() ) && (*k)->isDeclaredByPlugin() && (*k)->getIsPersistent() &&
             !dynamic_cast<KnobPage * >( k->get() ) && !dynamic_cast<KnobGroup * >( k->get() ) && ( !only || only(*k) ) ) {
            // (none on an archive error: the knob keeps what the plug-in set)
            if ( const KnobSerializationPtr copy = makeDetachedKnobSerialization(*k) ) {
                knobs.push_back( SavedKnob { *k, copy, found->second & ~AppInstance::eKnobSetByScriptState, activeOptionOf(*k) } );
            }
        }
    }

    return knobs.empty() ? SavedKnobs() : SavedKnobs( 1, std::make_pair(node, knobs) );
}

// The notifications of notifyOcioKnobsSetByScript()
void
notifyOcioKnobs(const NodePtr& ocioNode,
                const KnobIPtr& configFile,
                const KnobsSetByScript& knobsSetByScript,
                const std::function<void(const KnobIPtr&)>& notify)
{
    if ( knobsSetByScript.count(configFile) ) {
        const SavedKnobs saved = saveKnobsSetByScript(ocioNode, knobsSetByScript);
        notify(configFile);
        restoreSavedKnobs(saved);
    }
    for (std::size_t i = 0; i < std::size(kOcioNameParams); ++i) {
        const KnobIPtr name = ocioNode->getKnobByName(kOcioNameParams[i][0]);
        if ( !name || !name->getIsPersistent() ) {
            continue;
        }
        const SavedKnobs next = saveKnobsSetByScript(ocioNode, knobsSetByScript, [i](const KnobIPtr & knob) {
            for (std::size_t j = i + 1; j < std::size(kOcioNameParams); ++j) {
                if (knob->getName() == kOcioNameParams[j][0]) {
                    return true;
                }
            }

            return false;
        });
        notify(name);
        restoreSavedKnobs(next);
    }
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

NATRON_NAMESPACE_ANONYMOUS_ENTER

// Whether script is a Python project that Natron saved (Project::exportToPython()), from its header line
// (NATRON_PROJECT_PYTHON_SAVED_BY), in its first lines. A project written by hand doesn't have it.
bool
isPythonProjectSavedByNatron(const std::string& script)
{
    static const std::string savedBy(NATRON_PROJECT_PYTHON_SAVED_BY);
    std::istringstream lines(script);
    std::string line;
    for (int i = 0; i < 4 && std::getline(lines, line); ++i) {
        if ( (line.compare(0, savedBy.size(), savedBy) == 0) && (line.find(NATRON_PROJECT_PYTHON_FORMAT_VERSION) != std::string::npos) ) {
            return true;
        }
    }

    return false;
}

// Whether a knob of the decoder (encoder) embedded has an expression or a link, or is the master of a link, an alias or
// an expression of another knob: creating the decoder again would replace its knobs, without these
// (runPythonProjectScript())
bool
hasLinksOrExpressions(const NodePtr& embedded)
{
    for (const KnobIPtr& knob : embedded->getKnobs()) {
        KnobI::ListenerDimsMap listeners;
        knob->getListeners(listeners);
        if ( knob->getAliasMaster() || !listeners.empty() ) {
            return true;
        }
        for (int i = 0; i < knob->getDimension(); ++i) {
            if ( knob->isSlave(i) || !knob->getExpression(i).empty() ) {
                return true;
            }
        }
    }

    return false;
}

// Puts the knobs of holder whose names are in names in that order, before the others, which keep their order
void
sortKnobsAs(KnobHolder* holder,
            const std::vector<std::string>& names)
{
    std::vector<KnobIPtr> rest = holder->getKnobs_mt_safe();
    std::vector<KnobIPtr> sorted;
    for (const std::string& name : names) {
        const std::vector<KnobIPtr>::iterator found =
        std::find_if( rest.begin(), rest.end(), [&name](const KnobIPtr & knob) { return knob->getName() == name; } );
        if ( found != rest.end() ) {
            sorted.push_back(*found);
            rest.erase(found);
        }
    }
    sorted.insert( sorted.end(), rest.begin(), rest.end() );
    for (std::size_t i = 0; i < sorted.size(); ++i) {
        holder->removeKnobFromList( sorted[i].get() );
        holder->insertKnob( (int)i, sorted[i] );
    }
}

// Tells the decoder (encoder) embedded of node, a Read (Write) node of a Python project written by hand, of the values
// that the script set in knobs (in the order of their first change, ProjectScriptRecord), each as a user edit, as if
// the user had set them in the interface: the plug-in updates the parameters that depend on them (e.g. a reader's
// Starting Time when the script sets First Frame, #2338). The plug-in may change a knob of knobs when it is told of an
// earlier one: each knob gets the value that the script left in it again (its values only: its hidden and enabled
// states stay those of the plug-in) before the plug-in is told of it.
void
tellKnobsSetByHandWrittenScript(const NodePtr& node,
                                const NodePtr& embedded,
                                const std::vector<KnobIPtr>& knobs)
{
    std::vector<std::pair<KnobIPtr, KnobSerializationPtr> > copies;
    for (const KnobIPtr& knob : knobs) {
        if ( const KnobSerializationPtr copy = makeDetachedKnobSerialization(knob) ) {
            copies.push_back( std::make_pair( knob, copy ) );
        }
    }
    const EffectInstancePtr effect = node->getEffectInstance();
    const EffectInstancePtr plugin = embedded->getEffectInstance();
    const double time = node->getApp()->getTimeLine()->currentFrame();
    for (const std::pair<KnobIPtr, KnobSerializationPtr>& copy : copies) {
        const KnobIPtr& knob = copy.first;
        if ( node->getKnobByName( knob->getName() ) != knob ) {
            continue; // no longer a knob of the node (its decoder was replaced)
        }
        const KnobSerializationPtr current = makeDetachedKnobSerialization(knob);
        if ( current && ( knobStateString( current->getKnob() ) != knobStateString( copy.second->getKnob() ) ) ) {
            const bool secret = knob->getIsSecret();
            std::vector<bool> enabled;
            for (int i = 0; i < knob->getDimension(); ++i) {
                enabled.push_back( knob->isEnabled(i) );
            }
            knob->blockValueChanges();
            embedded->loadKnob( knob, std::list<KnobSerializationPtr>( 1, copy.second ), embedded->getMajorVersion(), embedded->getMinorVersion() );
            knob->unblockValueChanges();
            knob->setSecret(secret);
            for (int i = 0; i < (int)enabled.size(); ++i) {
                knob->setEnabled(i, enabled[i]);
            }
        }
        // in a begin/end block of the node, which holds the knobs of its decoder, as for its file (see
        // runPythonProjectScript()), and in a bracket of the plug-in, as a user edit in the interface, both ended also
        // on exceptions; the knobs of the decoder belong to the node, whose knobChanged() passes them on to the
        // decoder (Node::notifyKnobChanges())
        const KnobChanges_RAII changes( effect.get() );
        KnobsValuesChangedGroup_RAII group( plugin.get() );
        group.setReason(eValueChangedReasonUserEdited);
        effect->onKnobValueChanged_public(knob.get(), eValueChangedReasonUserEdited, time, ViewSpec::all(), true);
    }
} // tellKnobsSetByHandWrittenScript

NATRON_NAMESPACE_ANONYMOUS_EXIT

// First the configuration file, if knobsSetByScript has it: told of it, the plug-in replaces with its default the names
// that the new configuration doesn't have (GenericOCIO::changedParam(), OCIODisplayPlugin::changedParam()); an .ntp
// load keeps them, so they get back what was set, without telling the plug-in, as restoreSavedKnobs() does. Then each
// name, in the order of kOcioNameParams: a change of the display replaces a view that the display doesn't have
// (OCIODisplayPlugin::refreshViewMenu(time, true)), which gets back what was set too.
// The reason is eValueChangedReasonPluginEdited. OFX 1.5.1 (ofxCore.h:464-466) has kOfxChangeUserEdited for "loading
// values from files or presets", but the plug-ins react to a user edit as to a user's (e.g. GenericOCIO shows a "Cannot
// load OCIO config file" dialog for each node whose file doesn't load, and a Read no longer takes its color space from
// its file name, see ocioInputSpaceSet), which an .ntp load, that tells them of nothing, doesn't do.
void
notifyOcioKnobsSetByScript(const NodePtr& ocioNode,
                           const KnobsSetByScript& knobsSetByScript,
                           const std::function<void(const KnobIPtr&)>& notify)
{
    const KnobIPtr configFile = ocioNode->getKnobByName(kOcioParamConfigFile);

    if (!configFile) {
        return;
    }
    // The values that the plug-in sets and the restores below set back don't change the node (e.g. a project load
    // doesn't mark the project modified for them, ProjectPrivate::restoreFromSerialization()): they are recorded
    // (KnobHolder::ValueChangesRecorder) only if the saved knobs of the node changed in the end.
    KnobHolder::ValueChanges* const outer = KnobHolder::ValueChangesRecorder::current();
    const double time = ocioNode->getApp()->getTimeLine()->currentFrame();
    const auto persistentValues = [&ocioNode, time]() {
        // (not their shown and enabled states, which the plug-in sets)
        std::vector<std::string> values;
        for (const KnobIPtr& knob : ocioNode->getKnobs()) {
            if ( knob->getIsPersistent() ) {
                values.push_back( pluginVisibleValues(knob, time) );
            }
        }

        return values;
    };
    const std::vector<std::string> before = outer ? persistentValues() : std::vector<std::string>();
    KnobHolder::ValueChanges changes;
    {
        KnobHolder::ValueChangesRecorder recorder(outer ? &changes : NULL);
        notifyOcioKnobs(ocioNode, configFile, knobsSetByScript, notify);
    }
    if (outer) {
        outer->significant.insert( changes.significant.begin(), changes.significant.end() );
        outer->animatedNotSet.insert( changes.animatedNotSet.begin(), changes.animatedNotSet.end() );
        if ( persistentValues() != before ) {
            outer->persistent.insert( changes.persistent.begin(), changes.persistent.end() );
        }
    }
}

namespace {
// While a Python project's decoders and encoders read their files and get the values that the script set, none of the
// project's nodes renders. A node that renders (EffectInstance::canSetValue()) queues the values set in a block of its
// changes until one of its renders ends, also those set once the render has ended (KnobHolder::isSetValueCurrentlyPossible()
// answers for the whole block as at its beginChanges()), and outside a block (restoreSavedKnobs()) while it renders.
// The plug-in then reads the values from before, and the value that a decoder guesses from its file (e.g. its color
// space) can come after the saved one in the queue and replace it. This waits for the renders of the nodes, which
// start again only after it:
// - the previews: forbidden until the end (Node::forbidPreviews_blocking()), which waits for the one being computed;
// - the renders of the viewers, which also mark the nodes upstream: the newer ones aborted
//   (abortRenderingNoRestart() keeps the oldest), all waited for. waitForAbortToComplete_enforce_blocking() can return
//   while a current-frame render that has produced its frame still marks the nodes, for a moment: a render started
//   before the load, which this doesn't cover.
// A viewer render that a change asks for is posted to the event loop (RenderEngine::renderCurrentFrame()), which this
// function doesn't run, unless something in it does (a progress or message dialog of a plug-in, a Python callback
// that waits): then a viewer render can start in it. Once the project is loaded, Project::loadProject() renders the
// viewers and the previews (NodeCollection::refreshViewersAndPreviews()).
// The waits release the Python GIL if this thread holds it (a load from Python, app.loadProject()): a render that
// evaluates an expression takes it, and would never end.
class NoRenderOfNodes_RAII
{
    NodesList _nodes;

public:
    explicit NoRenderOfNodes_RAII(const NodesList& nodes)
        : _nodes(nodes)
    {
        PythonGILUnlocker gilUnlocker; // if this thread holds the GIL

        for (const NodePtr& node : _nodes) {
            node->forbidPreviews_blocking();
            if ( node->isEffectViewer() ) {
                const OutputEffectInstancePtr viewer = std::dynamic_pointer_cast<OutputEffectInstance>( node->getEffectInstance() );
                if (viewer) {
                    const RenderEnginePtr engine = viewer->getRenderEngine();
                    engine->abortRenderingNoRestart();
                    engine->waitForAbortToComplete_enforce_blocking();
                }
            }
        }
    }

    ~NoRenderOfNodes_RAII()
    {
        for (const NodePtr& node : _nodes) {
            node->allowPreviews();
        }
    }

    NoRenderOfNodes_RAII(const NoRenderOfNodes_RAII&) = delete;
    NoRenderOfNodes_RAII& operator=(const NoRenderOfNodes_RAII&) = delete;
};
} // anonymous namespace

bool
AppInstance::runPythonProjectScript(const QString& filePath,
                                    std::string* error)
{
    QFile file(filePath);

    if ( !file.open(QIODevice::ReadOnly) ) {
        *error = tr("Cannot open %1: %2").arg( filePath, file.errorString() ).toStdString();

        return false;
    }
    const std::string script = file.readAll().toStdString();

    // The script calls createProject(app) (see Project::exportToPython()): "app" is this app while it runs, then
    // what it was (e.g. app1 in NatronRenderer, when a Precomp loads its project in another app). One variable
    // per app, for a project loaded while another one is (a Precomp).
    const std::string savedApp = "_natronAppBeforeProject_" + getAppIDString();
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(savedApp + " = globals().get(\"app\")\napp = " + getAppIDString() + "\n", error, 0) ) {
        return false;
    }

    ProjectScriptRecord record; // see KnobsSetByScriptScope below
    std::string output;
    bool ok;
    KnobsSetByScript knobsSetByScript; // see recordKnobSetByProjectScript()
    // after the decoders and encoders below have handled their files
    const RefreshStatesNotDerived_RAII refreshStates( _imp.get() );
    {
        // As for a PyPlug in loadPythonScript().
        // Declared before createNodeTree, so that the previews are refreshed once the tree is created.
        RefreshPreviewsOfCreatedNodes_RAII refreshPreviews( shared_from_this(), getProject() );
        FlagIncrementer flag(&_imp->_creatingGroup, &_imp->creatingGroupMutex);
        InputsConnectedInNodeTree_RAII inputsConnected(this);
        CreatingNodeTreeFlag_RAII createNodeTree( shared_from_this() );
        const KnobsSetByScriptScope recordKnobsSetByScript(&_imp->knobsSetByProjectScript, &knobsSetByScript, &_imp->projectScriptRecord, &record);
        {
            // A project saved when a param that doesn't animate had keyframes (e.g. by Natron 2.5) replays them:
            // keep them while the script runs, then keep the first one by time, as an .ntp load does
            // (Node::loadKnob()), whatever the order of the calls
            Project::KeepKeysOfNonAnimatingKnobs_RAII keepKeys( getProject() );
            // a Python project is a file of Natron 2.6 or later: its callbacks must be function names
            const ScopedFlag natron26File(&_imp->runningScriptOfNatron26File, true);
            ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, error, &output);
        }
        // also when the script failed: the nodes that it created stay in the project (Project::loadProject())
        getProject()->dropKeyFramesOfNonAnimatingKnobs();
        if (ok) {
            inputsConnected.keep(); // told by forceComputeInputDependentDataOnAllTrees() below
        }
    }
    std::string restoreError;
    NATRON_PYTHON_NAMESPACE::interpretPythonScript("app = " + savedApp + "\ndel " + savedApp + "\n", &restoreError, 0);
    if (ok) {
        // While the script ran, the plug-ins handled no parameter change, as for a PyPlug (see
        // EffectInstance::onKnobValueChanged()): the decoder of a Read didn't read its file (its layers, its frame
        // range, its frame rate...), which it does when the user gives it a file. Let it read it, as a user edit,
        // after which it sets its parameters from the file, then give the parameters that the script set the values,
        // defaults and state that it gave them, as the .ntp loader restores the saved ones after the decoder is created
        // (#2006, #2010). A project written by hand (createReader()) gets the frame range of its files, and a saved
        // one, whose decoders made their guesses already (below), its saved values. Reading the file
        // extends the project frame range (Node::onFileNameParameterChanged()), which the .ntp loader doesn't: keep
        // the one the script set.
        // Call the action of the decoder itself, as ReadNodePrivate::createReadNode() does for a kept decoder: the file
        // knob belongs to the Read node (see OfxParamToKnob::getKnobHolder()), whose knobChanged() takes a change of
        // the file for a new file, and replaced a decoder that isn't the default one of the extension with the
        // default one, which also reset its parameters (#1783).
        double savedFirst = 0.;
        double savedLast = 0.;
        getProject()->getFrameRange(&savedFirst, &savedLast);
        NodesList nodes;
        getProject()->getNodes_recursive(nodes, true);
        const NoRenderOfNodes_RAII noRender(nodes);
        // A Read whose script set its file after creating it (app.createNode(), then its filename) still has the
        // placeholder decoder of a Read without a file, since the Read handled no change while the script ran: give
        // it the decoder of its file, as when the user sets the file (ReadNode::knobChanged()), which reads the file as
        // a user edit
        std::set<const Node*> readsGivenTheirDecoder;
        for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
            ReadNode* isRead = dynamic_cast<ReadNode*>( (*it)->getEffectInstance().get() );
            const KnobIPtr fileKnob = isRead ? (*it)->getKnobByName(kOfxImageEffectFileParamName) : KnobIPtr();
            KnobStringBase* file = dynamic_cast<KnobStringBase*>( fileKnob.get() );
            if ( file && isRead->hasPlaceholderReader() && !file->getValue().empty() ) {
                {
                    const KnobChanges_RAII changes(isRead);
                    isRead->onKnobValueChanged_public(fileKnob.get(), eValueChangedReasonUserEdited, getTimeLine()->currentFrame(), ViewSpec(0), true);
                }
                readsGivenTheirDecoder.insert( it->get() );
            }
        }
        // The Read and Write nodes that the script created itself (ProjectScriptRecord). The decoder (encoder) of a
        // Read (Write) of a saved project (isEmbeddedPluginOfSavedProject(): its script set ParamExistingInstance, or
        // the plug-in has none and the file is one that Natron saved, isPythonProjectSavedByNatron()) is created again
        // below from the state of its node, once the script's values are restored, as the .ntp loader creates it
        // (ReadNode::onKnobsAboutToBeLoaded()): it gets the values before its create instance action, where it may
        // change them (e.g. to update a value saved by an older version), as OpenFX asks (#2723). It doesn't handle its
        // file before. The decoder (encoder) of a project written by hand, or of a Read (Write) added by hand to a
        // saved file, is told of the values that the script set as user edits, after it handled its file, as when the
        // user sets them in the interface (#2338). A decoder (encoder) of a saved project with a link or an expression
        // (hasLinksOrExpressions(), e.g. a parameter of a PyPlug's Read that the PyPlug shows as its own) is not
        // created again, gets the values after its create instance action, as before, and reads its file as after an
        // .ntp load (below).
        const bool projectSavedByNatron = isPythonProjectSavedByNatron(script);
        std::set<const Node*> recreated;
        std::vector<NodePtr> handWritten;
        for (const NodeWPtr& created : record.ioNodes) {
            const NodePtr node = created.lock();
            if ( !node || !node->isActivated() ) {
                continue;
            }
            const EffectInstancePtr effect = node->getEffectInstance();
            if ( const ReadNode * isRead = dynamic_cast<const ReadNode * >( effect.get() ) ) {
                const NodePtr decoder = isRead->getEmbeddedReader();
                if ( !decoder || isRead->hasPlaceholderReader() ) {
                    continue; // no file
                }
                if ( !readsGivenTheirDecoder.count( node.get() ) &&
                     isEmbeddedPluginOfSavedProject(decoder, knobsSetByScript, projectSavedByNatron) ) {
                    if ( !hasLinksOrExpressions(decoder) ) {
                        recreated.insert( node.get() );
                    }
                } else {
                    handWritten.push_back(node);
                }
            } else {
                KnobIPtr fileKnob;
                if ( const NodePtr encoder = encoderWithFile(node, &fileKnob) ) {
                    if ( isEmbeddedPluginOfSavedProject(encoder, knobsSetByScript, projectSavedByNatron) ) {
                        if ( !hasLinksOrExpressions(encoder) ) {
                            recreated.insert( node.get() );
                        }
                    } else {
                        handWritten.push_back(node);
                    }
                }
            }
        }
        const SavedKnobs readKnobsSetByScript = saveReadKnobsSetByScript(nodes, knobsSetByScript, projectSavedByNatron);
        for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
            if ( readsGivenTheirDecoder.count( it->get() ) || recreated.count( it->get() ) ) {
                continue; // read above, or created again below
            }
            ReadNode* isRead = dynamic_cast<ReadNode*>( (*it)->getEffectInstance().get() );
            NodePtr decoder = isRead ? isRead->getEmbeddedReader() : NodePtr();
            KnobIPtr fileKnob = decoder ? decoder->getKnobByName(kOfxImageEffectFileParamName) : KnobIPtr();
            if (fileKnob) {
                // In a begin/end block of the Read node, which holds the knobs of its decoder, as for the actions
                // that KnobHolder::endChanges() calls: the parameters that the plug-in sets in the action are
                // evaluated (getClipPreferences, getClipComponents...) once it has returned. ReadOIIO sets its
                // layer under a lock that its getClipComponents takes: evaluated at once, it deadlocked (#2099).
                // The decoder of a saved project (isEmbeddedPluginOfSavedProject()) reads its file as after an .ntp
                // load, not as a user edit, which would set from the file the parameters that the project leaves at
                // their defaults.
                const bool savedProject = isEmbeddedPluginOfSavedProject(decoder, knobsSetByScript, projectSavedByNatron);
                const KnobChanges_RAII changes(isRead);
                decoder->getEffectInstance()->onKnobValueChanged_public(fileKnob.get(), savedProject ? eValueChangedReasonPluginEdited : eValueChangedReasonUserEdited,
                                                                        getTimeLine()->currentFrame(), ViewSpec(0), true);
            }
        }
        restoreSavedKnobs(readKnobsSetByScript);
        // The same for the encoder of a Write node, which got its file when the script created it, or later, and
        // handled none of the values that the script set (#2433): it handles its file now, as when a project loads,
        // and sets the parameters that it shows and enables for it (e.g. WriteOIIO the EXR options), then the
        // parameters that the script set get back what it set in them, but their states.
        const SavedKnobs writeKnobsSetByScript = saveWriteKnobsSetByScript(nodes, knobsSetByScript);
        for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
            KnobIPtr fileKnob;
            const NodePtr encoder = recreated.count( it->get() ) ? NodePtr() : encoderWithFile(*it, &fileKnob);
            if (encoder) {
                // in a begin/end block of the Write node, which holds the knobs of its encoder (see the Reads above)
                const EffectInstancePtr write = (*it)->getEffectInstance();
                const KnobChanges_RAII changes( write.get() );
                encoder->getEffectInstance()->onKnobValueChanged_public(fileKnob.get(), eValueChangedReasonPluginEdited, getTimeLine()->currentFrame(),
                                                                        ViewSpec(0), true);
            }
        }
        restoreSavedKnobs(writeKnobsSetByScript);
        // the decoders (encoders) of a saved project, created again from the state of their nodes (see above). As on an
        // .ntp load, where KnobHolder::endChanges() calls no handler while the project loads, the plug-in and the
        // handlers of the Read (Write) node (ReadNode::knobChanged()) handle none of the changes that creating the
        // decoder (encoder) and loading the state make, as while the script ran
        // (EffectInstance::onKnobValueChanged_public() with isCreatingPythonGroup()): the Read node would otherwise
        // take the file for a file that the user set, and the decoder would guess its frame rate, layer and
        // premultiplication from the file, replacing the saved values. Unlike an .ntp load, the node's Python
        // onParamChanged callback (with userEdited False), Node::onEffectKnobValueChanged() and the frame range of a
        // reader (Node::computeFrameRangeForReader()) still run for these changes, as for those of the script; the
        // project frame range is restored below.
        std::vector<NodePtr> recreatedNodes;
        {
            const FlagIncrementer noKnobHandlers(&_imp->_creatingGroup, &_imp->creatingGroupMutex);
            // and in a node tree creation, as on an .ntp load (and as while the script ran): the new decoder (encoder),
            // connected to the inputs of its node, is not told of them as of a user edit (Node::onInputChanged()), after
            // which a writer would take its input premultiplication from its input (GenericWriter), replacing the saved
            // one; forceComputeInputDependentDataOnAllTrees() below tells it, as after an .ntp load
            // (kOfxChangePluginEdited, OfxEffectInstance::onInputsRestoredAfterProjectLoad())
            const CreatingNodeTreeFlag_RAII createNodeTree( shared_from_this() );
            for (const NodeWPtr& created : record.ioNodes) {
                const NodePtr node = created.lock();
                if ( !node || !recreated.count( node.get() ) ) {
                    continue;
                }
                // (none on an archive error: the node keeps its decoder, with the script's values)
                const NodeSerializationPtr state = makeDetachedNodeSerialization(node, false);
                if (!state) {
                    continue;
                }
                // The knobs of the new decoder (encoder) come after those that the node keeps (destroyReadNode(),
                // destroyWriteNode()): they get their order back, which "Save" follows when it writes the file again
                // (exportKnobValues()).
                std::vector<std::string> order;
                for (const KnobIPtr& knob : node->getKnobs()) {
                    order.push_back( knob->getName() );
                }
                // The sublabel of a Write, its file name, which the encoder sets when it is told of its file
                // (Node::onFileNameParameterChanged()): the state doesn't have it, and the new encoder isn't told of the
                // file (see above). It keeps the one that it had.
                KnobStringBase* sublabel = dynamic_cast<KnobStringBase*>( node->getKnobByName(kNatronOfxParamStringSublabelName).get() );
                const std::string sublabelText = sublabel ? sublabel->getValue() : std::string();
                const EffectInstancePtr effect = node->getEffectInstance();
                if ( ReadNode * isRead = dynamic_cast<ReadNode * >( effect.get() ) ) {
                    isRead->recreateDecoderFromSerialization(state);
                } else if ( WriteNode * isWrite = dynamic_cast<WriteNode * >( effect.get() ) ) {
                    isWrite->recreateEncoderFromSerialization(state);
                }
                sortKnobsAs(effect.get(), order);
                // a label without the text of the node (the file): the node writes it, as when it is loaded
                // (Node::load())
                node->restoreSublabel();
                // after it, and without telling the node (Node::onEffectKnobValueChanged()): the label stays the one
                // that the script set, as on an .ntp load
                sublabel = dynamic_cast<KnobStringBase*>( node->getKnobByName(kNatronOfxParamStringSublabelName).get() );
                if ( sublabel && !sublabelText.empty() && (sublabel->getValue() != sublabelText) ) {
                    sublabel->blockValueChanges();
                    sublabel->setValue(sublabelText);
                    sublabel->unblockValueChanges();
                }
                recreatedNodes.push_back(node);
            }
        }
        // the decoders (encoders) of a project written by hand are told of the values that the script set (see above)
        for (const NodePtr& node : handWritten) {
            const NodePtr embedded = node->getEmbeddedPluginNode();
            if (!embedded) {
                continue;
            }
            std::unordered_set<const KnobI*> embeddedKnobs;
            for (const KnobIPtr& knob : embedded->getKnobs()) {
                embeddedKnobs.insert( knob.get() );
            }
            std::vector<KnobIPtr> knobs;
            for (const KnobIWPtr& set : record.knobsInOrder) {
                const KnobIPtr knob = set.lock();
                const KnobsSetByScript::const_iterator found = knob ? knobsSetByScript.find(knob) : knobsSetByScript.end();
                // its values (not only its default or its state), not its file, which the decoder handled above
                if ( knob && embeddedKnobs.count( knob.get() ) && (found != knobsSetByScript.end() ) &&
                     (found->second & eKnobSetByScriptValue) && knob->isDeclaredByPlugin() && knob->getIsPersistent() &&
                     (knob->getName() != kOfxImageEffectFileParamName) && !dynamic_cast<KnobPage * >( knob.get() ) &&
                     !dynamic_cast<KnobGroup * >( knob.get() ) ) {
                    knobs.push_back(knob);
                }
            }
            tellKnobsSetByHandWrittenScript(node, embedded, knobs);
        }
        // The OCIO plug-ins (openfx-io) show their colorspace parameters, strings, as menus that are not saved, which
        // they set from the strings when they are created (from an .ntp file: with the saved strings) or when a
        // string changes, from the configuration that they load when they are created or when their configuration
        // file changes: let them load the configuration file and set the menus from the strings that the script set
        // (notifyOcioKnobsSetByScript()), after the decoders have read their files, which set the menu of a Read to the
        // colorspace of the file, and their parameters got back what the script set. For a saved project, not as a user
        // edit, after which a Read would no longer take its colorspace from its file name (see ocioInputSpaceSet); the
        // decoder of a project written by hand was told above of a colorspace that the script set, as a user edit: the
        // user's choice, as in the interface.
        for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
            const EffectInstancePtr effect = (*it)->getEffectInstance();
            ReadNode* isRead = dynamic_cast<ReadNode*>( effect.get() );
            WriteNode* isWrite = dynamic_cast<WriteNode*>( effect.get() );
            const NodePtr ocioNode = isRead ? isRead->getEmbeddedReader() : ( isWrite ? isWrite->getEmbeddedWriter() : *it );
            if (!ocioNode) {
                continue;
            }
            const double time = getTimeLine()->currentFrame();
            notifyOcioKnobsSetByScript( ocioNode, knobsSetByScript, [time](const KnobIPtr & knob) {
                knob->evaluateValueChange(0, time, ViewSpec::all(), eValueChangedReasonPluginEdited);
            } );
        }
        getProject()->setFrameRange( static_cast<int>(savedFirst), static_cast<int>(savedLast) );
        getProject()->forceComputeInputDependentDataOnAllTrees();
        // The decoders and encoders are loaded, their inputs connected: their menus don't need the saved options that
        // restoreSavedKnobs() kept (KnobChoice::choiceRestorationId(), setMissingOptionFromScript()) any more, as the
        // nodes of the tree forget theirs once it is connected (notifyInputsConnectedInNodeTree()). Kept, a
        // saved option would come back when the plug-in sets other options later (KnobChoice::restoreSavedOption()).
        for (const SavedKnobs * saved : { &readKnobsSetByScript, &writeKnobsSetByScript }) {
            for (SavedKnobs::const_iterator it = saved->begin(); it != saved->end(); ++it) {
                it->first->forgetSavedChoiceOptions();
            }
        }
        // and the decoders (encoders) created again from a serialization, which keeps the saved options as an .ntp load
        // does (KnobChoice::choiceRestorationId())
        for (const NodePtr& node : recreatedNodes) {
            if ( const NodePtr embedded = node->getEmbeddedPluginNode() ) {
                embedded->forgetSavedChoiceOptions();
            }
        }
    }
    if ( !output.empty() ) {
        if ( appPTR->isBackground() ) {
            std::cout << output << std::endl;
        } else {
            appendPlainTextToScriptEditor(output);
        }
    }

    return ok;
} // AppInstance::runPythonProjectScript

class AddCreateNode_RAII
{
    AppInstancePrivate* _imp;
    NodePtr _node;

public:


    AddCreateNode_RAII(AppInstancePrivate* imp,
                       const NodePtr& node)
        : _imp(imp)
        , _node(node)
    {
        if (node) {
            _imp->_creatingNodeQueue.push_back(node);
        }
    }

    virtual ~AddCreateNode_RAII()
    {
        std::list<NodePtr>::iterator found = std::find(_imp->_creatingNodeQueue.begin(), _imp->_creatingNodeQueue.end(), _node);

        if ( found != _imp->_creatingNodeQueue.end() ) {
            _imp->_creatingNodeQueue.erase(found);
        }
    }
};

namespace {
// Once the outermost script of a PyPlug or a toolset has ended: tells the decoders (encoders) of the Read (Write) nodes
// of the values that the scripts set, each knob once, as a user edit, their OpenColorIO knobs as at a load
// (Node::notifyKnobChanges() with ocioAsLoad), and the OpenColorIO nodes as when a Python project loads
// (notifyOcioKnobsSetByScript()). The plug-ins got them after their create instance action, which ran when the scripts
// created the nodes (#2423).
void
notifyKnobsSetByPythonGroupScript(const std::vector<KnobIWPtr>& knobs)
{
    std::vector<NodePtr> nodes;
    std::map<NodePtr, std::vector<KnobIPtr> > knobsOfNode;
    std::unordered_set<const KnobI*> seen;
    for (const KnobIWPtr& weak : knobs) {
        const KnobIPtr knob = weak.lock();
        const EffectInstance* effect = knob ? dynamic_cast<const EffectInstance*>( knob->getHolder() ) : NULL;
        if ( !effect || !seen.insert( knob.get() ).second ) {
            continue;
        }
        const NodePtr node = effect->getNode();
        if ( !node || !node->isActivated() ) {
            continue;
        }
        if ( !knobsOfNode.count(node) ) {
            nodes.push_back(node);
        }
        knobsOfNode[node].push_back(knob);
    }
    for (const NodePtr& node : nodes) {
        const EffectInstancePtr effect = node->getEffectInstance();
        if ( dynamic_cast<ReadNode * >( effect.get() ) || dynamic_cast<WriteNode * >( effect.get() ) ) {
            // (and the OpenColorIO knobs of the decoder as an OpenColorIO node, not as a user edit)
            node->notifyKnobChanges(knobsOfNode[node], NULL, true);
        } else {
            // (the script set their values: a PyPlug script sets no default or state that the plug-in would set)
            AppInstance::KnobsSetByScript knobsSetByScript;
            for (const KnobIPtr& knob : knobsOfNode[node]) {
                knobsSetByScript[knob] = AppInstance::eKnobSetByScriptValue;
            }
            const double time = node->getApp()->getTimeLine()->currentFrame();
            notifyOcioKnobsSetByScript( node, knobsSetByScript, [time](const KnobIPtr & knob) {
                knob->evaluateValueChange(0, time, ViewSpec::all(), eValueChangedReasonPluginEdited);
            } );
        }
    }
}

// The scope of a createNodeFromPythonModule() call, in which the knobs that the script sets are recorded
// (AppInstance::addKnobSetByPythonGroupScript()). When the outermost one ends: notifyKnobsSetByPythonGroupScript()
// for them. Declared before the FlagIncrementer of the script, it ends after it, also on an early return (a script that
// failed halfway, whose nodes may stay, E.19).
class NotifyKnobsSetByScript_RAII
{
    std::vector<KnobIWPtr>* _knobs; // protected by _mutex
    int* _count; // protected by _mutex
    QMutex* _mutex;
    std::atomic<int>* _notifying;

public:
    NotifyKnobsSetByScript_RAII(std::vector<KnobIWPtr>* knobs,
                                int* count,
                                QMutex* mutex,
                                std::atomic<int>* notifying)
        : _knobs(knobs)
        , _count(count)
        , _mutex(mutex)
        , _notifying(notifying)
    {
        QMutexLocker k(_mutex);
        ++*_count;
    }

    NotifyKnobsSetByScript_RAII(const NotifyKnobsSetByScript_RAII&) = delete;
    NotifyKnobsSetByScript_RAII& operator=(const NotifyKnobsSetByScript_RAII&) = delete;

    ~NotifyKnobsSetByScript_RAII()
    {
        std::vector<KnobIWPtr> knobs;
        {
            QMutexLocker k(_mutex);
            if (--*_count > 0) {
                return;
            }
            knobs.swap(*_knobs);
        }
        ++*_notifying;
        // a destructor doesn't throw (C.36, C.37)
        try {
            notifyKnobsSetByPythonGroupScript(knobs);
        } catch (const std::exception& e) {
            qDebug() << "notifyKnobsSetByPythonGroupScript():" << e.what();
        } catch (...) {
            qDebug() << "notifyKnobsSetByPythonGroupScript(): unknown exception";
        }
        --*_notifying;
    }
};

} // anonymous namespace

NodePtr
AppInstance::createNodeFromPythonModule(Plugin* plugin,
                                        const CreateNodeArgs& args)

{
    /*If the plug-in is a toolset, execute the toolset script and don't actually create a node*/
    bool istoolsetScript = plugin->getToolsetScript();
    NodePtr node;

    NodeSerializationPtr serialization = args.getProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization);
    NodeCollectionPtr group = args.getProperty<NodeCollectionPtr>(kCreateNodeArgsPropGroupContainer);
    // Computes the previews of the nodes created by the script (the PyPlug and the nodes inside it, or the
    // nodes created by a toolset) when this function returns, after createNodeTree is destroyed.
    RefreshPreviewsOfCreatedNodes_RAII refreshPreviews(shared_from_this(), group);
    // once the PyPlug is created and connected (onGroupCreationFinished()), or the toolset's trees refreshed
    const RefreshStatesNotDerived_RAII refreshStates( _imp.get() );
    {
        // the values that the scripts set on the decoders (encoders) of their Read (Write) nodes and on their
        // OpenColorIO nodes: the plug-ins are told of them, as of a user edit (as a load, for the OpenColorIO
        // knobs), once the outermost script has ended (#2423, notifyKnobsSetByPythonGroupScript())
        const NotifyKnobsSetByScript_RAII notifyKnobsSetByScript(&_imp->knobsSetByPythonGroupScript, &_imp->creatingPythonModule,
                                                                 &_imp->creatingGroupMutex, &_imp->notifyingKnobsSetByScript);
        FlagIncrementer fs(&_imp->_creatingGroup, &_imp->creatingGroupMutex);
        // the PyPlug's own nodes, not those of a toolset (createNodeInternal())
        std::optional<FlagIncrementer> pyPlugFlag;
        if (!istoolsetScript) {
            pyPlugFlag.emplace(&_imp->_creatingPyPlug, &_imp->creatingGroupMutex);
        }
        // the outermost PyPlug or toolset made without a GUI (out of the project, such as the node of an older version
        // that an upgrade compares with): no GUI for the nodes that its script makes, until it ends, also on an early
        // return. The flag must not outlive it: the nodes made after it would get no GUI either, and the Groups no
        // Input and Output (createNodeInternal()).
        std::optional<FlagSetter> internalNodeFlag;
        if ( (_imp->_creatingGroup == 1) &&
             ( args.getProperty<bool>(kCreateNodeArgsPropNoNodeGUI) || args.getProperty<bool>(kCreateNodeArgsPropOutOfProject) ) ) {
            internalNodeFlag.emplace(true, &_imp->_creatingInternalNode); // false again when it ends
        }
        InputsConnectedInNodeTree_RAII inputsConnected(this);
        CreatingNodeTreeFlag_RAII createNodeTree( shared_from_this() );
        NodePtr containerNode;
        if (!istoolsetScript) {
            CreateNodeArgs groupArgs = args;
            groupArgs.setProperty<std::string>(kCreateNodeArgsPropPluginID, PLUGINID_NATRON_GROUP);
            groupArgs.setProperty<bool>(kCreateNodeArgsPropNodeGroupDisableCreateInitialNodes, true);
            containerNode = createNode(groupArgs);
            if (!containerNode) {
                return containerNode;
            }

            if (!serialization && args.getProperty<std::string>(kCreateNodeArgsPropNodeInitialName).empty()) {
                std::string containerName;
                try {
                    if (group) {
                        group->initNodeName(plugin->getLabelWithoutSuffix().toStdString(), &containerName);
                    }
                    containerNode->setScriptName(containerName);
                    containerNode->setLabel(containerName);
                } catch (...) {
                }
            }
        }

        AddCreateNode_RAII creatingNode_raii(_imp.get(), containerNode);
        std::string containerFullySpecifiedName;
        if (containerNode) {
            containerFullySpecifiedName = containerNode->getFullyQualifiedName();
        }


        QString moduleName;
        QString modulePath;
        plugin->getPythonModuleNameAndPath(&moduleName, &modulePath);

        if ( containerNode && !moduleName.isEmpty() ) {
            setGroupLabelIDAndVersion(containerNode, modulePath, moduleName);
        }

        // The variable on which the container node was declared: "app" in background mode, which a script
        // may have rebound to another App object than app1 (#1525).
        const std::string appID = getAppIDString();
        std::stringstream ss;
        // the module that getGroupInfos() imported, by its name written as a string literal: a file name need not
        // be a module name (my-plug.py, #2785)
        ss << "__import__(\"importlib\").import_module("
           << NATRON_PYTHON_NAMESPACE::pythonStringLiteral(moduleName).toStdString() << ")";
        ss << ".createInstance(" << appID;
        if (istoolsetScript) {
            ss << ",\"\"";
        } else {
            ss << ", " << appID << "." << containerFullySpecifiedName;
        }
        ss << ")\n";
        std::string err;
        std::string output;
        bool ok;
        const int exporterVersion = pyPlugExporterVersion( modulePath + moduleName + QString::fromUtf8(".py") );
        {
            // A PyPlug saved when a param that doesn't animate had keyframes replays them: they are dropped below,
            // keeping the first one by time, as for a Python project (runPythonProjectScript())
            Project::KeepKeysOfNonAnimatingKnobs_RAII keepKeys( getProject() );
            // the rules of the Natron that exported the PyPlug (PyPlugExporterRules)
            const PyPlugExporterRules exporterRules(&_imp->runningScriptOfNatron26File, &_imp->creatingPyPlugExportedBefore26, exporterVersion);
            ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(ss.str(), &err, &output);
        }
        const ProjectPtr project = getProject();
        if ( !project->keepsKeysOfNonAnimatingKnobs() && !project->isLoadingProjectInternal() ) {
            // outside the script of a .py project and the restoration of the nodes of an .ntp, which drop them all when
            // they end (also, e.g., in the afterProjectLoad callback of an .ntp load), and also if createInstance()
            // failed: the keyframes that createInstance() set on other nodes or on the project too
            project->dropKeyFramesOfNonAnimatingKnobs();
        } else if (ok && containerNode) {
            // in the load of a project: those of the PyPlug now, so that the project's keyframes, which the load
            // sets next, win over the PyPlug's, as in an .ntp load
            NodesList nodes;
            NodeGroup* isGroup = dynamic_cast<NodeGroup*>( containerNode->getEffectInstance().get() );
            if (isGroup) {
                isGroup->getNodes_recursive(nodes, false);
            }
            nodes.push_front(containerNode);
            Project::dropKeyFramesOfNonAnimatingKnobs(nodes);
        }
        if (!ok) {
            if ( args.getProperty<bool>(kCreateNodeArgsPropSilent) && args.getProperty<bool>(kCreateNodeArgsPropOutOfProject) ) {
                // a node that the user doesn't see, such as the node of an older version of a PyPlug that an upgrade
                // makes to compare with (NodeUpgrade.cpp): no dialog for each node, the error is printed and in the
                // error log. Other silent creations (a project load, Python's app.createNode()) still show it.
                const QString title = tr("Group plugin creation error");
                std::cerr << title.toStdString() << ": " << err << std::endl;
                appPTR->writeToErrorLog_mt_safe( title, QDateTime::currentDateTime(), QString::fromUtf8( err.c_str() ), false, LogEntry::LogEntryColor(), true /*printed*/ );
            } else {
                Dialogs::errorDialog(tr("Group plugin creation error").toStdString(), err);
            }
            if (containerNode) {
                containerNode->destroyNode(false, false);
            }

            return node;
        } else {
            if ( !output.empty() ) {
                appendPlainTextToScriptEditor(output);
            }
            node = containerNode;
        }
        // told by the refresh of the toolset's trees below, by onGroupCreationFinished(), or by the caller (a paste, a
        // project load)
        inputsConnected.keep();

        // The saved state of the PyPlug node (a project, a copy) replaces the one that the script set. A node saved by
        // Natron 2.6 or later has every parameter that has an expression, a link or another value than its default,
        // and every user parameter (NodeSerialization): its saved state is the whole state, also without an expression
        // or a link that the script set on one of its parameters (#2539), as for the nodes inside it
        // (Node::loadSavedValuesOverScript()). Older versions didn't save a parameter with an expression and the
        // default value: the saved values only go over the script's, as in Natron 2.5.
        if (serialization && !istoolsetScript) {
            containerNode->loadKnobs( *serialization, false, NodePtr(), serialization->isSavedByNatron26OrLater() );
        }
    } //FlagSetter fs(true,&_imp->_creatingGroup,&_imp->creatingGroupMutex);

    if (istoolsetScript) {
        // Nothing else refreshes the nodes that the toolset created and connected: refresh their trees, which tells
        // their effects that their inputs are connected (#1100), once the tree and the PyPlug flag have ended, as for the
        // other node trees. Within a larger node tree creation (a toolset run from a script that creates one), the
        // outermost one's refresh does it.
        if ( !isCreatingNodeTree() ) {
            const NodeCollectionPtr collection = group ? group : NodeCollectionPtr( getProject() );
            collection->forceComputeInputDependentDataOnAllTrees();
        }

        return NodePtr();
    }

    ///Now that the group is created and all nodes loaded, autoconnect the group like other nodes.
    bool autoConnect = args.getProperty<bool>(kCreateNodeArgsPropAutoConnect);
    onGroupCreationFinished(node, serialization, autoConnect);

    return node;
} // AppInstance::createNodeFromPythonModule

void
AppInstance::setGroupLabelIDAndVersion(const NodePtr& node,
                                       const QString& pythonModulePath,
                                       const QString &pythonModule)
{
    assert(node);
    if (!node) {
        throw std::logic_error(__func__);
    }
    std::string pluginID, pluginLabel, iconFilePath, pluginGrouping, description;
    unsigned int version;
    bool istoolset;

    if ( NATRON_PYTHON_NAMESPACE::getGroupInfos(pythonModulePath.toStdString(), pythonModule.toStdString(), &pluginID, &pluginLabel, &iconFilePath, &pluginGrouping, &description, &istoolset, &version) ) {
        QString groupingStr = QString::fromUtf8( pluginGrouping.c_str() );
        QStringList groupingSplits = groupingStr.split( QLatin1Char('/') );
        std::list<std::string> stdGrouping;
        for (QStringList::iterator it = groupingSplits.begin(); it != groupingSplits.end(); ++it) {
            stdGrouping.push_back( it->toStdString() );
        }

        node->setPluginIDAndVersionForGui(stdGrouping, pluginLabel, pluginID, description, iconFilePath, version);
        node->setPluginPythonModule( QString( pythonModulePath + pythonModule + QString::fromUtf8(".py") ).toStdString() );
    }
}

// The PyPlug of a Group made from the nodes that a project, a copy or a Python script saved for it, not by its script:
// a project saved by Natron 2.6 or later, or a copy, has another version of the PyPlug than the installed one, or one
// that is not installed, or "Load PyPlugs in projects from .py if possible" is off
// (NodeCollectionSerialization::isMadeByInstalledScript()). The node keeps the saved PyPlug ID and version, so that
// it is saved back as that PyPlug (#2950), and gets the directory of the installed script, found as when the project
// is loaded (#1920), even if the project saved only a file name or a path of another machine (its resources, the
// export dialog). Its label, grouping, description and icon are those of the installed script of the same ID (of any
// version), or its module name alone.
void
AppInstance::setSavedGroupPyPlug(const NodePtr& node,
                                 const std::string& savedModule,
                                 const std::string& savedID,
                                 unsigned int savedVersion)
{
    assert(node);
    QString pythonModulePath = NodeCollectionSerialization::findPyPlugScript(savedModule);
    if ( pythonModulePath.isEmpty() ) {
        pythonModulePath = QString::fromUtf8( savedModule.c_str() );
    }
    // a file name alone, which was not found, has no path: the module is imported by its name
    QString moduleName = NodeCollectionSerialization::pyPlugFileName(pythonModulePath);
    const QString modulePath = pythonModulePath.left( pythonModulePath.size() - moduleName.size() );
    QtCompat::removeFileExtension(moduleName);
    if ( savedID.empty() || (savedID == PLUGINID_NATRON_GROUP) ) {
        // an old project, which saved the Group plug-in ID of a PyPlug (see NodeSerialization::loadAfterScriptName()):
        // the installed PyPlug, if its script can be imported
        setGroupLabelIDAndVersion(node, modulePath, moduleName);
        node->setPyPlugFromSavedGroup(true);

        return;
    }
    std::string pluginID, pluginLabel, iconFilePath, pluginGrouping, description;
    unsigned int version;
    bool istoolset;
    const bool hasInfos = NATRON_PYTHON_NAMESPACE::getGroupInfos(modulePath.toStdString(), moduleName.toStdString(), &pluginID, &pluginLabel, &iconFilePath,
                                                                 &pluginGrouping, &description, &istoolset, &version);
    if ( !hasInfos || (pluginID != savedID) ) {
        pluginLabel = moduleName.toStdString();
        iconFilePath.clear();
        pluginGrouping.clear();
        description.clear();
    }
    QString module = modulePath + moduleName + QString::fromUtf8(".py");
    if ( hasInfos && (pluginID != savedID) ) {
        // the script found is another PyPlug, whose script has the same file name: the node keeps the saved module
        module = QString::fromUtf8( savedModule.c_str() );
        if ( !module.endsWith( QString::fromUtf8(".py") ) ) {
            module.append( QString::fromUtf8(".py") );
        }
    }
    std::list<std::string> grouping;
    const QStringList groupingSplits = QString::fromUtf8( pluginGrouping.c_str() ).split( QLatin1Char('/'), Qt::SkipEmptyParts );
    for (const QString& g : groupingSplits) {
        grouping.push_back( g.toStdString() );
    }
    node->setPluginIDAndVersionForGui(grouping, pluginLabel, savedID, description, iconFilePath, savedVersion);
    node->setPluginPythonModule( module.toStdString() );
    node->setPyPlugFromSavedGroup(true);
}

NodePtr
AppInstance::createReader(const std::string& filename,
                          CreateNodeArgs& args)
{
    std::string pluginID;

    args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, filename);
    std::string canonicalFilename = filename;
    getProject()->canonicalizePath(canonicalFilename);

    int firstFrame, lastFrame;
    Node::getOriginalFrameRangeForReader(pluginID, canonicalFilename, &firstFrame, &lastFrame);
    std::vector<int> originalRange(2);
    originalRange[0] = firstFrame;
    originalRange[1] = lastFrame;
    args.addParamDefaultValueN<int>(kReaderParamNameOriginalFrameRange, originalRange);

    return createNode(args);
}

NodePtr
AppInstance::createWriter(const std::string& filename,
                          CreateNodeArgs& args,
                          int firstFrame,
                          int lastFrame)
{
    args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, filename);
    if ( (firstFrame != std::numeric_limits<int>::min()) && (lastFrame != std::numeric_limits<int>::max()) ) {
        args.addParamDefaultValue<int>("frameRange", 2);
        args.addParamDefaultValue<int>("firstFrame", firstFrame);
        args.addParamDefaultValue<int>("lastFrame", lastFrame);
    }

    return createNode(args);
}

static std::string removeTrailingDigits(const std::string& str)
{
    if (str.empty()) {
        return std::string();
    }
    std::size_t i = str.size() - 1;
    while (i > 0 && std::isdigit(str[i])) {
        --i;
    }

    if (i == 0) {
        // Name only consists of digits
        return std::string();
    }

    return str.substr(0, i + 1);
}

/**
 * @brief An inspector node is like a viewer node with hidden inputs that unfolds one after another.
 * This functions returns the number of inputs to use for inspectors or 0 for a regular node.
 **/
static bool
isEntitledForInspector(Plugin* plugin,
                       OFX::Host::ImageEffect::Descriptor* ofxDesc)
{
    if ( ( plugin->getPluginID() == QString::fromUtf8(PLUGINID_NATRON_VIEWER) ) ||
         ( plugin->getPluginID() == QString::fromUtf8(PLUGINID_NATRON_ROTOPAINT) ) ||
         ( plugin->getPluginID() == QString::fromUtf8(PLUGINID_NATRON_ROTO) ) ) {
        return true;
    }

    if (!ofxDesc) {
        return false;
    }

    // Find the number of inputs that share the same basename

    int nInputsWithSameBasename = 0;

    std::string baseInputName;

    // We need a boolean here because the baseInputName may be empty in the case input names only contain numbers
    bool baseInputNameSet = false;

    const std::vector<OFX::Host::ImageEffect::ClipDescriptor*>& clips = ofxDesc->getClipsByOrder();
    int nInputs = 0;
    for (std::vector<OFX::Host::ImageEffect::ClipDescriptor * >::const_iterator it = clips.begin(); it != clips.end(); ++it) {
        if ( !(*it)->isOutput() ) {
            ++nInputs;
            if (!baseInputNameSet) {
                baseInputName = removeTrailingDigits((*it)->getName());
                baseInputNameSet = true;
                nInputsWithSameBasename = 1;
            } else {
                std::string thisBaseName = removeTrailingDigits((*it)->getName());
                if (thisBaseName == baseInputName) {
                    ++nInputsWithSameBasename;
                }
            }
        }
    }
    return nInputs > 4 && nInputsWithSameBasename >= 4;

}

NodePtr
AppInstance::createNodeInternal(CreateNodeArgs& args)
{
    NodePtr node;

    if (_imp->quitPending) {
        // e.g. a script that goes on after app.closeProject() or natron.quit(): the instance quits
        // from the event loop, and deletes its nodes (#1554)
        std::cerr << tr("Cannot create a node: this project is being closed.").toStdString() << std::endl;

        return node;
    }
    if ( getProject()->isRunningPythonProjectScript() ) {
        // the OpenColorIO configuration that the script set (before its nodes), which the plug-ins read
        getProject()->applyOcioConfigOfLoadedProject();
    }
    // A node made inside a Group that is not part of the project (the nodes that the script of a PyPlug made out of
    // the project makes inside it) is not part of it either: the project's callbacks don't see it, and it has no GUI
    if ( !args.getProperty<bool>(kCreateNodeArgsPropOutOfProject) ) {
        const NodeGroupPtr container = std::dynamic_pointer_cast<NodeGroup>( args.getProperty<NodeCollectionPtr>(kCreateNodeArgsPropGroupContainer) );
        const NodePtr containerNode = container ? container->getNode() : NodePtr();
        if ( containerNode && !containerNode->isPartOfProject() ) {
            args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
            args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
        }
    }
    Plugin* plugin = 0;
    QString findId;

    NodeSerializationPtr serialization = args.getProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization);
    bool trustPluginID = args.getProperty<bool>(kCreateNodeArgsPropTrustPluginID);
    QString argsPluginID = QString::fromUtf8(args.getProperty<std::string>(kCreateNodeArgsPropPluginID).c_str());
    int versionMajor = args.getProperty<int>(kCreateNodeArgsPropPluginVersion, 0);
    int versionMinor = args.getProperty<int>(kCreateNodeArgsPropPluginVersion, 1);

    //Roto has moved to a built-in plugin
    if ( (!trustPluginID || serialization) &&
         ( ( !_imp->_projectCreatedWithLowerCaseIDs && ( argsPluginID == QString::fromUtf8(PLUGINID_OFX_ROTO) ) ) || ( _imp->_projectCreatedWithLowerCaseIDs && ( argsPluginID == QString::fromUtf8(PLUGINID_OFX_ROTO).toLower() ) ) ) ) {
        findId = QString::fromUtf8(PLUGINID_NATRON_ROTO);
    } else {
        findId = argsPluginID;
    }

    bool isSilentCreation = args.getProperty<bool>(kCreateNodeArgsPropSilent);

    if ( findId == QString::fromUtf8(PLUGINID_NATRON_VIEWER) ) {
        // a Viewer is GUI data (see Project::fileHasGuiData()), even in background mode, which has none
        getProject()->onGuiDataSet();
        if ( appPTR->isBackground() && !serialization && !args.getProperty<bool>(kCreateNodeArgsPropOutOfProject) ) {
            // There are no Viewers in background mode: the group keeps it, as the Viewers of a project file
            // (NodeCollectionSerialization::restoreFromSerialization()), to save it with the project, and a script
            // sets its inputs and position with Group.setViewerWithoutGui() (#2241)
            NodeCollectionPtr group = args.getProperty<NodeCollectionPtr>(kCreateNodeArgsPropGroupContainer);
            if (!group) {
                group = getProject();
            }
            const std::string name = args.getProperty<std::string>(kCreateNodeArgsPropNodeInitialName);
            const std::string scriptName = group->createViewerWithoutGui(name);
            if ( !name.empty() && (scriptName != name) ) {
                // Group.setViewerWithoutGui(name) will not find it
                std::cerr << tr("Warning: the Viewer %1 is named %2: another node or Viewer has that name.")
                          .arg( QString::fromUtf8( name.c_str() ), QString::fromUtf8( scriptName.c_str() ) ).toStdString() << std::endl;
            }

            return node;
        }
    }


    NodePtr argsIOContainer = args.getProperty<NodePtr>(kCreateNodeArgsPropMetaNodeContainer);
    //If it is a reader or writer, create a ReadNode or WriteNode
    if (!argsIOContainer) {
        if ( ReadNode::isBundledReader( argsPluginID.toStdString(), wasProjectCreatedWithLowerCaseIDs() ) ) {
            args.addParamDefaultValue(kNatronReadNodeParamDecodingPluginID, argsPluginID.toStdString());
            if (versionMajor != -1) {
                // the version is that of the decoder, not of the Read node (#1681)
                args.addParamDefaultValueN<int>( kNatronReadNodeParamDecodingPluginVersion, std::vector<int> {versionMajor, versionMinor} );
                versionMajor = versionMinor = -1;
            }
            findId = QString::fromUtf8(PLUGINID_NATRON_READ);
        } else if ( WriteNode::isBundledWriter( argsPluginID.toStdString(), wasProjectCreatedWithLowerCaseIDs() ) ) {
            args.addParamDefaultValue(kNatronWriteNodeParamEncodingPluginID, argsPluginID.toStdString());
            if (versionMajor != -1) {
                // the version is that of the encoder, not of the Write node (#1681)
                args.addParamDefaultValueN<int>( kNatronWriteNodeParamEncodingPluginVersion, std::vector<int> {versionMajor, versionMinor} );
                versionMajor = versionMinor = -1;
            }
            findId = QString::fromUtf8(PLUGINID_NATRON_WRITE);
        }
    }

    try {
        // a project's node (.ntp, or the script of a Python project) keeps its major version with its highest minor,
        // offered or not (Plugin::isOffered())
        const bool offeredFirst = !( ( serialization && getProject()->isLoadingProject() ) ||
                                     getProject()->isRunningPythonProjectScript() );
        plugin = appPTR->getPluginBinary(findId, versionMajor, versionMinor, _imp->_projectCreatedWithLowerCaseIDs && serialization, offeredFirst);
    } catch (const std::exception & e1) {
        ///Ok try with the old Ids we had in Natron prior to 1.0
        try {
            plugin = appPTR->getPluginBinaryFromOldID(argsPluginID, versionMajor, versionMinor);
        } catch (const std::exception& e2) {
            if (!isSilentCreation) {
                Dialogs::errorDialog(tr("Plugin error").toStdString(),
                                     tr("Cannot load plug-in executable.").toStdString() + ": " + e2.what(), false );
            } else {
                std::cerr << tr("Cannot load plug-in executable.").toStdString() + ": " + e2.what() << std::endl;
            }
            return node;
        }
    }

    if (!plugin) {
        return node;
    }

    // A plug-in that the host doesn't offer (it can't render on this host, Plugin::isOffered()) gets no new node in the
    // project, even from Python (a toolset, a script given on the command line or --onload), or a paste. The nodes that
    // a project (.ntp, or the script of a Python project) or a PyPlug brings keep their plug-in: as the nodes that
    // exist when it stops being offered (AppManager::refreshOfferedPlugins()), they are disabled
    // (Node::isPluginUnavailable()). A node out of the project is no new node of the user's: the documentation's, or
    // the decoder that a Read node chose among the offered ones (AppManager::getReaderPluginIDForFileType()).
    std::string notOfferedReason;
    const bool offered = plugin->isOffered(&notOfferedReason);
    if ( !offered &&
         !getProject()->isLoadingProject() &&
         !getProject()->isRunningPythonProjectScript() &&
         !isCreatingPyPlug() &&
         !args.getProperty<bool>(kCreateNodeArgsPropOutOfProject) ) {
        const QString message = tr("Cannot create a node of %1: %2.")
                                .arg( argsPluginID, QString::fromUtf8( notOfferedReason.c_str() ) );
        if (!isSilentCreation) {
            Dialogs::errorDialog( tr("Plugin error").toStdString(), message.toStdString(), false );
        } else {
            std::cerr << message.toStdString() << std::endl;
        }

        return node;
    }

    bool allowUserCreatablePlugins = args.getProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins);
    // not offered: decided above
    const bool userCreatable = offered ? plugin->getIsUserCreatable() : ( !plugin->getIsForInternalUseOnly() && plugin->isActivated() );
    if ( !userCreatable && !allowUserCreatablePlugins ) {
        //The plug-in should not be instantiable by the user
        qDebug() << "Attempt to create" << argsPluginID << "which is not user creatable";

        return node;
    }


    /*
       If the plug-in is a PyPlug create it with createNodeFromPythonModule() except in the following situations:
       - The user speicifed in the Preferences that he/she prefers loading PyPlugs from their serialization in the .ntp
       file rather than load the Python script
       - The user is copy/pasting in which case we don't want to run the Python code which could override modifications
       made by the user on the original node
     */
    const QString& pythonModule = plugin->getPythonModule();
    if ( !pythonModule.isEmpty() ) {
        bool disableLoadFromScript = args.getProperty<bool>(kCreateNodeArgsPropDoNotLoadPyPlugFromScript);
        if (!disableLoadFromScript) {
            try {
                const NodePtr pyPlug = createNodeFromPythonModule(plugin, args);
                // the script of a Python project asked for a version of the PyPlug that is not installed: the load
                // lists it, as an .ntp load lists the PyPlugs of another version (#2950); not the PyPlugs that the
                // script of another PyPlug creates. Natron now writes every PyPlug node as its Group (#2991): these are
                // the scripts that earlier builds of Natron, or other programs, wrote
                if ( pyPlug && (versionMajor != -1) && (pyPlug->getMajorVersion() != versionMajor) &&
                     getProject()->isRunningPythonProjectScript() && !isCreatingPyPlug() ) {
                    getProject()->notePyPlugVersionOfPythonProject(pyPlug, versionMajor);
                }

                return pyPlug;
            } catch (const std::exception& e) {
                if (!isSilentCreation) {
                    Dialogs::errorDialog(tr("Plugin error").toStdString(),
                                         tr("Cannot create PyPlug:").toStdString() + e.what(), false );
                } else {
                    std::cerr << tr("Cannot create PyPlug").toStdString() + ": " + e.what() << std::endl;
                }
                return node;
            }
        } else {
            plugin = appPTR->getPluginBinary(QString::fromUtf8(PLUGINID_NATRON_GROUP), -1, -1, false);
            assert(plugin);
        }
    }

    std::string foundPluginID = plugin->getPluginID().toStdString();
    // At Python exit, the OFX plug-ins may already be unloaded (AppManager::cleanUpAtPythonExit(), #1557): the OFX
    // plug-in and descriptor of the Plugin dangle until ~AppManager
    if ( plugin->getOfxPlugin() && appPTR->areOFXPluginsUnloaded() ) {
        std::cerr << tr("Failed to create an instance of %1:").arg(argsPluginID).toStdString() << '\n'
                  << "the OpenFX plug-ins were unloaded (Natron is exiting)." << std::endl;

        return NodePtr();
    }
    ContextEnum ctx;
    OFX::Host::ImageEffect::Descriptor* ofxDesc = plugin->getOfxDesc(&ctx);

    if (!ofxDesc) {
        OFX::Host::ImageEffect::ImageEffectPlugin* ofxPlugin = plugin->getOfxPlugin();
        if (ofxPlugin) {
            try {
                //  Should this method be in AppManager?
                // ofxDesc = appPTR->getPluginContextAndDescribe(ofxPlugin, &ctx);
                ofxDesc = appPTR->getPluginContextAndDescribe(ofxPlugin, &ctx);
            } catch (const std::exception& e) {
                if (!isSilentCreation) {
                    errorDialog(tr("Error while creating node").toStdString(), tr("Failed to create an instance of %1:").arg(argsPluginID).toStdString()
                                + '\n' + e.what(), false);
                } else {
                    std::cerr << tr("Failed to create an instance of %1:").arg(argsPluginID).toStdString() + '\n' + e.what() << std::endl;
                    // e.g. a project load, which then says "see the error log" (PlaceholderNode::getMissingPluginReason())
                    appPTR->writeToErrorLog_mt_safe( tr("Error while creating node"), QDateTime::currentDateTime(),
                                                     tr("Failed to create an instance of %1:").arg(argsPluginID) + QLatin1Char(' ') + QString::fromUtf8( e.what() ), false, LogEntry::LogEntryColor(), true /*printed*/ );
                }
                return NodePtr();
            }

            assert(ofxDesc);
            plugin->setOfxDesc(ofxDesc, ctx);
        }
    }

    NodeCollectionPtr argsGroup = args.getProperty<NodeCollectionPtr>(kCreateNodeArgsPropGroupContainer);
    if (!argsGroup) {
        argsGroup = getProject();
    }

    bool useInspector = isEntitledForInspector(plugin, ofxDesc);

    if (!useInspector) {
        node = std::make_shared<Node>(shared_from_this(), argsGroup, plugin);
    } else {
        node = std::make_shared<InspectorNode>(shared_from_this(), argsGroup, plugin);
    }




    AddCreateNode_RAII creatingNode_raii(_imp.get(), node);

    {
        ///Furnace plug-ins don't handle using the thread pool
        SettingsPtr settings = appPTR->getCurrentSettings();
        if ( !isSilentCreation && foundPluginID.rfind("uk.co.thefoundry.furnace", 0) != std::string::npos &&
             ( settings->useGlobalThreadPool() || ( settings->getNumberOfParallelRenders() != 1) ) ) {
            StandardButtonEnum reply = Dialogs::questionDialog(tr("Warning").toStdString(),
                                                               tr("The settings of the application are currently set to use "
                                                                  "the global thread-pool for rendering effects.\n"
                                                                  "The Foundry Furnace "
                                                                  "is known not to work well when this setting is checked.\n"
                                                                  "Would you like to turn it off?").toStdString(), false);
            if (reply == eStandardButtonYes) {
                settings->setUseGlobalThreadPool(false);
                settings->setNumberOfParallelRenders(1);
            }
        }

        // If this is a stereo plug-in, check that the project has been set for multi-view
        if (!isSilentCreation) {
            const QStringList& grouping = plugin->getGrouping();
            if ( !grouping.isEmpty() && ( grouping[0] == QString::fromUtf8(PLUGIN_GROUP_MULTIVIEW) ) ) {
                int nbViews = getProject()->getProjectViewsCount();
                if (nbViews < 2) {
                    StandardButtonEnum reply = Dialogs::questionDialog(tr("Multi-View").toStdString(),
                                                                       tr("Using a multi-view node requires the project settings to be setup "
                                                                          "for multi-view.\n"
                                                                          "Would you like to setup the project for stereo?").toStdString(), false);
                    if (reply == eStandardButtonYes) {
                        getProject()->setupProjectForStereo();
                    }
                }
            }
        }
    }


    //if (args.addToProject) {
    //Add the node to the project before loading it so it is present when the python script that registers a variable of the name
    //of the node works
    if (argsGroup) {
        argsGroup->addNode(node);
    }
    //}
    assert(node);
    try {
        node->load(args);
    } catch (const std::exception & e) {
        if (argsGroup) {
            argsGroup->removeNode(node.get());
        }
        std::string error( e.what() );
        if ( !error.empty() ) {
            std::string title("Error while creating node");
            std::string message = title + " " + foundPluginID + ": " + e.what();
            std::cerr << message.c_str() << std::endl;
            if (!isSilentCreation) {
                errorDialog(title, message, false);
            } else {
                // e.g. a project load, which then says "see the error log" (PlaceholderNode::getMissingPluginReason())
                appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( title.c_str() ), QDateTime::currentDateTime(), QString::fromUtf8( message.c_str() ), false, LogEntry::LogEntryColor(), true /*printed*/ );
            }
        }

        return NodePtr();
    }

    // A node that the script of a PyPlug exported by Natron 2.5 creates: the script sets only the values that 2.5 saw
    // as changed (exportKnobValues()), each dimension of a Tracker's Transform center and CornerPin points keeps the
    // value of Natron 2.5 otherwise (#3160), and so do the knobs whose default changed in Natron 2.6
    // (EffectInstance::keepNatron25DefaultValue()), as in a project of Natron 2.5 (Node::loadKnobs())
    if ( !serialization && _imp->creatingPyPlugExportedBefore26 ) {
        const TrackerContextPtr tracker = node->getTrackerContext();
        const EffectInstancePtr effect = node->getEffectInstance();
        for (const KnobIPtr& knob : node->getKnobs()) {
            if (tracker) {
                tracker->keepNatron25DefaultValue(knob);
            }
            if (effect) {
                effect->keepNatron25DefaultValue(knob);
            }
        }
    }

    // a Read or Write node that a Python project's script creates itself (see ProjectScriptRecord)
    if ( _imp->projectScriptRecord && ( QThread::currentThread() == qApp->thread() ) &&
         ( dynamic_cast<ReadNode * >( node->getEffectInstance().get() ) || dynamic_cast<WriteNode * >( node->getEffectInstance().get() ) ) ) {
        QMutexLocker k(&_imp->creatingGroupMutex);
        if (_imp->creatingPythonModule == 0) {
            _imp->projectScriptRecord->ioNodes.push_back(node);
        }
    }

    NodePtr multiInstanceParent = node->getParentMultiInstance();


    // no GUI for the nodes that the script of a PyPlug made without a GUI makes (createNodeFromPythonModule())
    bool createGui = !_imp->_creatingInternalNode;
    bool argsNoNodeGui = args.getProperty<bool>(kCreateNodeArgsPropNoNodeGUI);
    if (argsNoNodeGui) {
        createGui = false;
    }
    if (createGui) {
        try {
            createNodeGui(node, multiInstanceParent, args);
        } catch (const std::exception& e) {
            node->destroyNode(true, false);
            if (!isSilentCreation) {
                std::string title("Error while creating node");
                std::string message = title + " " + foundPluginID + ": " + e.what();
                qDebug() << message.c_str();
                errorDialog(title, message, false);
            }
            return NodePtr();
        }
    }

    NodeGroupPtr isGrp = std::dynamic_pointer_cast<NodeGroup>( node->getEffectInstance()->shared_from_this() );

    if (isGrp) {
        bool autoConnect = args.getProperty<bool>(kCreateNodeArgsPropAutoConnect);
        bool createInitialNodes = !args.getProperty<bool>(kCreateNodeArgsPropNodeGroupDisableCreateInitialNodes);
        if (serialization) {
            if ( !serialization->getPythonModule().empty() ) {
                setSavedGroupPyPlug( node, serialization->getPythonModule(), serialization->getPluginID(), serialization->getPythonModuleVersion() );
                // the lock of its graph, which its script hid (#3006)
                isGrp->setSubGraphEditable( serialization->isSubGraphEditable() );
            }
            onGroupCreationFinished(node, serialization, autoConnect);
        } else if ( createInitialNodes && !serialization  && createGui && !_imp->_creatingGroup && (isGrp->getPluginID() == PLUGINID_NATRON_GROUP) ) {
            //if the node is a group and we're not loading the project, create one input and one output
            NodePtr input, output;

            {
                CreateNodeArgs args(PLUGINID_NATRON_OUTPUT, isGrp);
                args.setProperty(kCreateNodeArgsPropAutoConnect, false);
                args.setProperty(kCreateNodeArgsPropAddUndoRedoCommand, false);
                args.setProperty(kCreateNodeArgsPropSettingsOpened, false);
                output = createNode(args);
                if (output) {
                    try {
                        output->setLabel("Output");
                    } catch (...) {
                    }
                }
            }
            {
                CreateNodeArgs args(PLUGINID_NATRON_INPUT, isGrp);
                args.setProperty(kCreateNodeArgsPropAutoConnect, false);
                args.setProperty(kCreateNodeArgsPropAddUndoRedoCommand, false);
                args.setProperty(kCreateNodeArgsPropSettingsOpened, false);
                input = createNode(args);
            }
            if ( input && output && !output->getInput(0) ) {
                output->connectInput(input, 0);

                // without a GUI, the nodes have no position (see Node::setPosition())
                if ( output->hasGuiData() ) {
                    double x, y;
                    output->getPosition(&x, &y);
                    y -= 100;
                    input->setPosition(x, y);
                }
            }
            onGroupCreationFinished(node, serialization, autoConnect);

            ///Now that the group is created and all nodes loaded, autoconnect the group like other nodes.
        }
    }

    return node;
} // createNodeInternal

NodePtr
AppInstance::createNode(CreateNodeArgs & args)
{
    NodePtr node = createNodeInternal(args);

    // a node that a script creates (a Python project, a PyPlug, a toolset) gets, once the outermost script has ended,
    // the states of its masks and layers that the script didn't set (RefreshStatesNotDerived_RAII, #3026)
    if ( node && isCreatingPythonGroup() ) {
        addNodeWithStatesNotDerived(node);
    }

    // The load of a node created from a saved state (a node of a pasted tree or of a PyPlug, or a node created from a
    // serialization) ends when it is created, or with its tree; a project load ends with the project
    // (ProjectPrivate::restoreFromSerialization()). Then the menus restored by index forget their saved option.
    if ( node && !getProject()->isLoadingProject() ) {
        bool inTree = false;
        {
            QMutexLocker k(&_imp->creatingGroupMutex);
            inTree = _imp->_creatingTree > 0;
            if (inTree) {
                _imp->nodesCreatedInTree.push_back(node);
            }
        }
        if (!inTree) {
            node->forgetSavedChoiceOptions();
        }
    }

    return node;
}

int
AppInstance::getAppID() const
{
    return _imp->_appID;
}

void
AppInstance::exportDocs(const QString path)
{
    if ( !path.isEmpty() ) {
        // Generate a MD for each plugin
        // IMPORTANT: this code is *very* similar to DocumentationManager::handler(...) is section "_group.html"
        std::list<std::string> pluginIDs = appPTR->getPluginIDs();
        for (std::list<std::string>::iterator it = pluginIDs.begin(); it != pluginIDs.end(); ++it) {
            QString pluginID = QString::fromUtf8( it->c_str() );
            if ( !pluginID.isEmpty() ) {
                Plugin* plugin = 0;
                QString pluginID = QString::fromUtf8( it->c_str() );
                plugin = appPTR->getPluginBinary(pluginID, -1, -1, false);
                if ( DocumentationGroups::isDocumented(plugin) ) {
                    CreateNodeArgs args( pluginID.toStdString(), NodeCollectionPtr() );
                    args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
                    args.setProperty(kCreateNodeArgsPropOutOfProject, true);
                    args.setProperty(kCreateNodeArgsPropSilent, true);
                    qDebug() << pluginID;
                    // IMPORTANT: this code is *very* similar to DocumentationManager::handler(...) is section "_plugin.html"
                    NodePtr node = createNode(args);
                    if ( node &&
                         pluginID != QString::fromUtf8(PLUGINID_NATRON_READ) &&
                         pluginID != QString::fromUtf8(PLUGINID_NATRON_WRITE) ) {
                        EffectInstancePtr effectInstance = node->getEffectInstance();
                        if ( effectInstance && effectInstance->isReader() ) {
                            ReadNode* isReadNode = dynamic_cast<ReadNode*>( effectInstance.get() );

                            if (isReadNode) {
                                NodePtr subnode = isReadNode->getEmbeddedReader();
                                if (subnode) {
                                    node = subnode;
                                }
                            }
                        } else if ( effectInstance && effectInstance->isWriter() ) {
                            WriteNode* isWriteNode = dynamic_cast<WriteNode*>( effectInstance.get() );

                            if (isWriteNode) {
                                NodePtr subnode = isWriteNode->getEmbeddedWriter();
                                if (subnode) {
                                    node = subnode;
                                }
                            }
                        }
                    }
                    if (node) {
                        QDir mdDir(path);
                        if ( !mdDir.exists() ) {
                            mdDir.mkpath(path);
                        }

                        mdDir.mkdir(QLatin1String("plugins"));
                        mdDir.cd(QLatin1String("plugins"));

                        QFile imgFile( plugin->getIconFilePath() );
                        if ( imgFile.exists() ) {
                            QString dstPath = mdDir.absolutePath() + QString::fromUtf8("/") + pluginID + QString::fromUtf8(".png");
                            if (QFile::exists(dstPath)) {
                                QFile::remove(dstPath);
                            }
                            if ( !imgFile.copy(dstPath) ) {
                                std::cout << "ERROR: failed to copy image: " << imgFile.fileName().toStdString() << std::endl;
                            }
                        }

                        QString md = node->makeDocumentation(false);
                        QFile mdFile( mdDir.absolutePath() + QString::fromUtf8("/") + pluginID + QString::fromUtf8(".md") );
                        if ( mdFile.open(QIODevice::Text | QIODevice::WriteOnly) ) {
                            QTextStream out(&mdFile);
                            out << md;
                            mdFile.close();
                        } else {
                            std::cout << "ERROR: failed to write to file: " << mdFile.fileName().toStdString() << std::endl;
                        }
                    }
                }
            }
        }

        // Generate RST for the Reference Guide, the Nodes page and the node groups.
        // IMPORTANT: this code is *very* similar to DocumentationManager::handler in the "_group.html" and "_nodes.html" sections
        const QString doNotEdit = QString::fromUtf8(".. ") + tr("Do not edit this file! It is generated automatically by %1 itself.").arg ( QString::fromUtf8( NATRON_APPLICATION_NAME) ) + QString::fromUtf8("\n\n");
        const QString titleUnderline = QString::fromUtf8("\n============================================================\n\n");
        const QString toctree = QString::fromUtf8(".. toctree::\n"
                                                  "    :maxdepth: 1\n\n");
        const QString groupsHelp = tr("Node groups are available by clicking on buttons in the left toolbar, or by right-clicking the mouse in the Node Graph area.");

        QString refMD;
        refMD.append(doNotEdit);
        refMD.append( QString::fromUtf8(".. _reference-guide:\n\n") );
        refMD.append( tr("Reference Guide") );
        refMD.append(titleUnderline);
        refMD.append( tr("The first section in this manual describes the various options available from the %1 preference settings. The next section gives the documentation for the various environment variables that may be used to control %1's behavior. The last section documents every node in %1, organized by node group.")
                      .arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) );
        refMD.append( QString::fromUtf8("\n\n") );
        refMD.append(toctree);
        refMD.append( QString::fromUtf8("    _prefs.rst\n") );
        refMD.append( QString::fromUtf8("    _environment.rst\n") );
        refMD.append( QString::fromUtf8("    _nodes.rst\n") );

        QString nodesMD;
        nodesMD.append(doNotEdit);
        nodesMD.append( QString::fromUtf8(".. _reference-nodes:\n\n") );
        nodesMD.append( tr("Nodes") );
        nodesMD.append(titleUnderline);
        nodesMD.append( tr("The following sections contain documentation about every node in %1, with one section for each node group.").arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) + QLatin1Char(' ') + groupsHelp );
        nodesMD.append( QString::fromUtf8("\n\n") );
        nodesMD.append(toctree);

        DocumentationGroups docGroups;
        Q_FOREACH (const QString &groupId, docGroups.getTopLevelGroupIds()) {
            nodesMD.append( QString::fromUtf8("    _group") + groupId + QString::fromUtf8(".rst\n") );
        }

        Q_FOREACH (const QString &groupId, docGroups.getGroupIds()) {
            const DocumentationGroups::Group* group = docGroups.getGroup(groupId);
            assert(group);
            QString groupLabel = DocumentationGroups::makeGroupLabel(group->path);
            QString plugMD;

            plugMD.append(doNotEdit);
            plugMD.append( DocumentationGroups::makeGroupTitle(group->path) );
            plugMD.append(titleUnderline);
            if ( group->subGroupIds.isEmpty() ) {
                plugMD.append( tr("The following sections contain documentation about every node in the %1 group.").arg(groupLabel) );
            } else {
                plugMD.append( tr("The following sections contain documentation about every node in the %1 group, starting with its sub-groups.").arg(groupLabel) );
            }
            plugMD.append( QLatin1Char(' ') + groupsHelp );
            plugMD.append( QString::fromUtf8("\n\n") );
            plugMD.append(toctree);
            Q_FOREACH (const QString &subGroupId, group->subGroupIds) {
                // short title in the toctree (sidebar and this page), the sub-group page keeps its full title
                const DocumentationGroups::Group* subGroup = docGroups.getGroup(subGroupId);
                assert(subGroup);
                plugMD.append( QString::fromUtf8("    ") + DocumentationGroups::makeSubGroupTitle(subGroup->path) +
                               QString::fromUtf8(" <_group") + subGroupId + QString::fromUtf8(".rst>\n") );
            }
            for (QMultiMap<QString, QString>::const_iterator i = group->pluginsByLabel.constBegin();
                 i != group->pluginsByLabel.constEnd();
                 ++i) {
                plugMD.append( QString::fromUtf8("    plugins/") + i.value() + QString::fromUtf8(".rst\n") );
            }

            QFile plugFile( path + QString::fromUtf8("/_group") + groupId + QString::fromUtf8(".rst") );
            plugMD.append( QString::fromUtf8("\n") );
            if ( plugFile.open(QIODevice::Text | QIODevice::WriteOnly | QIODevice::Truncate) ) {
                QTextStream out(&plugFile);
                out << plugMD;
                plugFile.close();
            }
        }

        // Generate RST for the Reference Guide and the Nodes page
        QFile refFile( path + QString::fromUtf8("/_group.rst") );
        refMD.append( QString::fromUtf8("\n") );
        if ( refFile.open(QIODevice::Text | QIODevice::WriteOnly | QIODevice::Truncate) ) {
            QTextStream out(&refFile);
            out << refMD;
            refFile.close();
        }
        QFile nodesFile( path + QString::fromUtf8("/_nodes.rst") );
        nodesMD.append( QString::fromUtf8("\n") );
        if ( nodesFile.open(QIODevice::Text | QIODevice::WriteOnly | QIODevice::Truncate) ) {
            QTextStream out(&nodesFile);
            out << nodesMD;
            nodesFile.close();
        }

        // Generate MD for settings
        SettingsPtr settings = appPTR->getCurrentSettings();
        QString prefsMD = settings->makeHTMLDocumentation(false);
        QFile prefsFile( path + QString::fromUtf8("/_prefs.md") );
        if ( prefsFile.open(QIODevice::Text | QIODevice::WriteOnly | QIODevice::Truncate) ) {
            QTextStream out(&prefsFile);
            out << prefsMD;
            prefsFile.close();
        }
    }
} // AppInstance::exportDocs

NodePtr
AppInstance::getNodeByFullySpecifiedName(const std::string & name) const
{
    return _imp->_currentProject->getNodeByFullySpecifiedName(name);
}

ProjectPtr
AppInstance::getProject() const
{
    return _imp->_currentProject;
}

TimeLinePtr
AppInstance::getTimeLine() const
{
    return _imp->_currentProject->getTimeLine();
}

void
AppInstance::errorDialog(const std::string & title,
                         const std::string & message,
                         bool /*useHtml*/) const
{
    std::cout << "ERROR: " << title + ": " << message << std::endl;
}

void
AppInstance::errorDialog(const std::string & title,
                         const std::string & message,
                         bool* stopAsking,
                         bool /*useHtml*/) const
{
    std::cout << "ERROR: " << title + ": " << message << std::endl;

    *stopAsking = false;
}

void
AppInstance::warningDialog(const std::string & title,
                           const std::string & message,
                           bool /*useHtml*/) const
{
    std::cout << "WARNING: " << title + ": " << message << std::endl;
}

void
AppInstance::warningDialog(const std::string & title,
                           const std::string & message,
                           bool* stopAsking,
                           bool /*useHtml*/) const
{
    std::cout << "WARNING: " << title + ": " << message << std::endl;

    *stopAsking = false;
}

void
AppInstance::informationDialog(const std::string & title,
                               const std::string & message,
                               bool /*useHtml*/) const
{
    std::cout << "INFO: " << title + ": " << message << std::endl;
}

void
AppInstance::informationDialog(const std::string & title,
                               const std::string & message,
                               bool* stopAsking,
                               bool /*useHtml*/) const
{
    std::cout << "INFO: " << title + ": " << message << std::endl;

    *stopAsking = false;
}

StandardButtonEnum
AppInstance::questionDialog(const std::string & title,
                            const std::string & message,
                            bool /*useHtml*/,
                            StandardButtons /*buttons*/,
                            StandardButtonEnum /*defaultButton*/) const
{
    std::cout << "QUESTION: " << title + ": " << message << std::endl;

    return eStandardButtonYes;
}

void
AppInstance::triggerAutoSave()
{
    _imp->_currentProject->triggerAutoSave();
}

void
AppInstance::startWritersRenderingFromNames(bool enableRenderStats,
                                            bool doBlockingRender,
                                            const std::list<std::string>& writers,
                                            const std::list<std::pair<int, std::pair<int, int> > >& frameRanges,
                                            unsigned int mipMapLevel)
{
    std::list<RenderWork> renderers;

    if ( !writers.empty() ) {
        for (std::list<std::string>::const_iterator it = writers.begin(); it != writers.end(); ++it) {
            const std::string& writerName = *it;
            NodePtr node = getNodeByFullySpecifiedName(writerName);

            if (!node) {
                std::string exc(writerName);
                exc.append( tr(" does not belong to the project file. Please enter a valid Write node script-name.").toStdString() );
                throw std::invalid_argument(exc);
            } else {
                if ( !node->isOutputNode() ) {
                    std::string exc(writerName);
                    exc.append( tr(" is not an output node! It cannot render anything.").toStdString() );
                    throw std::invalid_argument(exc);
                }
                ViewerInstance* isViewer = node->isEffectViewer();
                if (isViewer) {
                    throw std::invalid_argument("Internal issue with the project loader...viewers should have been evicted from the project.");
                }

                if (node->isNodeDisabled() || !node->isActivated()) {
                    continue;
                }
                OutputEffectInstance* effect = dynamic_cast<OutputEffectInstance*>( node->getEffectInstance().get() );
                assert(effect);

                for (std::list<std::pair<int, std::pair<int, int> > >::const_iterator it2 = frameRanges.begin(); it2 != frameRanges.end(); ++it2) {
                    RenderWork w(effect, it2->second.first, it2->second.second, it2->first, enableRenderStats);
                    renderers.push_back(w);
                }

                if ( frameRanges.empty() ) {
                    RenderWork r(effect, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), std::numeric_limits<int>::min(), enableRenderStats);
                    renderers.push_back(r);
                }
            }
        }
    } else {
        //start rendering for all writers found in the project
        std::list<OutputEffectInstance*> writers;
        getProject()->getWriters(&writers);
        // skipped with one warning, as the disabled ones are skipped: a stray Write node does not fail the render
        // of the others (#817)
        QStringList writersWithNoInput;

        for (std::list<OutputEffectInstance * >::const_iterator it2 = writers.begin(); it2 != writers.end(); ++it2) {
            assert(*it2);
            if (*it2) {

                if ((*it2)->getNode()->isNodeDisabled() || !(*it2)->getNode()->isActivated()) {
                    continue;
                }
                if ( AppInstancePrivate::hasNoInput(*it2) ) {
                    writersWithNoInput.push_back( QString::fromUtf8( (*it2)->getNode()->getFullyQualifiedName().c_str() ) );
                    continue;
                }

                for (std::list<std::pair<int, std::pair<int, int> > >::const_iterator it3 = frameRanges.begin(); it3 != frameRanges.end(); ++it3) {
                    RenderWork w(*it2, it3->second.first, it3->second.second, it3->first, enableRenderStats);
                    renderers.push_back(w);
                }

                if ( frameRanges.empty() ) {
                    RenderWork r(*it2, std::numeric_limits<int>::min(), std::numeric_limits<int>::max(), std::numeric_limits<int>::min(), enableRenderStats);
                    renderers.push_back(r);
                }
            }
        }
        if ( !writersWithNoInput.isEmpty() ) {
            const std::string message = tr("These Write nodes have no input and are not rendered: %1").arg( writersWithNoInput.join( QString::fromUtf8(", ") ) ).toStdString();
            if ( renderers.empty() ) {
                // not "missing a writer node"
                throw std::invalid_argument(message);
            }
            Dialogs::warningDialog(tr("Render").toStdString(), message);
        }
    }


    if ( renderers.empty() ) {
        throw std::invalid_argument("Project file is missing a writer node. This project cannot render anything.");
    }
    for (RenderWork& work : renderers) {
        work.mipMapLevel = mipMapLevel;
    }

    startWritersRendering(doBlockingRender, renderers);
} // AppInstance::startWritersRenderingFromNames

void
AppInstance::startWritersRendering(bool doBlockingRender,
                                   const std::list<RenderWork>& writers)
{
    if ( writers.empty() ) {
        return;
    }


    bool renderInSeparateProcess = appPTR->getCurrentSettings()->isRenderInSeparatedProcessEnabled();
    QString savePath;
    if (renderInSeparateProcess) {
        QString saveError;
        if ( !getProject()->saveProject_imp(QString(), QString::fromUtf8("RENDER_SAVE.ntp"), true, false, &savePath, &saveError) || savePath.isEmpty() ) {
            Dialogs::errorDialog( tr("Render").toStdString(), tr("Could not save the project for the render in a separate process: %1").arg(saveError).toStdString() );

            return;
        }
    }

    std::list<RenderQueueItem> itemsToQueue;
    for (std::list<RenderWork>::const_iterator it = writers.begin(); it != writers.end(); ++it) {
        const NodePtr writerNode = it->writer->getNode();
        if ( writerNode->isNodeDisabled() || !writerNode->isActivated() ) {
            AppInstancePrivate::reportRenderNotStarted( it->writer, tr("This node is disabled: it cannot render anything.") );
            continue;
        }
        if ( writerNode->isDestroyPending() ) {
            // Effect.destroyLater(): the main thread deletes it soon
            AppInstancePrivate::reportRenderNotStarted( it->writer,
                                                        tr("This node is being destroyed: it cannot render anything.") );
            continue;
        }
        if ( AppInstancePrivate::hasNoInput(it->writer) ) {
            AppInstancePrivate::reportRenderNotStarted( it->writer, tr("This node has no input: it cannot render anything.") );
            continue;
        }
        RenderQueueItem item;
        item.work = *it;
        item.writerAlive = std::dynamic_pointer_cast<OutputEffectInstance>( it->writer->shared_from_this() );
        if ( !_imp->validateRenderOptions(item.work, &item.work.firstFrame, &item.work.lastFrame, &item.work.frameStep) ) {
            continue;;
        }
        if ( QThread::currentThread() == qApp->thread() ) {
            writerNode->clearErrorOfRenderToDisk(true);
        }
        _imp->getSequenceNameFromWriter(it->writer, item.work.mipMapLevel, &item.sequenceName);
        item.savePath = savePath;

        // the frames validated above: those of App.render(), of a restart, or the writer's. The command line of a
        // render process can't give frames before 0 ("-5-10" is not a frame range): those render in this process,
        // rather than the writer's own frame range in the other one
        if ( renderInSeparateProcess && !ProcessHandler::frameRangeArgument(item.work.firstFrame, item.work.lastFrame,
                                                                            item.work.frameStep).isEmpty() ) {
            item.process = std::make_shared<ProcessHandler>(savePath, item.work.writer, item.work.firstFrame, item.work.lastFrame,
                                                            item.work.frameStep, item.work.mipMapLevel);
            QObject::connect( item.process.get(), SIGNAL(processFinished(int)), this, SLOT(onBackgroundRenderProcessFinished()) );
        } else {
            if (renderInSeparateProcess) {
                appendPlainTextToScriptEditor( tr("%1: frames before 0 can't be given to a render process: rendering in this process.")
                                               .arg( QString::fromUtf8( item.work.writer->getNode()->getFullyQualifiedName().c_str() ) ).toStdString() );
            }
            QObject::connect(item.work.writer->getRenderEngine().get(), SIGNAL(renderEnded()), this, SLOT(onQueuedRenderEnded()), Qt::UniqueConnection);
        }

        bool canPause = !item.work.writer->isVideoWriter();

        if (!it->isRestart) {
            notifyRenderStarted(item.sequenceName, item.work.firstFrame, item.work.lastFrame, item.work.frameStep, item.work.mipMapLevel, canPause,
                                item.work.writer, item.process);
        } else {
            notifyRenderRestarted(item.work.writer, item.process);
        }
        itemsToQueue.push_back(item);
    }
    if ( itemsToQueue.empty() ) {
        return;
    }

    if (appPTR->isBackground() || doBlockingRender) {
        // The renders run Python on other threads (the beforeRender and afterFrameRender callbacks,
        // expressions...): release the Python GIL while waiting for them if this thread holds it,
        // e.g. if a script or a callback triggered a render button (#1568). Nothing below touches
        // Python state: the callbacks take the GIL with PythonGILLocker.
        PythonGILUnlocker gilUnlocker; // if this thread holds the GIL
        //blocking call, we don't want this function to return pre-maturely, in which case it would kill the app
        if ( QThread::currentThread() == qApp->thread() ) {
            _imp->renderBlockingOnMainThread(itemsToQueue);
        } else {
            QtConcurrent::blockingMap( itemsToQueue, [&](RenderQueueItem item) {
                _imp->startRenderingFullSequence(true, item);
            });
        }
    } else {
        bool isQueuingEnabled = appPTR->getCurrentSettings()->isRenderQueuingEnabled();
        if (isQueuingEnabled) {
            QMutexLocker k(&_imp->renderQueueMutex);
            if ( !_imp->activeRenders.empty() ) {
                _imp->renderQueue.insert( _imp->renderQueue.end(), itemsToQueue.begin(), itemsToQueue.end() );

                return;
            } else {
                std::list<RenderQueueItem>::const_iterator it = itemsToQueue.begin();
                const RenderQueueItem& firstWork = *it;
                ++it;
                for (; it != itemsToQueue.end(); ++it) {
                    _imp->renderQueue.push_back(*it);
                }
                k.unlock();
                _imp->startRenderingFullSequence(false, firstWork);
            }
        } else {
            for (std::list<RenderQueueItem>::const_iterator it = itemsToQueue.begin(); it != itemsToQueue.end(); ++it) {
                _imp->startRenderingFullSequence(false, *it);
            }
        }
    }
} // AppInstance::startWritersRendering

void
AppInstancePrivate::getSequenceNameFromWriter(const OutputEffectInstance* writer,
                                              unsigned int mipMapLevel,
                                              QString* sequenceName)
{
    ///get the output file knob to get the name of the sequence
    const DiskCacheNode* isDiskCache = dynamic_cast<const DiskCacheNode*>(writer);

    assert(writer);
    if (!writer) {
        throw std::logic_error(__func__);
    }
    if (isDiskCache) {
        *sequenceName = tr("Caching");
    } else {
        *sequenceName = QString();
        // at a reduced scale, the writer writes to its Proxy File, when it has one (kOfxImageEffectProxyParamName:
        // "the parameter name to use in reader and writer contexts for the proxy file name", in the reader and writer
        // contexts extension of Natron's openfx headers, OFX_EXTENSIONS_TUTTLE in ofxImageEffect.h: not in the OFX
        // standard)
        KnobIPtr fileKnob = (mipMapLevel != 0) ? writer->getKnobByName(kOfxImageEffectProxyParamName) : KnobIPtr();
        if (!fileKnob) {
            fileKnob = writer->getKnobByName(kOfxImageEffectFileParamName);
        }
        if (fileKnob) {
            KnobStringBase* isString = dynamic_cast<KnobStringBase*>( fileKnob.get() );
            assert(isString);
            if (isString) {
                *sequenceName = QString::fromUtf8( isString->getValue().c_str() );
            }
        }
    }
}

bool
AppInstancePrivate::validateRenderOptions(const AppInstance::RenderWork& w,
                                          int* firstFrame,
                                          int* lastFrame,
                                          int* frameStep)
{
    ///validate the frame range to render
    if ( (w.firstFrame == std::numeric_limits<int>::min()) || (w.lastFrame == std::numeric_limits<int>::max()) ) {
        double firstFrameD, lastFrameD;
        w.writer->getFrameRange_public(w.writer->getHash(), &firstFrameD, &lastFrameD, true);
        if ( (firstFrameD == std::numeric_limits<int>::min()) || (lastFrameD == std::numeric_limits<int>::max()) ) {
            _publicInterface->getFrameRange(&firstFrameD, &lastFrameD);
        }

        *firstFrame = (int)firstFrameD;
        *lastFrame = (int)lastFrameD;
    } else {
        *firstFrame = w.firstFrame;
        *lastFrame = w.lastFrame;
    }
    // also for a range given to app.render() or on the command line ("-w Write1 3-1"), whose render never
    // finished (#817)
    if (*firstFrame > *lastFrame) {
        reportRenderNotStarted( w.writer, tr("First frame index in the sequence is greater than the last frame index.") );

        return false;
    }

    if ( (w.frameStep == std::numeric_limits<int>::max()) || (w.frameStep == std::numeric_limits<int>::min()) ) {
        ///Get the frame step from the frame step parameter of the Writer
        *frameStep = w.writer->getNode()->getFrameStepKnobValue();
    } else {
        *frameStep = std::max(1, w.frameStep);
    }

    return true;
}

void
AppInstancePrivate::reportRenderNotStarted(const OutputEffectInstance* writer,
                                           const QString& reason)
{
    Dialogs::errorDialog(writer->getNode()->getLabel_mt_safe(), reason.toStdString(), false);
    if ( appPTR->isBackground() ) {
        appPTR->setBackgroundRenderFailed();
    }
}

bool
AppInstancePrivate::hasNoInput(const OutputEffectInstance* writer)
{
    const NodePtr node = writer->getNode();

    return writer->isWriter() && (node->getNInputs() > 0) && !node->getInput(0);
}

// The blocking renders of items, started on other threads, while the main thread handles the changes of the values set
// on other threads during the renders (KnobHolder::endChanges()), e.g. by a beforeFrameRender callback: their knob changed
// handlers (an OpenFX plug-in's kOfxActionInstanceChanged, the Python callbacks) run while the renders go on, as the
// event loop runs them in an interactive render, and all of them have run when this returns. A command-line render
// runs no event loop (#2698).
void
AppInstancePrivate::renderBlockingOnMainThread(std::list<RenderQueueItem>& items)
{
    assert( QThread::currentThread() == qApp->thread() );
    QMutex finishedMutex;
    QWaitCondition finishedCond;
    std::size_t nFinished = 0;
    // counts a render as finished when it returns, also by an exception
    struct FinishedCounter
    {
        QMutex& mutex;
        QWaitCondition& cond;
        std::size_t& n;
        ~FinishedCounter()
        {
            QMutexLocker l(&mutex);
            ++n;
            cond.wakeOne();
        }
    };
    // The pool thread that runs an item only waits for the render threads (BlockingBackgroundRender::blockingRender()):
    // it gives its place in the pool back while it waits (QThreadPool::releaseThread()), so that the render, which
    // counts the active threads of the global pool (OutputSchedulerThread::adjustNumberOfThreads(), the multi-thread
    // suite, the tiles), gets as many threads as when the main thread waited for it. With several items, more than
    // maxThreadCount() + 1 of them (the most that blockingMap() on the main thread started) can then run at once, up to
    // all of them; with a pool of one thread, they run one after the other.
    struct PoolThreadReleaser
    {
        PoolThreadReleaser() { QThreadPool::globalInstance()->releaseThread(); }
        ~PoolThreadReleaser() { QThreadPool::globalInstance()->reserveThread(); }
        PoolThreadReleaser(const PoolThreadReleaser&) = delete;
        PoolThreadReleaser& operator=(const PoolThreadReleaser&) = delete;
    };
    QFuture<void> renders = QtConcurrent::map( items, [&](const RenderQueueItem & item) {
        FinishedCounter counter{finishedMutex, finishedCond, nFinished};
        PoolThreadReleaser releaser;
        startRenderingFullSequence(true, item);
    });
    {
        QMutexLocker l(&finishedMutex);
        while ( nFinished < items.size() ) {
            l.unlock();
            KnobHolder::handleChangesPostedToMainThread();
            l.relock();
            // a change posted meanwhile waits at most this long
            if ( nFinished < items.size() ) {
                finishedCond.wait(&finishedMutex, 20 /*ms*/);
            }
        }
    }
    renders.waitForFinished();
    // the changes posted by the end of the renders, and their ends (OutputEffectInstance::onRenderEnded()), which set the
    // values held on the nodes rendered to disk during their renders (EffectInstance::setDiskRenderInProgress())
    KnobHolder::handleChangesPostedToMainThread();

    // The effects released by the render threads during the render (a node deleted meanwhile) are destroyed on the
    // main thread when its event loop runs (GPUContextPool::EffectDeleter, #2240), which a command-line render may not
    // run again before exit: destroy them now, so that a plug-in instance (an open file) is not kept until then
    GPUContextPool* pool = appPTR->getGPUContextPool();
    if (pool) {
        while ( pool->destroyDetached() ) {
        }
    }
}

void
AppInstancePrivate::startRenderingFullSequence(bool blocking,
                                               const RenderQueueItem& w)
{
    if (blocking) {
        BlockingBackgroundRender backgroundRender(w.work.writer);
        backgroundRender.blockingRender(w.work.useRenderStats, w.work.firstFrame, w.work.lastFrame, w.work.frameStep, w.work.mipMapLevel); //< doesn't return before rendering is finished

        return;
    }


    {
        QMutexLocker k(&renderQueueMutex);
        activeRenders.push_back(w);
    }


    if (w.process) {
        w.process->startProcess();
    } else {
        w.work.writer->renderFullSequence(false, w.work.useRenderStats, NULL, w.work.firstFrame, w.work.lastFrame, w.work.frameStep, w.work.mipMapLevel);
    }
}

// After the end of the render (OutputEffectInstance::onRenderEnded()), its afterRender callback and the values held
// during it set: the next queued render, which may be one of the same writer, starts with them. The renderFinished()
// signal comes before that end.
void
AppInstance::onQueuedRenderEnded()
{
    RenderEngine* engine = qobject_cast<RenderEngine*>( sender() );

    if (!engine) {
        return;
    }
    OutputEffectInstancePtr effect = engine->getOutput();
    if (!effect) {
        return;
    }
    startNextQueuedRender( effect.get() );
}


void
AppInstance::removeRenderFromQueue(OutputEffectInstance* writer)
{
    QMutexLocker k(&_imp->renderQueueMutex);

    for (std::list<RenderQueueItem>::iterator it = _imp->renderQueue.begin(); it != _imp->renderQueue.end(); ++it) {
        if (it->work.writer == writer) {
            _imp->renderQueue.erase(it);
            break;
        }
    }
}

void
AppInstance::removeRendersOfClosedProject()
{
    // Called once the project's nodes stopped processing, before they are deleted (Project::reset(),
    // Project::closeProject_blocking()). All the items refer to writers of this project, or of a Precomp node of
    // this project (a Precomp's pre-render is queued here, its writer belongs to the Precomp's own instance, which
    // the Precomp node quits when it is deleted with the project):
    // - an active render in this process was stopped: its end is posted to the writer on the main thread
    //   (OutputEffectInstance::onRenderEnded()), and the writer may be deleted before it runs, so the render
    //   would stay active forever (hasRenderInProgress(), app.waitForRenders(), the next renders queued behind
    //   it, #1575): remove it;
    // - a queued render was never started, and its writer is deleted: remove it, whether it would run in this
    //   process (startRenderingFullSequence() would call renderFullSequence() on the deleted writer) or in a
    //   separate one (it would render a project that was closed, and its Progress panel task lost its node);
    // - an active render in a separate process keeps running (it renders a saved copy of the project): keep its
    //   item, which onBackgroundRenderProcessFinished() removes when the process finishes.
    QMutexLocker k(&_imp->renderQueueMutex);
    _imp->renderQueue.clear();
    for (std::list<RenderQueueItem>::iterator it = _imp->activeRenders.begin(); it != _imp->activeRenders.end(); ) {
        if (it->process) {
            ++it;
        } else {
            it = _imp->activeRenders.erase(it);
        }
    }
}

void
AppInstance::startNextQueuedRender(OutputEffectInstance* finishedWriter,
                                   const ProcessHandler* finishedProcess)
{
    RenderQueueItem nextWork;
    bool haveWork = false;
    std::list<NodePtr> refusedNodes;

    // Do not make the process die under the mutex otherwise we may deadlock
    ProcessHandlerPtr processDying;
    {
        QMutexLocker k(&_imp->renderQueueMutex);
        bool found = false;
        for (std::list<RenderQueueItem>::iterator it = _imp->activeRenders.begin(); it != _imp->activeRenders.end(); ++it) {
            // a render in a separate process is identified by its process: its writer may have been deleted with
            // its project, and the address reused by a writer of the next project (see removeRendersOfClosedProject())
            if ( finishedProcess ? ( it->process.get() == finishedProcess ) : ( !it->process && (it->work.writer == finishedWriter) ) ) {
                processDying = it->process;
                _imp->activeRenders.erase(it);
                found = true;
                break;
            }
        }
        if (!found) {
            // not an active render of the queue: a blocking render, or a render removed by
            // removeRendersOfClosedProject() that finished afterwards. The queued renders wait for the active ones.
            return;
        }
        // A render queued in this process doesn't start if its node was destroyed or deleted meanwhile (in the node
        // graph, or by Effect.destroy()), or Effect.destroyLater() is about to delete it. A render in a separate
        // process renders the project saved when it was queued.
        while ( !_imp->renderQueue.empty() ) {
            RenderQueueItem front = _imp->renderQueue.front();
            _imp->renderQueue.pop_front();
            if (front.process) {
                nextWork = front;
                haveWork = true;
                break;
            }
            const OutputEffectInstancePtr writer = front.writerAlive.lock();
            const NodePtr writerNode = writer ? writer->getNode() : NodePtr();
            if ( !writerNode || !writerNode->isActivated() || writerNode->isDestroyPending() ) {
                if (writerNode) {
                    refusedNodes.push_back(writerNode);
                }
            } else {
                nextWork = front;
                haveWork = true;
                break;
            }
        }
    }
    processDying.reset();
    // their tasks in the Progress panel end (outside the lock: ending a task removes it from the queue)
    for (std::list<NodePtr>::const_iterator it = refusedNodes.begin(); it != refusedNodes.end(); ++it) {
        progressEnd(*it);
    }
    if (haveWork) {
        _imp->startRenderingFullSequence(false, nextWork);
    }
}

void
AppInstance::onBackgroundRenderProcessFinished()
{
    ProcessHandler* proc = qobject_cast<ProcessHandler*>( sender() );

    if (proc) {
        // the writer pointer is only compared, never dereferenced: it may belong to a project closed since
        startNextQueuedRender(proc->getWriter(), proc);
    }
}

void
AppInstance::getFrameRange(double* first,
                           double* last) const
{
    return _imp->_currentProject->getFrameRange(first, last);
}

void
AppInstance::clearOpenFXPluginsCaches()
{
    NodesList activeNodes;

    _imp->_currentProject->getActiveNodes(&activeNodes);

    for (NodesList::iterator it = activeNodes.begin(); it != activeNodes.end(); ++it) {
        (*it)->purgeAllInstancesCaches();
    }
}

void
AppInstance::clearAllLastRenderedImages()
{
    NodesList activeNodes;

    _imp->_currentProject->getNodes_recursive(activeNodes, false);

    for (NodesList::iterator it = activeNodes.begin(); it != activeNodes.end(); ++it) {
        (*it)->clearLastRenderedImage();
    }
}

void
AppInstance::aboutToQuit()
{
    ///Clear nodes now, not in the destructor of the project as
    ///deleting nodes might reference the project.
    _imp->_currentProject->reset(true /*aboutToQuit*/, /*blocking*/true);
}

bool
AppInstance::hasRenderInProgress() const
{
    {
        QMutexLocker k(&_imp->renderQueueMutex);
        if ( !_imp->activeRenders.empty() || !_imp->renderQueue.empty() ) {
            return true;
        }
    }
    ProjectPtr project = getProject();
    if (!project) {
        return false;
    }
    NodesList nodes;
    project->getNodes_recursive(nodes, true /*onlyActive*/);
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->isNodeRendering() || (*it)->isRenderingPreview() ) {
            return true;
        }
        OutputEffectInstance* output = dynamic_cast<OutputEffectInstance*>( (*it)->getEffectInstance().get() );
        if (output) {
            RenderEnginePtr engine = output->getRenderEngine();
            if ( engine && engine->hasThreadsWorking() ) {
                return true;
            }
        }
    }

    return false;
}

static bool
isMainThread()
{
    return QThread::currentThread() == qApp->thread();
}

bool
AppInstance::beginUndoGroup(const std::string& text)
{
    // the undo group state is not locked: only the main thread uses it
    if ( !isMainThread() ) {
        return false;
    }
    if (_imp->undoGroupDepth++ > 0) {
        return true; // only the outermost group makes an undo step
    }
    // In background mode, there is no undo stack: nothing is recorded. Nor while an undo or a redo runs
    // (UndoGroupsDisabler).
    if ( !isBackground() && (_imp->undoGroupsDisabled == 0) ) {
        _imp->undoGroup = std::make_shared<PythonUndoGroupCommand>(text);
    }

    return true;
}

bool
AppInstance::endUndoGroup()
{
    if ( !isMainThread() || (_imp->undoGroupDepth <= 0) ) {
        return false;
    }
    if (--_imp->undoGroupDepth > 0) {
        return true;
    }
    std::shared_ptr<PythonUndoGroupCommand> command = _imp->undoGroup;
    _imp->undoGroup.reset();
    PythonUndoGroupCommands steps;
    steps.swap(_imp->undoGroupLater);
    if ( command && !command->isEmpty() ) {
        command->finish(steps);
        steps.push_front(command);
    }
    // In a callback of a queued edit, while a group is set aside (UndoGroupsSuspender): the steps go after the step of
    // that group, when it ends, so that undo reverts the callback's edits first and the snapshots compose (#2568)
    for (auto it = _imp->suspendedUndoGroups.rbegin(); it != _imp->suspendedUndoGroups.rend(); ++it) {
        if (it->depth > 0) {
            it->later.splice(it->later.end(), steps);

            return true;
        }
    }
    for (const std::shared_ptr<PythonUndoGroupCommand>& step : steps) {
        // (a later step that this one took all the records of, e.g. a callback set a parameter that the script set)
        if ( !step->isEmpty() ) {
            pushUndoGroupCommand(step);
        }
    }

    return true;
}

void
AppInstance::closeUndoGroups(const std::string& reason,
                             bool keepEdits)
{
    if ( !isMainThread() ) {
        return;
    }
    int depth = _imp->undoGroupDepth;
    if (!keepEdits) {
        // the project is closed under a queued edit: the groups that it suspended are dropped too
        for (AppInstancePrivate::SuspendedUndoGroup& suspended : _imp->suspendedUndoGroups) {
            depth += suspended.depth;
            suspended.depth = 0;
            suspended.group.reset();
            suspended.later.clear();
        }
        _imp->undoGroupLater.clear();
    }
    if (depth <= 0) {
        return;
    }
    std::cerr << "Warning: " << reason << ": " << depth
              << " undo group(s) of the Python API were not ended (App.endUndoGroup())" << std::endl;
    if (keepEdits) {
        _imp->undoGroupDepth = 1;
        endUndoGroup();
    } else {
        // the project is closed: its edits are not undoable any more
        _imp->undoGroupDepth = 0;
        _imp->undoGroup.reset();
    }
}

void
AppInstance::suspendUndoGroup()
{
    AppInstancePrivate::SuspendedUndoGroup suspended;

    suspended.depth = _imp->undoGroupDepth;
    suspended.group = _imp->undoGroup;
    suspended.later.swap(_imp->undoGroupLater);
    _imp->suspendedUndoGroups.push_back(suspended);
    _imp->undoGroupDepth = 0;
    _imp->undoGroup.reset();
}

void
AppInstance::resumeUndoGroup()
{
    assert( !_imp->suspendedUndoGroups.empty() );
    if ( _imp->suspendedUndoGroups.empty() ) {
        return;
    }
    // a group that a callback of the queued edit began and did not end is its own undo step
    closeUndoGroups("end of a queued edit of the Python API", true);
    AppInstancePrivate::SuspendedUndoGroup& suspended = _imp->suspendedUndoGroups.back();
    _imp->undoGroupDepth = suspended.depth;
    _imp->undoGroup = suspended.group;
    _imp->undoGroupLater.swap(suspended.later);
    _imp->suspendedUndoGroups.pop_back();
}

AppInstance::UndoGroupsSuspender::UndoGroupsSuspender()
{
    assert( isMainThread() );
    for (const AppInstancePtr& app : appPTR->getAppInstances()) {
        app->suspendUndoGroup();
        _apps.push_back(app);
    }
}

AppInstance::UndoGroupsSuspender::~UndoGroupsSuspender()
{
    assert( isMainThread() );
    // (an app freed meanwhile has nothing to put back)
    for (auto it = _apps.rbegin(); it != _apps.rend(); ++it) {
        if ( AppInstancePtr app = it->lock() ) {
            app->resumeUndoGroup();
        }
    }
}

AppInstance::UndoGroupsDisabler::UndoGroupsDisabler()
{
    assert( isMainThread() );
    for (const AppInstancePtr& app : appPTR->getAppInstances()) {
        _apps.push_back(app); // first: if it throws, the destructor, which doesn't run, has nothing to undo
        ++app->_imp->undoGroupsDisabled;
    }
}

AppInstance::UndoGroupsDisabler::~UndoGroupsDisabler()
{
    assert( isMainThread() );
    for (const AppInstanceWPtr& weak : _apps) {
        if ( AppInstancePtr app = weak.lock() ) {
            --app->_imp->undoGroupsDisabled;
        }
    }
}

// The undo group that records the Python edits now, if any
static PythonUndoGroupCommand*
recordingUndoGroup(const std::shared_ptr<PythonUndoGroupCommand>& undoGroup)
{
    return ( undoGroup && isMainThread() ) ? undoGroup.get() : nullptr;
}

int
AppInstance::getUndoGroupDepth() const
{
    // (the undo group state is main-thread only: a render callback that sets a parameter reads 0)
    if ( !isMainThread() ) {
        return 0;
    }
    // the suspended groups too: App.undo() and App.redo() wait until the script's group ends
    int depth = _imp->undoGroupDepth;
    for (const AppInstancePrivate::SuspendedUndoGroup& suspended : _imp->suspendedUndoGroups) {
        depth += suspended.depth;
    }

    return depth;
}

void
AppInstance::recordKnobForUndoGroup(const KnobIPtr& knob)
{
    if ( PythonUndoGroupCommand * group = recordingUndoGroup(_imp->undoGroup) ) {
        group->recordKnob(knob, _imp->undoGroupLater);
    }
}

void
AppInstance::recordKnobSetByProjectScript(const KnobIPtr& knob,
                                          int what)
{
    // (only the main thread sets the pointer, and reads it)
    if ( isMainThread() && _imp->knobsSetByProjectScript && knob ) {
        int& setBy = (*_imp->knobsSetByProjectScript)[knob];
        if ( (setBy == 0) && _imp->projectScriptRecord ) {
            _imp->projectScriptRecord->knobsInOrder.push_back(knob);
        }
        setBy |= what;
    }
    // in any script that creates nodes (RefreshStatesNotDerived_RAII)
    if ( isMainThread() && knob && (what & eKnobSetByScriptState) && isCreatingPythonGroup() ) {
        _imp->knobsWithStateSetByScript.insert(knob);
    }
}

void
AppInstance::recordInputsForUndoGroup(const NodePtr& node,
                                      int inputNumber)
{
    if ( PythonUndoGroupCommand * group = recordingUndoGroup(_imp->undoGroup) ) {
        group->recordInputs(node, _imp->undoGroupLater, inputNumber);
    }
}

void
AppInstance::recordNodeCreatedForUndoGroup(const NodePtr& node)
{
    if ( PythonUndoGroupCommand * group = recordingUndoGroup(_imp->undoGroup) ) {
        group->recordNodeCreated(node);
    }
}

bool
AppInstance::deleteNodeInUndoGroup(const NodePtr& node,
                                   bool autoReconnect)
{
    PythonUndoGroupCommand* group = recordingUndoGroup(_imp->undoGroup);
    if (!group) {
        return false;
    }
    group->deleteNode(node, autoReconnect, _imp->undoGroupLater);

    return true;
}

bool
AppInstance::waitForRenders(int timeoutMs,
                            int settleMs)
{
    assert( QThread::currentThread() == qApp->thread() );
    // natron.quit() and the close requests wait until this loop is done
    AppManager::NestedEventLoopRAII nestedLoop;
    QElapsedTimer total;
    total.start();
    QElapsedTimer idle;
    bool idleStarted = false;
    QAbstractEventDispatcher* dispatcher = QAbstractEventDispatcher::instance( qApp->thread() );
    for (;;) {
        // the results of the renders (e.g. viewer texture uploads) are posted to the main thread
        QCoreApplication::sendPostedEvents();
        // not the user input: a click could close the project under the script that waits
        const bool processed = dispatcher ? dispatcher->processEvents(QEventLoop::ExcludeUserInputEvents) : false;
        // all the projects: a render of a project can wait for another one (e.g. a Precomp)
        if ( appPTR->hasRenderInProgress() ) {
            idleStarted = false;
        } else if (!idleStarted) {
            if (settleMs <= 0) {
                return true;
            }
            idle.start();
            idleStarted = true;
        } else if (idle.elapsed() >= settleMs) {
            return true;
        }
        if ( (timeoutMs >= 0) && (total.elapsed() >= timeoutMs) ) {
            return false;
        }
        if (!processed) {
            QThread::msleep(5);
        }
    }
}

void
AppInstance::setQuitPending()
{
    _imp->quitPending = true;
}

bool
AppInstance::isQuitPending() const
{
    return _imp->quitPending;
}

void
AppInstance::quit()
{
    appPTR->quit( shared_from_this() );
}

void
AppInstance::quitNow()
{
    appPTR->quitNow( shared_from_this() );
}

ViewerColorSpaceEnum
AppInstance::getDefaultColorSpaceForBitDepth(ImageBitDepthEnum bitdepth) const
{
    return _imp->_currentProject->getDefaultColorSpaceForBitDepth(bitdepth);
}

void
AppInstance::onOCIOConfigPathChanged(const std::string& path)
{
    _imp->_currentProject->onOCIOConfigPathChanged(path, false);
}

void
AppInstance::declareCurrentAppVariable_Python()
{
#ifdef NATRON_RUN_WITHOUT_PYTHON

    return;
#endif
    /// define the app variable. natron.getInstance() and the other functions of the Python API that return the App of
    /// this project return the object bound here (template boundAppObject in typesystem_engine.xml)
    std::stringstream ss;

    ss << "app" << _imp->_appID + 1 << " = " << NATRON_ENGINE_PYTHON_MODULE_NAME << ".natron.getInstance(" << _imp->_appID << ") \n";
    const KnobsVec& knobs = _imp->_currentProject->getKnobs();
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        ss << "app" << _imp->_appID + 1 << "." << (*it)->getName() << " = app" << _imp->_appID + 1 << ".getProjectParam('" <<
           (*it)->getName() << "')\n";
    }
    std::string script = ss.str();
    std::string err;
    bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    assert(ok);
    if (!ok) {
        throw std::runtime_error("AppInstance::declareCurrentAppVariable_Python() failed!");
    }

    if ( appPTR->isBackground() ) {
        std::string err;
        ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript("app = app1\n", &err, 0);
        assert(ok);
    }
}

double
AppInstance::getProjectFrameRate() const
{
    return _imp->_currentProject->getProjectFrameRate();
}

void
AppInstance::setProjectWasCreatedWithLowerCaseIDs(bool b)
{
    _imp->_projectCreatedWithLowerCaseIDs = b;
}

bool
AppInstance::wasProjectCreatedWithLowerCaseIDs() const
{
    return _imp->_projectCreatedWithLowerCaseIDs;
}

bool
AppInstance::isNotifyingKnobsSetByScript() const
{
    return _imp->notifyingKnobsSetByScript > 0;
}

bool
AppInstance::isCreatingPythonGroup() const
{
    QMutexLocker k(&_imp->creatingGroupMutex);

    return _imp->_creatingGroup;
}

void
AppInstance::addKnobSetByPythonGroupScript(const KnobIPtr& knob)
{
    QMutexLocker k(&_imp->creatingGroupMutex);

    // not in a Python project's script or in loadPythonScript() outside a PyPlug or a toolset: their values are set
    // without telling the plug-ins, and nothing would tell them later
    if (_imp->creatingPythonModule > 0) {
        _imp->knobsSetByPythonGroupScript.push_back(knob);
    }
}

bool
AppInstance::isRunningScriptOfNatron26File() const
{
    return _imp->runningScriptOfNatron26File;
}

bool
AppInstance::isCreatingPyPlugExportedBefore26() const
{
    return _imp->creatingPyPlugExportedBefore26;
}

bool
AppInstance::isCreatingPyPlug() const
{
    QMutexLocker k(&_imp->creatingGroupMutex);

    return _imp->_creatingPyPlug > 0;
}

void
AppInstance::appendToScriptEditor(const std::string& str)
{
    std::cout << str <<  std::endl;
}

void
AppInstance::appendPlainTextToScriptEditor(const std::string& str)
{
    std::cout << str <<  std::endl;
}

void
AppInstance::printAutoDeclaredVariable(const std::string& /*str*/)
{
}

void
AppInstance::execOnProjectCreatedCallback()
{
    std::string cb = appPTR->getCurrentSettings()->getOnProjectCreatedCB();

    if ( cb.empty() ) {
        return;
    }


    std::vector<std::string> args;
    std::string error;
    try {
        // a preference, not read from a file of Natron 2.6 or later: it runs as in Natron 2.5
        NATRON_PYTHON_NAMESPACE::getFunctionArguments(cb, &error, &args, false);
    } catch (const std::exception& e) {
        appendPlainTextToScriptEditor( std::string("Failed to get signature of onProjectCreated callback: ")
                                       + e.what() );

        return;
    }

    if ( !error.empty() ) {
        appendPlainTextToScriptEditor("Failed to get signature of onProjectCreated callback: " + error);

        return;
    }

    std::string signatureError;
    signatureError.append("The on project created callback supports the following signature(s):\n");
    signatureError.append("- callback(app)");
    if (args.size() != 1) {
        appendPlainTextToScriptEditor("Wrong signature of onProjectCreated callback: " + signatureError);

        return;
    }
    if (args[0] != "app") {
        appendPlainTextToScriptEditor("Wrong signature of onProjectCreated callback: " + signatureError);

        return;
    }
    std::string appID = getAppIDString();
    const std::string script = getAppVariableAssignment() + cb + "(" + appID + ")\n";
    std::string err;
    std::string output;
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
        appendPlainTextToScriptEditor("Failed to run onProjectCreated callback: " + err);
    } else {
        if ( !output.empty() ) {
            appendPlainTextToScriptEditor(output);
        }
    }
} // AppInstance::execOnProjectCreatedCallback

std::string
AppInstance::getAppVariableAssignment() const
{
    return appPTR->isBackground() ? std::string() : "app = " + getAppIDString() + '\n';
}

std::string
AppInstance::getAppIDString() const
{
    // In background mode, "app" is an alias of "app1" (see declareCurrentAppVariable_Python()).
    // Only the first instance may use it: other instances, such as the one a Precomp node loads
    // its project in, have their own variable. With "app", the Python variables of their nodes
    // were declared on app1, which doesn't have those nodes, so creating a node inside a group
    // of that project failed (e.g. the Output node of a Write node, #1501).
    if ( appPTR->isBackground() && (getAppID() == 0) ) {
        return "app";
    } else {
        QString appID =  QString( QString::fromUtf8("app%1") ).arg(getAppID() + 1);

        return appID.toStdString();
    }
}

void
AppInstance::onGroupCreationFinished(const NodePtr& node,
                                     const NodeSerializationPtr& serialization, bool /*autoConnect*/)
{
    assert(node);
    if (!node) {
        throw std::logic_error(__func__);
    }

    // If the node is a PyPlug we might have set in the Python scripts the Mask and Optional knobs of the GroupInput
    // nodes, but nothing updated the inputs since we were loading the PyPlug, ensure they are up to date.
    node->initializeInputs();
    if ( !_imp->_currentProject->isLoadingProject() && !serialization ) {
        NodeGroup* isGrp = node->isEffectGroup();
        assert(isGrp);
        if (!isGrp) {
            return;
        }

        isGrp->forceComputeInputDependentDataOnAllTrees();
    }
}

bool
AppInstance::saveTemp(const std::string& filename,
                      ProjectFileFormatEnum format)
{
    std::string outFile = filename;
    std::string path = SequenceParsing::removePath(outFile);
    ProjectPtr project = getProject();

    return project->saveProject_imp(QString::fromUtf8( path.c_str() ), QString::fromUtf8( outFile.c_str() ), false, false, 0, 0, format);
}

bool
AppInstance::save(const std::string& filename,
                  ProjectFileFormatEnum format)
{
    ProjectPtr project = getProject();

    if ( project->hasProjectBeenSavedByUser() ) {
        QString projectFilename = project->getProjectFilename();
        QString projectPath = project->getProjectPath();

        return project->saveProject(projectPath, projectFilename, 0, format);
    } else {
        return saveAs(filename, format);
    }
}

bool
AppInstance::saveAs(const std::string& filename,
                    ProjectFileFormatEnum format)
{
    std::string outFile = filename;
    std::string path = SequenceParsing::removePath(outFile);

    return getProject()->saveProject(QString::fromUtf8( path.c_str() ), QString::fromUtf8( outFile.c_str() ), 0, format);
}

MissingPluginsActionEnum
AppInstance::chooseMissingPluginsAction(const QString& /*projectFile*/,
                                        const std::list<MissingPluginNode>& /*nodes*/,
                                        bool* listShown)
{
    *listShown = false;

    return appPTR->getMissingPluginsAction().value_or(eMissingPluginsActionFail);
}

AppInstancePtr
AppInstance::loadProject(const std::string& filename,
                         const std::optional<MissingPluginsActionEnum>& missingPluginsAction)
{
    QFileInfo file( QString::fromUtf8( filename.c_str() ) );

    if ( !file.exists() ) {
        return AppInstancePtr();
    }
    QString fileUnPathed = file.fileName();
    QString path = file.path() + QChar::fromLatin1('/');

    //We are in background mode, there can only be 1 instance active, wipe the current project
    ProjectPtr project = getProject();
    project->resetProject();

    bool ok  = project->loadProject(path, fileUnPathed, false, true, missingPluginsAction);
    if (ok) {
        return shared_from_this();
    }

    project->resetProject();

    return AppInstancePtr();
}

///Close the current project but keep the window
bool
AppInstance::resetProject()
{
    getProject()->reset(false /*aboutToQuit*/, true /*blocking*/);

    return true;
}

///Reset + close window, quit if last window
bool
AppInstance::closeProject()
{
    getProject()->reset(true/*aboutToQuit*/, true /*blocking*/);
    quit();

    return true;
}

///Opens a new project
AppInstancePtr
AppInstance::newProject()
{
    CLArgs cl;
    AppInstancePtr app = appPTR->newAppInstance(cl, false);

    return app;
}

void
AppInstance::addInvalidExpressionKnob(const KnobIPtr& knob)
{
    QMutexLocker k(&_imp->invalidExprKnobsMutex);

    for (std::list<KnobIWPtr>::iterator it = _imp->invalidExprKnobs.begin(); it != _imp->invalidExprKnobs.end(); ++it) {
        if (it->lock() == knob) {
            return;
        }
    }
    _imp->invalidExprKnobs.push_back(knob);
}

bool
AppInstance::isInvalidExpressionKnob(const KnobI* knob) const
{
    QMutexLocker k(&_imp->invalidExprKnobsMutex);

    for (std::list<KnobIWPtr>::const_iterator it = _imp->invalidExprKnobs.begin(); it != _imp->invalidExprKnobs.end(); ++it) {
        if (it->lock().get() == knob) {
            return true;
        }
    }

    return false;
}

void
AppInstance::removeInvalidExpressionKnob(const KnobI* knob)
{
    QMutexLocker k(&_imp->invalidExprKnobsMutex);

    for (std::list<KnobIWPtr>::iterator it = _imp->invalidExprKnobs.begin(); it != _imp->invalidExprKnobs.end(); ++it) {
        if (it->lock().get() == knob) {
            _imp->invalidExprKnobs.erase(it);
            break;
        }
    }
}

void
AppInstance::recheckInvalidExpressions()
{
    if (getProject()->isProjectClosing()) {
        return;
    }
    std::list<KnobIPtr> knobs;
    {
        QMutexLocker k(&_imp->invalidExprKnobsMutex);
        for (std::list<KnobIWPtr>::iterator it = _imp->invalidExprKnobs.begin(); it != _imp->invalidExprKnobs.end(); ++it) {
            KnobIPtr k = it->lock();
            if (k) {
                knobs.push_back(k);
            }
        }
    }
    std::set<KnobIPtr> validKnobs;

    for (std::list<KnobIPtr>::iterator it = knobs.begin(); it != knobs.end(); ++it) {
        // a deleted node's parameter stays invalid, and in the list, until an undo restores the node; so does a
        // parameter of a shape or stroke of a deleted Roto node (its expression holder)
        if ( isExpressionOfDeletedNode(**it) ) {
            continue;
        }
        if ( (*it)->checkInvalidExpressions() ) {
            validKnobs.insert(*it);
        }
    }
    {
        // Remove only the knobs that became valid (and the knobs that no longer exist): a knob may have been added
        // while the expressions were re-checked, e.g. by an expression that failed meanwhile (#1542)
        QMutexLocker k(&_imp->invalidExprKnobsMutex);
        for (std::list<KnobIWPtr>::iterator it = _imp->invalidExprKnobs.begin(); it != _imp->invalidExprKnobs.end();) {
            KnobIPtr knob = it->lock();
            if ( !knob || validKnobs.count(knob) ) {
                it = _imp->invalidExprKnobs.erase(it);
            } else {
                ++it;
            }
        }
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_AppInstance.cpp"
