/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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
#include <set>
#include <stdexcept>
#include <tuple>

#include <QCoreApplication>
#include <QThread>
#include <QTimer>

#include "Engine/Node.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobSerialization.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/PyAppInstance.h"
#include "Engine/PyRoto.h"
#include "Engine/PyTracker.h"
#include "Engine/TimeLine.h"
#include "Engine/Hash64.h"

NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

// The functions of an Effect whose node was destroyed (freed, e.g. by Effect.destroy() outside an undo group) or
// deleted (kept for undo) raise RuntimeError (see raiseIfNodeDeleted()). identity: getScriptName(), getLabel() and
// getPluginID(), which still answer for a deleted node.
static bool
raiseIfEffectDeleted(const Effect* effect,
                     bool identity = false)
{
    const NodePtr node = effect->getInternalNode();

    if (identity && node) {
        return false;
    }

    return raiseIfNodeDeleted(node.get(), true);
}

// The user parameters of a destroyed or deleted node can't be created or removed. The holder of an Effect is the
// EffectInstance of its node, freed with it: only the Effect's weak pointer to the node can tell.
static bool
raiseIfHolderDeleted(const UserParamHolder* holder)
{
    const Effect* effect = dynamic_cast<const Effect*>(holder);

    return effect && raiseIfEffectDeleted(effect);
}

// Creating or removing a user parameter edits the node that other threads (the renders) use: on the main thread
// only (#2515). function: the name of the Python function, for the error.
static bool
raiseIfHolderCantChange(const UserParamHolder* holder,
                        const char* function)
{
    return raiseIfNotMainThread(function) || raiseIfHolderDeleted(holder);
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

// Effect.destroy(), and the deletion that Effect.destroyLater() queues: on the main thread
static void
destroyEffectNode(const NodePtr& node,
                  bool autoReconnect)
{
    assert( QThread::currentThread() == qApp->thread() );
    AppInstancePtr app = node->getApp();

    // in an undo group (App.beginUndoGroup()), the node is only deactivated, so that undo can restore it
    if ( app && app->deleteNodeInUndoGroup(node, autoReconnect) ) {
        return;
    }
    node->destroyNode(false, autoReconnect);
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

// The deletion that Effect.destroyLater() queued, on the main thread. callback: the render callback that called
// destroyLater(), if any (it expires when the callback returns).
static void
runQueuedDestroy(const NodeWPtr& weakNode,
                 const std::weak_ptr<int>& callback,
                 bool autoReconnect)
{
    const NodePtr pending = weakNode.lock();

    if (!pending) {
        return;
    }
    if ( !callback.expired() || pending->isRenderCallbackRunning() ) {
        // The render callback that called destroyLater(), or a render callback of the node, has not returned yet (in
        // the GUI, the main thread runs its events meanwhile): try again soon
        QTimer::singleShot(10, qApp, [weakNode, callback, autoReconnect]() {
            runQueuedDestroy(weakNode, callback, autoReconnect);
        });

        return;
    }
    // The node may be gone meanwhile: deleted by the user, or freed with its project or its Group. A project that
    // closes frees its nodes (only reached when the close runs events, e.g. while it waits for a save).
    const AppInstancePtr app = pending->getApp();
    const bool closing = app && app->getProject() && app->getProject()->isProjectClosing();
    if ( !pending->isDeleted() && pending->getEffectInstance() && !closing ) {
        destroyEffectNode(pending, autoReconnect);
    }
    pending->unmarkDestroyPending();
}

void
Effect::destroyLater(bool autoReconnect)
{
    NodePtr node = getInternalNode();
    if ( !node || node->isDeleted() ) {
        return;
    }
    // the render callback that calls this, if any: the deletion waits until it returns
    const std::weak_ptr<int> callback = Node::RenderCallbackScope::runningCallbackOfThread();
    const bool mainThread = QThread::currentThread() == qApp->thread();
    if ( mainThread && callback.expired() && !node->isRenderCallbackRunning() ) {
        // destroy() never frees the node under the code that uses it (a callback of the node, a render): it waits
        if ( !node->isDestroyPending() ) {
            destroyEffectNode(node, autoReconnect);
        }

        return;
    }
    // A deletion is already queued (a second destroyLater())
    if ( !node->markDestroyPending() ) {
        return;
    }
    // From now on, no render of the node itself starts (see Node::markDestroyPending()). The main thread deletes it
    // once it runs its events (in NatronRenderer, only in App.waitForRenders()), the callback that called this and
    // the render callbacks of the node have returned, and destroyNode() waits for the renders of the node. This
    // never waits for the main thread: it may be waiting for the render in App.render().
    const NodeWPtr weakNode = node;
    QMetaObject::invokeMethod(qApp, [weakNode, callback, autoReconnect]() {
        runQueuedDestroy(weakNode, callback, autoReconnect);
    }, Qt::QueuedConnection);
}

int
Effect::getMaxInputCount() const
{
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    return getInternalNode()->getNInputs();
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

    return ret == Node::eCanConnectInput_ok ||
           ret == Node::eCanConnectInput_differentFPS ||
           ret == Node::eCanConnectInput_differentPars;
}

bool
Effect::connectInput(int inputNumber,
                     const Effect* input)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.connectInput()") ) {
        return {};
    }
    if ( raiseIfEffectDeleted(this) ) {
        return {};
    }
    if ( input && raiseIfEffectDeleted(input) ) {
        return false;
    }
    if ( canConnectInput(inputNumber, input) ) {
        recordInputsForUndoGroup();

        return getInternalNode()->connectInput(input->getInternalNode(), inputNumber);
    } else {
        return false;
    }
}

void
Effect::disconnectInput(int inputNumber)
{
    // the renders read the graph (#2515)
    if ( raiseIfNotMainThread("Effect.disconnectInput()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    recordInputsForUndoGroup();
    getInternalNode()->disconnectInput(inputNumber);
}

void
Effect::recordInputsForUndoGroup()
{
    NodePtr node = getInternalNode();
    AppInstancePtr app = node ? node->getApp() : AppInstancePtr();

    if (app) {
        app->recordInputsForUndoGroup(node);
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
    if ( raiseIfNotMainThread("Effect.setScriptName()") ) {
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
    if ( raiseIfNotMainThread("Effect.setLabel()") ) {
        return;
    }
    if ( raiseIfEffectDeleted(this) ) {
        return;
    }
    return getInternalNode()->setLabel( name.toStdString() );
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
        getInternalNode()->getApp()->appendToScriptEditor( e.what() );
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

    if (isInt) {
        switch (dims) {
        case 1:

            return new IntParam(isInt);
        case 2:

            return new Int2DParam(isInt);
        case 3:

            return new Int3DParam(isInt);
        default:
            break;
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
            break;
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
    const KnobsVec& knobs = getInternalNode()->getKnobs();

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
    KnobIPtr knob = node->getKnobByName( name.toStdString() );

    if (knob) {
        return createParamWrapperForKnob(knob);
    } else {
        if (!fallbackSearchName.isEmpty()) {
            return getParam(fallbackSearchName);
        }
        // A Boolean that a Choice replaced (filterKnobBooleanReplacedByChoiceCompat()): a script setting False or True
        // sets the option 0 or 1
        const char* choiceName = node->getApp()->isCreatingPythonGroup() ? filterKnobBooleanReplacedByChoiceCompat( name.toStdString() ) : nullptr;
        KnobIPtr choice = choiceName ? node->getKnobByName(choiceName) : KnobIPtr();
        if ( std::dynamic_pointer_cast<KnobChoice>(choice) ) {
            return createParamWrapperForKnob(choice);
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
    getInternalNode()->setPosition(x, y);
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
    getInternalNode()->setSize(w, h);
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
    getInternalNode()->setColor(r, g, b);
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
                                const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createIntParam()") ) {
        return {};
    }
    KnobIntPtr knob = _holder->createIntKnob(name.toStdString(), label.toStdString(), 1);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new IntParam(knob);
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
                                   const QString& label)
{
    if ( raiseIfHolderCantChange(this, "createDoubleParam()") ) {
        return {};
    }
    KnobDoublePtr knob = _holder->createDoubleKnob(name.toStdString(), label.toStdString(), 1);

    if (knob) {
        KnobPagePtr userPage = _holder->getOrCreateUserPageKnob();
        if (userPage) {
            userPage->addKnob(knob);
        }

        return new DoubleParam(knob);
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
    ImagePlaneDesc comp(planeName.toStdString(),planeName.toStdString(), compsGlobal, chans);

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
                                       iconFilePath.toStdString(), static_cast<unsigned int>( std::max(version, 0) ) );
    node->setPyPlugEdited(true);
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT
