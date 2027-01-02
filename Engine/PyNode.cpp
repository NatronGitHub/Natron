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

#include "PyNode.h"

#include <algorithm>
#include <cassert>
#include <functional>
#include <iostream>
#include <list>
#include <memory>
#include <mutex>
#include <set>
#include <stdexcept>
#include <tuple>

#include <QCoreApplication>
#include <QThread>
#include <QTimer>

#include "Engine/SavedPaths.h"
#include "Engine/Node.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/NodeGroup.h"
#include "Engine/PixelAspectReformat.h"
#include "Engine/Project.h"
#include "Engine/PyAppInstance.h"
#include "Engine/PyRoto.h"
#include "Engine/PyTracker.h"
#include "Engine/TimeLine.h"
#include "Engine/Hash64.h"

NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

bool
raiseIfEffectDeleted(const Effect* effect,
                     bool identity)
{
    if (!effect) {
        return false;
    }
    const NodePtr node = effect->getInternalNode();

    if (identity && node) {
        return false;
    }

    return raiseIfNodeDeleted(node.get(), true);
}

// Creating or removing a user parameter edits the node that other threads (the renders) use: on the main thread
// only (#2515). function: the name of the Python function, for the error. The user parameters of a destroyed or
// deleted node can't be created or removed: the holder of an Effect is the EffectInstance of its node, freed with it,
// and only the Effect's weak pointer to the node can tell.
static bool
raiseIfHolderCantChange(const UserParamHolder* holder,
                        const char* function)
{
    return raiseIfNotMainThread(function) || raiseIfEffectDeleted( dynamic_cast<const Effect*>(holder) );
}

ImageLayer::ImageLayer(const QString& layerName,
                       const QString& componentsPrettyName,
                       const QStringList& componentsName)
    : _layerName(layerName)
    , _componentsPrettyName(componentsPrettyName)
    , _componentsName(componentsName)
    , _comps()
{
    std::vector<std::string> channels( componentsName.size() );
    int i = 0;

    for (QStringList::const_iterator it = componentsName.begin(); it != componentsName.end(); ++it, ++i) {
        channels[i] = it->toStdString();
    }
    _comps.reset( new ImagePlaneDesc(layerName.toStdString(), layerName.toStdString(), componentsPrettyName.toStdString(), channels) );
}

ImageLayer::ImageLayer(const ImagePlaneDesc& comps)
    : _layerName( QString::fromUtf8( comps.getPlaneLabel().c_str() ) )
    , _componentsPrettyName( QString::fromUtf8( comps.getChannelsLabel().c_str() ) )
{
    const std::vector<std::string>& channels = comps.getChannels();

    for (std::size_t i = 0; i < channels.size(); ++i) {
        _componentsName.push_back( QString::fromUtf8( channels[i].c_str() ) );
    }
    _comps.reset( new ImagePlaneDesc(comps) );
}

int
ImageLayer::getHash(const ImageLayer& layer)
{
    Hash64 h;

    // The plane ID and the channels, which operator== compares: equal layers have the same hash (#1810)
    Hash64_appendQString( &h, QString::fromUtf8( layer._comps->getPlaneID().c_str() ) );
    const std::vector<std::string>& comps = layer._comps->getChannels();
    for (std::size_t i = 0; i < comps.size(); ++i) {
        Hash64_appendQString( &h, QString::fromUtf8( comps[i].c_str() ) );
    }
    // value() is 0 until the appended data is hashed (#1275)
    h.computeHash();
    int ret = (int)h.value();

    // This is also the Python hash of the layer (hash-function in typesystem_engine.xml), and Python reserves -1 for errors
    return ret == -1 ? -2 : ret;
}

bool
ImageLayer::isColorPlane() const
{
    return _comps->isColorPlane();
}

int
ImageLayer::getNumComponents() const
{
    return _comps->getNumComponents();
}

const QString&
ImageLayer::getLayerName() const
{
    return _layerName;
}

const QStringList&
ImageLayer::getComponentsNames() const
{
    return _componentsName;
}

const QString&
ImageLayer::getComponentsPrettyName() const
{
    return _componentsPrettyName;
}

// Two layers are equal if they have the same plane ID and channels (#1810). ImagePlaneDesc::operator==
// compares only the number of channels, and ImagePlaneDesc::operator< ignores the channels.
bool
ImageLayer::operator==(const ImageLayer& other) const
{
    return _comps->getPlaneID() == other._comps->getPlaneID() &&
           _comps->getChannels() == other._comps->getChannels();
}

bool
ImageLayer::operator<(const ImageLayer& other) const
{
    return std::tie( _comps->getPlaneID(), _comps->getChannels() ) <
           std::tie( other._comps->getPlaneID(), other._comps->getChannels() );
}

/*
 * These are default presets image components
 */
ImageLayer
ImageLayer::getNoneComponents()
{
    return ImageLayer( ImagePlaneDesc::getNoneComponents() );
}

ImageLayer
ImageLayer::getRGBAComponents()
{
    return ImageLayer( ImagePlaneDesc::getRGBAComponents() );
}

ImageLayer
ImageLayer::getRGBComponents()
{
    return ImageLayer( ImagePlaneDesc::getRGBComponents() );
}

ImageLayer
ImageLayer::getAlphaComponents()
{
    return ImageLayer( ImagePlaneDesc::getAlphaComponents() );
}

ImageLayer
ImageLayer::getBackwardMotionComponents()
{
    return ImageLayer( ImagePlaneDesc::getBackwardMotionComponents() );
}

ImageLayer
ImageLayer::getForwardMotionComponents()
{
    return ImageLayer( ImagePlaneDesc::getForwardMotionComponents() );
}

ImageLayer
ImageLayer::getDisparityLeftComponents()
{
    return ImageLayer( ImagePlaneDesc::getDisparityLeftComponents() );
}

ImageLayer
ImageLayer::getDisparityRightComponents()
{
    return ImageLayer( ImagePlaneDesc::getDisparityRightComponents() );
}

UserParamHolder::UserParamHolder()
    : _holder(0)
{
}

UserParamHolder::UserParamHolder(KnobHolder* holder)
    : _holder(holder)
{
}

void
UserParamHolder::setHolder(KnobHolder* holder)
{
    assert(!_holder);
    _holder = holder;
}

Effect::Effect(const NodePtr& node)
    : Group()
    , UserParamHolder(node ? node->getEffectInstance().get() : 0)
    , _node(node)
    , _nodeAddress( node.get() )
{
    if (node) {
        NodeGroupPtr grp;
        if ( node->getEffectInstance() ) {
            grp = std::dynamic_pointer_cast<NodeGroup>( node->getEffectInstance()->shared_from_this() );
            init( std::dynamic_pointer_cast<NodeCollection>(grp) );
        }
    }
}

Effect::~Effect()
{
}

NodePtr
Effect::getInternalNode() const
{
    return _node.lock();
}

bool
Effect::operator==(const Effect& other) const
{
    NodePtr node = getInternalNode();
    NodePtr otherNode = other.getInternalNode();

    if (!node || !otherNode) {
        // A destroyed node: the Effects of all the destroyed nodes would be equal otherwise
        return this == &other;
    }

    return node == otherNode;
}

bool
Effect::operator!=(const Effect& other) const
{
    return !(*this == other);
}

std::size_t
hashEffect(const Effect* effect)
{
    // The address of the node when the Effect was created, so that the hash doesn't change when the node is
    // destroyed. Equal Effects refer to the same node, so they have the same hash. Never -1, which Python
    // reserves for errors.
    return effect ? reinterpret_cast<std::size_t>( effect->_nodeAddress ) : 0;
}

bool
Effect::isReaderNode()
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr n = getInternalNode();

    return n->getEffectInstance()->isReader();
}

bool
Effect::isWriterNode()
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr n = getInternalNode();

    return n->getEffectInstance()->isWriter();
}

bool
Effect::isOutputNode()
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr n = getInternalNode();

    return n->getEffectInstance()->isOutput();
}

// A graph edit from Python (Effect.destroy(), connectInput(), setScriptName(), ...) changes the project, as the same
// edit in the Node Graph does (Gui/NodeGraphUndoRedo.cpp): it is marked modified, and auto-saved. Main thread only.
// (Nothing while a project loads: Project::triggerAutoSave() ignores the changes of a load.) An edit that sets the
// value that the node has already changes nothing, and doesn't mark the project.
static void
markProjectModified(const AppInstancePtr& app)
{
    if (app) {
        app->triggerAutoSave();
    }
}

// Effect.destroy(), and the deletion that Effect.destroyLater() queues: on the main thread
static void
destroyEffectNode(const NodePtr& node,
                  bool autoReconnect)
{
    assert( QThread::currentThread() == qApp->thread() );
    AppInstancePtr app = node->getApp();

    // in an undo group (App.beginUndoGroup()), the node is only deactivated, so that undo can restore it
    if ( app && app->deleteNodeInUndoGroup(node, autoReconnect) ) {
        markProjectModified(app);

        return;
    }
    node->destroyNode(false, autoReconnect);
    markProjectModified(app);
}

void
Effect::destroy(bool autoReconnect)
{
    NodePtr node = getInternalNode();
    // The node may already be destroyed (a second destroy()), deleted (kept for undo), or its deletion queued by
    // destroyLater(): nothing to do
    if ( !node || node->isDeleted() || node->isDestroyPending() ) {
        return;
    }
    // Deleting a node is a main-thread operation, and other threads (the renders) may be using it (#2495)
    if ( raiseIfNotMainThread("Effect.destroy()", "Effect.destroyLater()") ) {
        return;
    }
    destroyEffectNode(node, autoReconnect);
}

NATRON_NAMESPACE_ANONYMOUS_ENTER

// The graph edits that Effect.destroyLater() and the other *Later() functions queued to the main thread (#2495,
// #2515), made in the order of the calls
struct QueuedEdit
{
    // The render callback that queued the edit, if any: it expires when the callback returns
    std::weak_ptr<int> callback;
    // Makes the edit, on the main thread (queued: true, see editOnMainThread()). Returns false if it can't be made
    // yet: it is then tried again later, and the edits queued after it wait.
    std::function<bool(bool queued)> edit;
};

std::mutex queuedEditsMutex;
std::list<QueuedEdit> queuedEdits;
// runQueuedEdits() is posted to the main thread or waits for a timer
bool queuedEditsScheduled = false;

void runQueuedEdits();

// Called with queuedEditsMutex held
void
scheduleQueuedEditsLater()
{
    QTimer::singleShot(10, qApp, []() {
        runQueuedEdits();
    });
}

// On the main thread
void
runQueuedEdits()
{
    assert( QThread::currentThread() == qApp->thread() );
    for (;;) {
        QueuedEdit next;
        {
            std::lock_guard<std::mutex> l(queuedEditsMutex);
            if ( queuedEdits.empty() ) {
                queuedEditsScheduled = false;

                return;
            }
            if ( !queuedEdits.front().callback.expired() ) {
                // The render callback that queued it has not returned yet (in the GUI, the main thread runs its
                // events meanwhile): try again soon
                scheduleQueuedEditsLater();

                return;
            }
            // out of the list while it runs: the edit may run events that run this again
            next = queuedEdits.front();
            queuedEdits.pop_front();
        }
        bool done = true;
        try {
            // not in an undo group (App.beginUndoGroup()) open meanwhile: the edit is not the script's (#2527); a
            // callback that it runs can make its own undo step (#2550)
            const AppInstance::UndoGroupsSuspender noUndoGroup;
            done = next.edit(true);
        } catch (const std::exception& e) {
            // nobody gets it: print it, and go on with the next edits
            std::cerr << "Natron: a queued graph edit failed: " << e.what() << std::endl;
        } catch (...) {
            std::cerr << "Natron: a queued graph edit failed" << std::endl;
        }
        if (!done) {
            std::lock_guard<std::mutex> l(queuedEditsMutex);
            queuedEdits.push_front(next);
            scheduleQueuedEditsLater();

            return;
        }
    }
}

// True if no queued edit waits: an edit made at once then comes after the ones queued before it
bool
noQueuedEdit()
{
    std::lock_guard<std::mutex> l(queuedEditsMutex);

    return queuedEdits.empty();
}

// True if a queued edit of node must not be made: the node was freed meanwhile (e.g. with its project or its Group),
// or its project is closing and frees its nodes (only reached when the close runs events, e.g. while it waits for a
// save)
bool
nodeGoneOrClosing(const NodePtr& node)
{
    if (!node) {
        return true;
    }
    const AppInstancePtr app = node->getApp();

    return app && app->getProject() && app->getProject()->isProjectClosing();
}

// Makes edit on the main thread: at once on the main thread outside a render callback when no queued edit waits (its
// errors are raised), else queued, to be made in the order of the calls once the main thread runs its events and the
// render callback that calls this has returned (its errors are printed). A render callback never waits for the main
// thread here: the main thread may be waiting for the render in App.render().
void
editOnMainThread(const std::function<bool(bool queued)>& edit,
                 bool canEditNow = true)
{
    const std::weak_ptr<int> callback = Node::RenderCallbackScope::runningCallbackOfThread();

    if ( canEditNow && callback.expired() && ( QThread::currentThread() == qApp->thread() ) && noQueuedEdit() &&
         edit(false) ) {
        return;
    }
    std::lock_guard<std::mutex> l(queuedEditsMutex);
    queuedEdits.push_back( QueuedEdit{callback, edit} );
    if (!queuedEditsScheduled) {
        queuedEditsScheduled = true;
        QMetaObject::invokeMethod(qApp, []() {
            runQueuedEdits();
        }, Qt::QueuedConnection);
    }
}

// Runs body, an edit through the Python API: called by the script (queued: false), its errors are raised; queued,
// it takes the GIL, and its errors are printed (in the Script Editor, in the GUI), since nobody gets them
template <typename Body>
bool
runPythonEdit(bool queued,
              Body body)
{
    if (!queued) {
        body();

        return true;
    }
    PythonGILLocker pgl;
    body();
    if ( PyErr_Occurred() ) {
        PyErr_Print();
    }

    return true;
}

// The error of an edit that fails without an exception (e.g. connectInput() returns False): raised as a RuntimeError
// when the script makes the edit at once, as its other errors; printed when queued, since nobody gets it
void
reportEditFailure(bool queued,
                  const NodePtr& node,
                  const QString& message)
{
    const AppInstancePtr app = node->getApp();
    const QString name = QString::fromUtf8( node->getFullyQualifiedName().c_str() );
    const std::string text = QString::fromUtf8("%1: %2").arg(name, message).toStdString();

    if (!queued) {
        PyErr_SetString( PyExc_RuntimeError, text.c_str() );
    } else if (app) {
        app->appendPlainTextToScriptEditor(text);
    } else {
        std::cerr << text << std::endl;
    }
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

void
Effect::destroyLater(bool autoReconnect)
{
    NodePtr node = getInternalNode();
    if ( !node || node->isDeleted() || node->isDestroyPending() ) {
        return;
    }
    const bool mainThread = QThread::currentThread() == qApp->thread();
    const bool inCallback = !Node::RenderCallbackScope::runningCallbackOfThread().expired();
    if ( mainThread && !inCallback && !node->isRenderCallbackRunning() && noQueuedEdit() ) {
        // destroy() never frees the node under the code that uses it (a callback of the node, a render): it waits
        destroyEffectNode(node, autoReconnect);

        return;
    }
    // From now on, no render of the node itself starts (see Node::markDestroyPending()). The main thread deletes it
    // once it runs its events (in NatronRenderer, only in App.waitForRenders()), the callback that called this and
    // the render callbacks of the node have returned, and destroyNode() waits for the renders of the node.
    if ( !node->markDestroyPending() ) {
        return;
    }
    const NodeWPtr weakNode = node;
    editOnMainThread([weakNode, autoReconnect](bool /*queued*/) {
        const NodePtr pending = weakNode.lock();
        if (!pending) {
            return true;
        }
        if ( pending->isRenderCallbackRunning() ) {
            return false;
        }
        // The node may be gone meanwhile: deleted by the user, or freed with its project or its Group
        if ( !pending->isDeleted() && pending->getEffectInstance() && !nodeGoneOrClosing(pending) ) {
            try {
                destroyEffectNode(pending, autoReconnect);
            } catch (...) {
                pending->unmarkDestroyPending();
                throw;
            }
        }
        pending->unmarkDestroyPending();

        return true;
    }, false);
}

void
Effect::connectInputLater(int inputNumber,
                          const Effect* input)
{
    if ( raiseIfEffectDeleted(this) || ( input && raiseIfEffectDeleted(input) ) ) {
        return;
    }
    const NodeWPtr weakNode = getInternalNode();
    const NodeWPtr weakInput = input ? input->getInternalNode() : NodePtr();
    const bool hasInput = input != nullptr;

    editOnMainThread([weakNode, weakInput, hasInput, inputNumber](bool queued) {
        const NodePtr node = weakNode.lock();
        const NodePtr inputNode = weakInput.lock();
        if ( nodeGoneOrClosing(node) || ( hasInput && !inputNode ) ) {
            return true; // freed meanwhile: dropped
        }

        return runPythonEdit(queued, [&]() {
            Effect effect(node);
            const std::unique_ptr<Effect> inputEffect = inputNode ? std::make_unique<Effect>(inputNode) : nullptr;
            if ( !effect.connectInput( inputNumber, inputEffect.get() ) && !PyErr_Occurred() ) {
                reportEditFailure( queued, node, QString::fromUtf8("Effect.connectInputLater(): could not connect "
                                                                   "input %1").arg(inputNumber) );
            }
        });
    });
}

void
Effect::disconnectInputLater(int inputNumber)
{
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    const NodeWPtr weakNode = getInternalNode();

    editOnMainThread([weakNode, inputNumber](bool queued) {
        const NodePtr node = weakNode.lock();

        return nodeGoneOrClosing(node) || runPythonEdit(queued, [&]() {
            Effect(node).disconnectInput(inputNumber);
        });
    });
}

void
Effect::setScriptNameLater(const QString& scriptName)
{
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    const NodeWPtr weakNode = getInternalNode();

    editOnMainThread([weakNode, scriptName](bool queued) {
        const NodePtr node = weakNode.lock();

        return nodeGoneOrClosing(node) || runPythonEdit(queued, [&]() {
            if ( !Effect(node).setScriptName(scriptName) && !PyErr_Occurred() ) {
                reportEditFailure( queued, node, QString::fromUtf8("Effect.setScriptNameLater(): could not rename the "
                                                                   "node %1").arg(scriptName) );
            }
        });
    });
}

void
Effect::setLabelLater(const QString& label)
{
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    const NodeWPtr weakNode = getInternalNode();

    editOnMainThread([weakNode, label](bool queued) {
        const NodePtr node = weakNode.lock();

        return nodeGoneOrClosing(node) || runPythonEdit(queued, [&]() {
            Effect(node).setLabel(label);
        });
    });
}

int
Effect::getMaxInputCount() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    return getInternalNode()->getNInputs();
}

// A project or PyPlug script is running (a .py project load, a PyPlug creation), or a node tree is created: its
// connections are made as they were saved, without checking the pixel aspect ratios (Effect.connectInput()). The
// PARs are those of the nodes' creation until the tree is refreshed, which sets the node's own PAR warning
// (Node::eStreamWarningPixelAspectRatio) for inputs with different PARs.
static bool
isLoadingGraph(const NodePtr& node)
{
    const AppInstancePtr app = node ? node->getApp() : AppInstancePtr();

    return app && ( app->isCreatingNodeTree() || app->isCreatingPythonGroup() || app->getProject()->isLoadingProject() );
}

bool
Effect::canConnectInput(int inputNumber,
                        const Effect* node) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    if (!node) {
        return false;
    }

    if ( !node->getInternalNode() ) {
        return false;
    }
    // a deleted node can't be connected (connectInput() raises RuntimeError)
    if ( node->getInternalNode()->isDeleted() ) {
        return false;
    }
    Node::CanConnectInputReturnValue ret = getInternalNode()->canConnectInput(node->getInternalNode(), inputNumber);

    // different pixel aspect ratios: connectInput() raises ValueError, except in a load
    return ret == Node::eCanConnectInput_ok ||
           ret == Node::eCanConnectInput_differentFPS ||
           ( ret == Node::eCanConnectInput_differentPars && isLoadingGraph( getInternalNode() ) );
}

bool
Effect::connectInput(int inputNumber,
                     const Effect* input)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.connectInput()", "Effect.connectInputLater()") ) {
        return {};
    }
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    if ( input && raiseIfEffectDeleted(input) ) {
        return false;
    }
    // an input whose pixel aspect ratio differs from the other inputs', on a node that doesn't support it:
    // ValueError, unless a project or PyPlug script is running (it connects as saved). Only if the connection is
    // possible otherwise: an input that is already connected, or a cycle, returns False.
    if ( input && input->getInternalNode() && !isLoadingGraph( getInternalNode() ) &&
         ( getInternalNode()->canConnectInput(input->getInternalNode(), inputNumber) == Node::eCanConnectInput_differentPars ) ) {
        double inputPAR = 0., targetPAR = 0.;
        ignore_result( PixelAspectReformat::getMismatch(*getInternalNode(), input->getInternalNode(), inputNumber, &inputPAR, &targetPAR) );
        const QString message = PixelAspectReformat::mismatchMessage(*getInternalNode(), *input->getInternalNode(), inputPAR, targetPAR) +
                                QString::fromUtf8(" Use Effect.connectInputWithReformat() to insert a Reformat that resamples it.");
        PyErr_SetString( PyExc_ValueError, message.toStdString().c_str() );

        return false;
    }
    if ( canConnectInput(inputNumber, input) ) {
        recordInputsForUndoGroup(inputNumber);
        const bool connected = getInternalNode()->connectInput(input->getInternalNode(), inputNumber);
        if (connected) {
            markProjectModified( getInternalNode()->getApp() );
        }

        return connected;
    } else {
        return false;
    }
}

Effect*
Effect::connectInputWithReformat(int inputNumber,
                                 const Effect* input)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.connectInputWithReformat()") ) {
        return NULL;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return NULL;
    }
    if (!input) {
        PyErr_SetString(PyExc_ValueError, "Effect.connectInputWithReformat(): the input is None");

        return NULL;
    }
    if ( raiseIfEffectDeleted(input) ) {
        return NULL;
    }
    const NodePtr node = getInternalNode();
    const NodePtr inputNode = input->getInternalNode();
    const auto cannotConnect = [&]() {
        PyErr_SetString( PyExc_ValueError, QString::fromUtf8("Effect.connectInputWithReformat(): %1 cannot be connected to input %2 of %3")
                         .arg( QString::fromUtf8( inputNode->getScriptName_mt_safe().c_str() ) )
                         .arg(inputNumber)
                         .arg( QString::fromUtf8( node->getScriptName_mt_safe().c_str() ) ).toStdString().c_str() );
    };
    const bool parMismatch = PixelAspectReformat::getMismatch(*node, inputNode, inputNumber, NULL, NULL);
    if ( parMismatch && !PixelAspectReformat::isAvailable() ) {
        PyErr_SetString(PyExc_RuntimeError, "Effect.connectInputWithReformat(): the Reformat plug-in ("
                        PLUGINID_OFX_REFORMAT ", from openfx-misc) is not available");

        return NULL;
    }
    if ( !parMismatch && !canConnectInput(inputNumber, input) ) {
        cannotConnect();

        return NULL;
    }
    recordInputsForUndoGroup(inputNumber);
    bool ok;
    const NodePtr reformat = PixelAspectReformat::connectWithReformat(node, inputNumber, inputNode, &ok);
    if (!ok) {
        cannotConnect();

        return NULL;
    }
    markProjectModified( node->getApp() );
    if (!reformat) {
        return NULL; // connected directly: None
    }
    // undoable in an undo group (App.beginUndoGroup()), as App.createNode()
    node->getApp()->recordNodeCreatedForUndoGroup(reformat);

    return new Effect(reformat);
}

void
Effect::disconnectInput(int inputNumber)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.disconnectInput()", "Effect.disconnectInputLater()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    recordInputsForUndoGroup(inputNumber);
    if (getInternalNode()->disconnectInput(inputNumber) != -1) {
        markProjectModified( getInternalNode()->getApp() );
    }
}

void
Effect::recordInputsForUndoGroup(int inputNumber)
{
    NodePtr node = getInternalNode();
    AppInstancePtr app = node ? node->getApp() : AppInstancePtr();

    if (app) {
        app->recordInputsForUndoGroup(node, inputNumber);
    }
}

Effect*
Effect::getInput(int inputNumber) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode()->getRealInput(inputNumber);

    if (node) {
        return new Effect(node);
    }

    return NULL;
}

Effect*
Effect::getInput(const QString& inputLabel) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();
    int maxInputs = node->getNInputs();
    for (int i = 0; i < maxInputs; ++i) {
        if (QString::fromUtf8(node->getInputLabel(i).c_str()) == inputLabel) {
            NodePtr ret = node->getRealInput(i);
            if (!ret) {
                return 0;
            }

            return new Effect(ret);
        }
    }
    return 0;
}

std::list<Effect*>
Effect::getOutputs() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    std::list<Effect*> ret;
    NodePtr node = getInternalNode();

    NodesWList outputs;
    node->getOutputs_mt_safe(outputs);
    // an output node appears once per link to this node: list it once
    std::set<NodePtr> listed;
    for (NodesWList::const_iterator it = outputs.begin(); it != outputs.end(); ++it) {
        NodePtr output = it->lock();
        if ( output && listed.insert(output).second ) {
            ret.push_back( new Effect(output) );
        }
    }

    return ret;
}

Group*
Effect::getContainerGroup() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();

    NodeCollectionPtr collection = node->getGroup();
    NodeGroupPtr isGroup = std::dynamic_pointer_cast<NodeGroup>(collection);
    if (isGroup) {
        return new Effect( isGroup->getNode() );
    }
    if (collection) {
        // the project
        return new App( node->getApp() );
    }

    return NULL;
}

bool
Effect::setCloneOf(const Effect* original)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setCloneOf()") ) {
        return {};
    }
    if ( raiseIfEffectDeleted(this) || ( original && raiseIfEffectDeleted(original) ) ) {
        return {};
    }
    NodePtr node = getInternalNode();
    EffectInstancePtr effect = node->getEffectInstance();
    if (!original) {
        effect->unslaveAllKnobs();

        return true;
    }
    NodePtr originalNode = original->getInternalNode();
    // as NodeGraph::cloneSelectedNodes(): a clone has the parameters of its original, which is not a clone, and
    // neither is a Viewer nor a node with children (a Tracker of Natron 1). Its parameters follow those of the original,
    // which must be in the same project (see KnobI::areOfDifferentApps()).
    if ( !originalNode || (originalNode == node) || ( originalNode->getPluginID() != node->getPluginID() ) ||
         originalNode->getMasterNode() || originalNode->isEffectViewer() || originalNode->isMultiInstance() ||
         node->getParentMultiInstance() || originalNode->getParentMultiInstance() || (originalNode->getApp() != node->getApp()) ) {
        return false;
    }
    // a node that has clones can't become one (a clone of a clone)
    NodesList nodes;
    node->getApp()->getProject()->getNodes_recursive(nodes, false);
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( (*it)->getMasterNode() == node ) {
            return false;
        }
    }
    if ( node->getMasterNode() == originalNode ) {
        return true;
    }
    // every parameter of the original that a clone follows (KnobHolder::slaveAllKnobs()), e.g. its user parameters,
    // is one of this node's, of a compatible type and with the same dimensions, as Param.slaveTo() requires
    const KnobsVec& originalKnobs = originalNode->getKnobs();
    for (KnobsVec::const_iterator it = originalKnobs.begin(); it != originalKnobs.end(); ++it) {
        if ( !(*it)->isDeclaredByPlugin() && !(*it)->isUserKnob() ) {
            continue;
        }
        const KnobIPtr knob = node->getKnobByName( (*it)->getName() );
        if ( !knob || ( knob->getDimension() != (*it)->getDimension() ) ||
             !KnobI::areTypesCompatibleForSlave( knob.get(), it->get() ) ) {
            return false;
        }
    }
    effect->unslaveAllKnobs();
    effect->slaveAllKnobs(originalNode->getEffectInstance().get(), false);

    return true;
}

Effect*
Effect::getCloneOf() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr original = getInternalNode()->getMasterNode();

    return original ? new Effect(original) : NULL;
}

QString
Effect::getScriptName() const
{
    if ( raiseIfEffectDeleted(this, true) ) {
        return {};
    }

    return QString::fromUtf8( getInternalNode()->getScriptName_mt_safe().c_str() );
}

bool
Effect::setScriptName(const QString& scriptName)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setScriptName()", "Effect.setScriptNameLater()") ) {
        return {};
    }
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    try {
        getInternalNode()->setScriptName( scriptName.toStdString() );
    } catch (...) {
        return false;
    }
    markProjectModified( getInternalNode()->getApp() );

    return true;
}

QString
Effect::getLabel() const
{
    if ( raiseIfEffectDeleted(this, true) ) {
        return {};
    }

    return QString::fromUtf8( getInternalNode()->getLabel_mt_safe().c_str() );
}

void
Effect::setLabel(const QString& name)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setLabel()", "Effect.setLabelLater()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    const NodePtr node = getInternalNode();
    const std::string before = node->getLabel_mt_safe();
    node->setLabel( name.toStdString() );
    if (node->getLabel_mt_safe() != before) {
        markProjectModified( node->getApp() );
    }
}

QString
Effect::getInputLabel(int inputNumber)
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    try {
        return QString::fromUtf8( getInternalNode()->getInputLabel(inputNumber).c_str() );
    } catch (const std::exception& e) {
        getInternalNode()->getApp()->appendPlainTextToScriptEditor( e.what() );
    }

    return QString();
}

QString
Effect::getPluginID() const
{
    if ( raiseIfEffectDeleted(this, true) ) {
        return {};
    }

    return QString::fromUtf8( getInternalNode()->getPluginID().c_str() );
}

int
Effect::getPluginMajorVersion() const
{
    if ( raiseIfEffectDeleted(this, true) ) {
        return -1;
    }

    return getInternalNode()->getMajorVersion();
}

NodeUpgradeReport
Effect::upgradeToLatestVersion()
{
    // it replaces the node in the graph, which the renders read
    if ( raiseIfNotMainThread("Effect.upgradeToLatestVersion()") || raiseIfEffectDeleted(this) ) {
        return NodeUpgradeReport();
    }
    // the upgrade destroys the node, which an undo group would have to bring back
    const AppInstancePtr app = getInternalNode()->getApp();
    if ( app && (app->getUndoGroupDepth() > 0) ) {
        PyErr_SetString(PyExc_RuntimeError, "Effect.upgradeToLatestVersion(): an undo group is open, and the upgrade can't be undone");

        return NodeUpgradeReport();
    }

    return NodeUpgradeReport( upgradeNodeToLatestMajor( getInternalNode() ) );
}

NodeUpgradeReport::NodeUpgradeReport(const NodeUpgradeResult& result)
    : _result(result)
{
}

namespace {
std::list<QString>
toQStrings(const std::vector<std::string>& strings)
{
    std::list<QString> list;
    for (const std::string& str : strings) {
        list.push_back( QString::fromUtf8( str.c_str() ) );
    }

    return list;
}
} // anonymous namespace

QString
NodeUpgradeReport::getNodeName() const
{
    return QString::fromUtf8( _result.nodeName.c_str() );
}

QString
NodeUpgradeReport::getPluginID() const
{
    return QString::fromUtf8( _result.pluginID.c_str() );
}

int
NodeUpgradeReport::getOldVersion() const
{
    return _result.oldMajor;
}

int
NodeUpgradeReport::getNewVersion() const
{
    return _result.newMajor;
}

bool
NodeUpgradeReport::isUpgraded() const
{
    return _result.upgraded;
}

QString
NodeUpgradeReport::getReason() const
{
    return _result.reason;
}

std::list<QString>
NodeUpgradeReport::getParamsNotCarriedOver() const
{
    return toQStrings(_result.paramsNotCarriedOver);
}

std::list<QString>
NodeUpgradeReport::getParamsConverted() const
{
    return toQStrings(_result.paramsConverted);
}

std::list<QString>
NodeUpgradeReport::getNewParams() const
{
    return toQStrings(_result.newParams);
}

std::list<QString>
NodeUpgradeReport::getDefaultsChanged() const
{
    return toQStrings(_result.defaultsChanged);
}

std::list<QString>
NodeUpgradeReport::getLinksNotRestored() const
{
    return toQStrings(_result.linksNotRestored);
}

std::list<QString>
NodeUpgradeReport::getInputsNotReconnected() const
{
    return toQStrings(_result.inputsNotReconnected);
}

Effect*
NodeUpgradeReport::getNode() const
{
    const NodePtr node = _result.node.lock();

    return ( node && node->isActivated() ) ? new Effect(node) : NULL;
}

QString
NodeUpgradeReport::getDescription() const
{
    return describeNodeUpgrade(_result);
}

Param*
Effect::createParamWrapperForKnob(const KnobIPtr& knob)
{
    int dims = knob->getDimension();
    KnobIntPtr isInt = std::dynamic_pointer_cast<KnobInt>(knob);
    KnobDoublePtr isDouble = std::dynamic_pointer_cast<KnobDouble>(knob);
    KnobBoolPtr isBool = std::dynamic_pointer_cast<KnobBool>(knob);
    KnobChoicePtr isChoice = std::dynamic_pointer_cast<KnobChoice>(knob);
    KnobColorPtr isColor = std::dynamic_pointer_cast<KnobColor>(knob);
    KnobStringPtr isString = std::dynamic_pointer_cast<KnobString>(knob);
    KnobFilePtr isFile = std::dynamic_pointer_cast<KnobFile>(knob);
    KnobOutputFilePtr isOutputFile = std::dynamic_pointer_cast<KnobOutputFile>(knob);
    KnobPathPtr isPath = std::dynamic_pointer_cast<KnobPath>(knob);
    KnobButtonPtr isButton = std::dynamic_pointer_cast<KnobButton>(knob);
    KnobGroupPtr isGroup = std::dynamic_pointer_cast<KnobGroup>(knob);
    KnobPagePtr isPage = std::dynamic_pointer_cast<KnobPage>(knob);
    KnobParametricPtr isParametric = std::dynamic_pointer_cast<KnobParametric>(knob);
    KnobSeparatorPtr isSep = std::dynamic_pointer_cast<KnobSeparator>(knob);
    KnobBytesPtr isBytes = std::dynamic_pointer_cast<KnobBytes>(knob);
    KnobStringBasePtr isStringBase = std::dynamic_pointer_cast<KnobStringBase>(knob);

    if (isInt) {
        switch (dims) {
        case 1:

            return new IntParam(isInt);
        case 2:

            return new Int2DParam(isInt);
        case 3:

            return new Int3DParam(isInt);
        default:
            // e.g. a rectangle (4 values): its values by dimension (getValue(dimension), setValue(value, dimension))
            return new IntParam(isInt);
        }
    } else if (isDouble) {
        switch (dims) {
        case 1:

            return new DoubleParam(isDouble);
        case 2:

            return new Double2DParam(isDouble);
        case 3:

            return new Double3DParam(isDouble);
        default:
            // e.g. a rectangle (4 values), the Extra Matrix of a Roto node and of its shapes (9 values): its values by
            // dimension (getValue(dimension), setValue(value, dimension)), as a Python project sets them (#2456)
            return new DoubleParam(isDouble);
        }
    } else if (isBool) {
        return new BooleanParam(isBool);
    } else if (isChoice) {
        return new ChoiceParam(isChoice);
    } else if (isColor) {
        return new ColorParam(isColor);
    } else if (isString) {
        return new StringParam(isString);
    } else if (isFile) {
        return new FileParam(isFile);
    } else if (isOutputFile) {
        return new OutputFileParam(isOutputFile);
    } else if (isPath) {
        return new PathParam(isPath);
    } else if (isGroup) {
        return new GroupParam(isGroup);
    } else if (isPage) {
        return new PageParam(isPage);
    } else if (isParametric) {
        return new ParametricParam(isParametric);
    } else if (isButton) {
        return new ButtonParam(isButton);
    } else if (isSep) {
        return new SeparatorParam(isSep);
    } else if (isBytes) {
        return new BytesParam(isBytes);
    } else if (isStringBase) {
        // A string parameter without a class of its own, the project's Default Layers (KnobLayers): its value is the
        // encoded table, which a project saved as Python restores
        return new StringParamBase(isStringBase);
    }

    return NULL;
} // Effect::createParamWrapperForKnob

std::list<Param*>
Effect::getParams() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    std::list<Param*> ret;
    // a copy made under the holder's mutex: a render callback may call it while the main thread adds a user parameter
    const EffectInstancePtr effect = getInternalNode()->getEffectInstance();
    const KnobsVec knobs = effect ? effect->getKnobs_mt_safe() : KnobsVec();

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        Param* p = createParamWrapperForKnob(*it);
        if (p) {
            ret.push_back(p);
        }
    }

    return ret;
}

Param*
Effect::getParam(const QString& name) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();

    QString fallbackSearchName;
    if (node->getApp()->isCreatingPythonGroup()) {
        // Before Natron 2.2.3, all dynamic choice parameters for multiplane had a string parameter.
        // The string parameter had the same name as the choice parameter plus "Choice" appended.
        // If we found such a parameter, retrieve the string from it.
        QString str = QString::fromUtf8("Choice");
        if (name.endsWith(str)) {
            fallbackSearchName = name.mid(0, name.size() - str.size());
        }
    }
    // also the script name of an OFX parameter (KnobI::getPythonName())
    const EffectInstancePtr effect = node->getEffectInstance();
    KnobIPtr knob = effect ? effect->getKnobByPythonName( name.toStdString() ) : KnobIPtr();

    if (knob) {
        return createParamWrapperForKnob(knob);
    } else {
        if ( node->getApp()->isCreatingPythonGroup() ) {
            // A project or PyPlug script that names a parameter that its plug-in renamed by letter case only, as
            // Node::loadKnob() loads it (#2964): the only parameter whose name equals name up to case. The warning is
            // written at each call: a script that names the parameter for its value and again for its expression or
            // links writes it twice (no state records what the current script already reported).
            const KnobIPtr caseVariant = node->getKnobByNameUpToCase( name.toStdString() );
            if (caseVariant) {
                node->warnKnobLoadedByCase( *caseVariant, name.toStdString() );

                return createParamWrapperForKnob(caseVariant);
            }
        }
        if (!fallbackSearchName.isEmpty()) {
            return getParam(fallbackSearchName);
        }
        return NULL;
    }
}

int
Effect::getCurrentTime() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    return getInternalNode()->getEffectInstance()->getCurrentTime();
}

void
Effect::setPosition(double x,
                    double y)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setPosition()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    const NodePtr node = getInternalNode();
    double x0, y0, x1, y1;
    node->getPosition(&x0, &y0);
    node->setPosition(x, y);
    node->getPosition(&x1, &y1);
    if ( (x1 != x0) || (y1 != y0) ) {
        markProjectModified( node->getApp() );
    }
}

void
Effect::getPosition(double* x,
                    double* y) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    getInternalNode()->getPosition(x, y);
}

void
Effect::setSize(double w,
                double h)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setSize()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    const NodePtr node = getInternalNode();
    double w0, h0, w1, h1;
    node->getSize(&w0, &h0);
    node->setSize(w, h);
    node->getSize(&w1, &h1);
    if ( (w1 != w0) || (h1 != h0) ) {
        markProjectModified( node->getApp() );
    }
}

void
Effect::getSize(double* w,
                double* h) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    getInternalNode()->getSize(w, h);
}

void
Effect::getColor(double* r,
                 double *g,
                 double* b) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    bool hasColor = getInternalNode()->getColor(r, g, b);
    Q_UNUSED(hasColor);
}

void
Effect::setColor(double r,
                 double g,
                 double b)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setColor()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    const NodePtr node = getInternalNode();
    double r0, g0, b0, r1, g1, b1;
    const bool hadColor = node->getColor(&r0, &g0, &b0);
    node->setColor(r, g, b);
    const bool hasColor = node->getColor(&r1, &g1, &b1);
    if ( (hasColor != hadColor) || (r1 != r0) || (g1 != g0) || (b1 != b0) ) {
        markProjectModified( node->getApp() );
    }
}

bool
Effect::isNodeSelected() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    return getInternalNode()->isUserSelected();
}

void
Effect::beginChanges()
{
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    getInternalNode()->getEffectInstance()->beginChanges();
    getInternalNode()->beginInputEdition();
}

void
Effect::endChanges()
{
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    getInternalNode()->getEffectInstance()->endChanges();
    getInternalNode()->endInputEdition(true);
}

IntParam*
UserParamHolder::createIntParam(const QString& name,
                                const QString& label,
                                int dimension)
{
    if ( raiseIfHolderCantChange(this, "createIntParam()") ) {
        return {};
    }
    if (dimension < 1) {
        PyErr_SetString(PyExc_ValueError, "createIntParam: the dimension must be 1 or more");

        return nullptr;
    }
    KnobIntPtr knob = _holder->createIntKnob(name.toStdString(), label.toStdString(), dimension);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        // a Int2DParam or a Int3DParam for 2 or 3 dimensions, as createInt2DParam() and createInt3DParam()
        return dynamic_cast<IntParam*>( Effect::createParamWrapperForKnob(knob) );
    } else {
        return 0;
    }
}

Int2DParam*
UserParamHolder::createInt2DParam(const QString& name,
                                  const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createInt2DParam()") ) {
        return {};
    }
    KnobIntPtr knob = _holder->createIntKnob(name.toStdString(), label.toStdString(), 2);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new Int2DParam(knob);
    } else {
        return 0;
    }
}

Int3DParam*
UserParamHolder::createInt3DParam(const QString& name,
                                  const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createInt3DParam()") ) {
        return {};
    }
    KnobIntPtr knob = _holder->createIntKnob(name.toStdString(), label.toStdString(), 3);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new Int3DParam(knob);
    } else {
        return 0;
    }
}

DoubleParam*
UserParamHolder::createDoubleParam(const QString& name,
                                   const QString& label,
                                   int dimension)
{
    if ( raiseIfHolderCantChange(this, "createDoubleParam()") ) {
        return {};
    }
    if (dimension < 1) {
        PyErr_SetString(PyExc_ValueError, "createDoubleParam: the dimension must be 1 or more");

        return nullptr;
    }
    KnobDoublePtr knob = _holder->createDoubleKnob(name.toStdString(), label.toStdString(), dimension);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        // a Double2DParam or a Double3DParam for 2 or 3 dimensions, as createDouble2DParam() and createDouble3DParam()
        return dynamic_cast<DoubleParam*>( Effect::createParamWrapperForKnob(knob) );
    } else {
        return 0;
    }
}

Double2DParam*
UserParamHolder::createDouble2DParam(const QString& name,
                                     const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createDouble2DParam()") ) {
        return {};
    }
    KnobDoublePtr knob = _holder->createDoubleKnob(name.toStdString(), label.toStdString(), 2);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new Double2DParam(knob);
    } else {
        return 0;
    }
}

Double3DParam*
UserParamHolder::createDouble3DParam(const QString& name,
                                     const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createDouble3DParam()") ) {
        return {};
    }
    KnobDoublePtr knob = _holder->createDoubleKnob(name.toStdString(), label.toStdString(), 3);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new Double3DParam(knob);
    } else {
        return 0;
    }
}

BooleanParam*
UserParamHolder::createBooleanParam(const QString& name,
                                    const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createBooleanParam()") ) {
        return {};
    }
    KnobBoolPtr knob = _holder->createBoolKnob( name.toStdString(), label.toStdString() );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new BooleanParam(knob);
    } else {
        return 0;
    }
}

ChoiceParam*
UserParamHolder::createChoiceParam(const QString& name,
                                   const QString& label,
                                   int dimension)
{
    if ( raiseIfHolderCantChange(this, "createChoiceParam()") ) {
        return {};
    }
    if ( (dimension < 1) || (dimension > 2) ) {
        PyErr_SetString(PyExc_ValueError, "createChoiceParam: the dimension must be 1 or 2");

        return 0;
    }
    KnobChoicePtr knob = _holder->createChoiceKnob( name.toStdString(), label.toStdString(), true, dimension );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new ChoiceParam(knob);
    } else {
        return 0;
    }
}

ColorParam*
UserParamHolder::createColorParam(const QString& name,
                                  const QString& label,
                                  bool useAlpha)
{
    if ( raiseIfHolderCantChange(this, "createColorParam()") ) {
        return {};
    }
    KnobColorPtr knob = _holder->createColorKnob(name.toStdString(), label.toStdString(), useAlpha ? 4 : 3);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new ColorParam(knob);
    } else {
        return 0;
    }
}

StringParam*
UserParamHolder::createStringParam(const QString& name,
                                   const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createStringParam()") ) {
        return {};
    }
    KnobStringPtr knob = _holder->createStringKnob( name.toStdString(), label.toStdString() );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new StringParam(knob);
    } else {
        return 0;
    }
}

FileParam*
UserParamHolder::createFileParam(const QString& name,
                                 const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createFileParam()") ) {
        return {};
    }
    KnobFilePtr knob = _holder->createFileKnob( name.toStdString(), label.toStdString() );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new FileParam(knob);
    } else {
        return 0;
    }
}

OutputFileParam*
UserParamHolder::createOutputFileParam(const QString& name,
                                       const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createOutputFileParam()") ) {
        return {};
    }
    KnobOutputFilePtr knob = _holder->createOuptutFileKnob( name.toStdString(), label.toStdString() );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new OutputFileParam(knob);
    } else {
        return 0;
    }
}

PathParam*
UserParamHolder::createPathParam(const QString& name,
                                 const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createPathParam()") ) {
        return {};
    }
    KnobPathPtr knob = _holder->createPathKnob( name.toStdString(), label.toStdString() );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new PathParam(knob);
    } else {
        return 0;
    }
}

ButtonParam*
UserParamHolder::createButtonParam(const QString& name,
                                   const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createButtonParam()") ) {
        return {};
    }
    KnobButtonPtr knob = _holder->createButtonKnob( name.toStdString(), label.toStdString() );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new ButtonParam(knob);
    } else {
        return 0;
    }
}

SeparatorParam*
UserParamHolder::createSeparatorParam(const QString& name,
                                      const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createSeparatorParam()") ) {
        return {};
    }
    KnobSeparatorPtr knob = _holder->createSeparatorKnob( name.toStdString(), label.toStdString() );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new SeparatorParam(knob);
    } else {
        return 0;
    }
}

GroupParam*
UserParamHolder::createGroupParam(const QString& name,
                                  const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createGroupParam()") ) {
        return {};
    }
    KnobGroupPtr knob = _holder->createGroupKnob( name.toStdString(), label.toStdString() );

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new GroupParam(knob);
    } else {
        return 0;
    }
}

PageParam*
UserParamHolder::createPageParam(const QString& name,
                                 const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createPageParam()") ) {
        return {};
    }
    if (!_holder) {
        assert(false);

        return 0;
    }
    KnobPagePtr knob = _holder->createPageKnob( name.toStdString(), label.toStdString() );
    if (knob) {
        return new PageParam(knob);
    } else {
        return 0;
    }
}

ParametricParam*
UserParamHolder::createParametricParam(const QString& name,
                                       const QString& label,
                                       int nbCurves)
{
    if ( raiseIfHolderCantChange(this, "createParametricParam()") ) {
        return {};
    }
    KnobParametricPtr knob = _holder->createParametricKnob(name.toStdString(), label.toStdString(), nbCurves);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new ParametricParam(knob);
    } else {
        return 0;
    }
}

bool
UserParamHolder::removeParam(Param* param)
{
    if ( raiseIfHolderCantChange(this, "removeParam()") ) {
        return {};
    }
    if (!param) {
        return false;
    }
    if ( !param->getInternalKnob() ) {
        return false;
    }
    if ( !param->getInternalKnob()->isUserKnob() ) {
        return false;
    }

    _holder->deleteKnob(param->getInternalKnob().get(), true);

    return true;
}

PageParam*
Effect::getUserPageParam() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    KnobPagePtr page = getInternalNode()->getEffectInstance()->getOrCreateUserPageKnob();

    assert(page);

    return new PageParam(page);
}

void
UserParamHolder::refreshUserParamsGUI()
{
    if ( raiseIfHolderCantChange(this, "refreshUserParamsGUI()") ) {
        return;
    }
    _holder->recreateUserKnobs(false);
}


Roto*
Effect::getRotoContext() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    RotoContextPtr roto = getInternalNode()->getRotoContext();

    if (roto) {
        return new Roto(roto);
    }

    return 0;
}

Tracker*
Effect::getTrackerContext() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    TrackerContextPtr t = getInternalNode()->getTrackerContext();

    if (t) {
        return new Tracker(t);
    }

    return 0;
}

RectD
Effect::getRegionOfDefinition(double time,
                              int view) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    RectD rod;

    if ( !getInternalNode()->getEffectInstance() ) {
        return rod;
    }
    U64 hash = getInternalNode()->getHashValue();
    bool isProject;
    StatusEnum stat = getInternalNode()->getEffectInstance()->getRegionOfDefinition_public(hash, time, RenderScale::identity, ViewIdx(view), &rod, &isProject);
    if (stat != eStatusOK) {
        return RectD();
    }

    return rod;
}

void
Effect::setSubGraphEditable(bool editable)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setSubGraphEditable()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    NodeGroup* isGroup = getInternalNode()->isEffectGroup();
    if (isGroup) {
        isGroup->setSubGraphEditable(editable);
    }
}

bool
Effect::addUserPlane(const QString& planeName,
                     const QStringList& channels)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.addUserPlane()") ) {
        return {};
    }
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    if ( planeName.isEmpty() ||
         ( channels.size() < 1) ||
         ( channels.size() > 4) ) {
        return false;
    }
    std::string compsGlobal;
    std::vector<std::string> chans( channels.size() );
    int i = 0;
    for (QStringList::const_iterator it = channels.begin(); it != channels.end(); ++it, ++i) {
        std::string c = it->toStdString();
        compsGlobal.append(c);
        chans[i] = c;
    }
    ImagePlaneDesc comp(planeName.toStdString(), planeName.toStdString(), compsGlobal, chans);

    return getInternalNode()->addUserComponents(comp);
}

std::list<ImageLayer>
Effect::getAvailableLayers(int inputNb) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    return getAvailableLayers( inputNb, getInternalNode()->getApp()->getTimeLine()->currentFrame(), 0 );
}

std::list<ImageLayer>
Effect::getAvailableLayers(int inputNb,
                           double time,
                           int view) const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    std::list<ImageLayer> ret;

    if (view < 0) {
        return ret;
    }

    std::list<ImagePlaneDesc> availComps;
    getInternalNode()->getEffectInstance()->getAvailableLayers(time, ViewIdx(view), inputNb, &availComps);
    for (std::list<ImagePlaneDesc>::iterator it = availComps.begin(); it != availComps.end(); ++it) {
        ret.push_back(ImageLayer(*it));
    }


    return ret;
}

std::pair<double, double>
Effect::getFrameRange() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();

    if ( !node->getEffectInstance() ) {
        return std::make_pair(0., 0.);
    }
    double first = 0., last = 0.;
    // bypass the cache: it is keyed by the node hash, which does not change with the project frame range
    node->getEffectInstance()->getFrameRange_public(node->getHashValue(), &first, &last, true);

    return std::make_pair(first, last);
}

RectI
Effect::getOutputFormat() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();

    return node->getEffectInstance()->getOutputFormat();
}

double
Effect::getFrameRate() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();

    return node->getEffectInstance()->getFrameRate();
}

double
Effect::getPixelAspectRatio() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();

    return node->getEffectInstance()->getAspectRatio(-1);
}

ImageBitDepthEnum
Effect::getBitDepth() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();

    return node->getEffectInstance()->getBitDepth(-1);
}

ImagePremultiplicationEnum
Effect::getPremult() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    NodePtr node = getInternalNode();

    return node->getEffectInstance()->getPremult();
}

void
Effect::setPagesOrder(const QStringList& pages)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setPagesOrder()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    std::list<std::string> order;
    for (QStringList::const_iterator it = pages.begin(); it != pages.end(); ++it) {
        order.push_back( it->toStdString() );
    }
    getInternalNode()->setPagesOrder(order);
}

void
Effect::setConvertedPyPlugInfo(const QString& pluginID,
                               int version,
                               const QString& label,
                               const QString& grouping,
                               const QString& description,
                               const QString& iconFilePath)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setConvertedPyPlugInfo()") ) {
        return;
    }
    NodePtr node = getInternalNode();
    if ( raiseIfNodeDeleted( node.get() ) ) {
        return;
    }
    if ( !node || !node->isEffectGroup() ) {
        PyErr_SetString(PyExc_ValueError, "setConvertedPyPlugInfo: the node is not a Group");

        return;
    }
    if ( node->isPyPlug() ) {
        // its plug-in would change, and its sub-graph would stay locked: neither a PyPlug nor a converted Group
        PyErr_SetString(PyExc_ValueError, "setConvertedPyPlugInfo: the node is a PyPlug: convert it to a Group first");

        return;
    }
    std::list<std::string> groupingList;
    for (const QString& g : grouping.split( QLatin1Char('/'), Qt::SkipEmptyParts )) {
        groupingList.push_back( g.toStdString() );
    }
    // as a .ntp load does (Node::load()): the node stays a Group, whose PyPlug was edited
    node->setPluginIDAndVersionForGui( groupingList, label.toStdString(), pluginID.toStdString(), description.toStdString(),
                                       pyPlugIconToLoad( pluginID.toStdString(), version, iconFilePath.toStdString() ), static_cast<unsigned int>( std::max(version, 0) ) );
    node->setPyPlugEdited(true);
}

void
Effect::setSavedGroupPyPlug(const QString& pluginID,
                            int version,
                            const QString& pythonModule)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.setSavedGroupPyPlug()") ) {
        return;
    }
    NodePtr node = getInternalNode();
    if ( raiseIfNodeDeleted( node.get() ) ) {
        return;
    }
    if ( !node || !node->isEffectGroup() ) {
        PyErr_SetString(PyExc_ValueError, "setSavedGroupPyPlug: the node is not a Group");

        return;
    }
    if ( node->isPyPlug() ) {
        PyErr_SetString(PyExc_ValueError, "setSavedGroupPyPlug: the node is already a PyPlug");

        return;
    }
    if ( pluginID.isEmpty() || pythonModule.isEmpty() || (version < 0) ) {
        PyErr_SetString(PyExc_ValueError, "setSavedGroupPyPlug: the PyPlug ID, version and module must be given");

        return;
    }
    const AppInstancePtr app = node->getApp();
    if (!app) {
        PyErr_SetString(PyExc_RuntimeError, "setSavedGroupPyPlug: the node has no application");

        return;
    }
    // as a .ntp load does (AppInstance::createNodeInternal())
    app->setSavedGroupPyPlug( node, pythonModule.toStdString(), pluginID.toStdString(), static_cast<unsigned int>(version) );
}

void
Effect::setCacheKeys(const QString& cacheID,
                     unsigned long long knobsAge,
                     unsigned long long valuesDigest)
{
    // the renders read the hashes (#2515)
    if ( raiseIfNotMainThread("Effect.setCacheKeys()") ) {
        return;
    }
    NodePtr node = getInternalNode();
    if ( raiseIfNodeDeleted( node.get() ) ) {
        return;
    }
    node->setCacheKeys( cacheID.toStdString(), static_cast<U64>(knobsAge), static_cast<U64>(valuesDigest) );
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT
