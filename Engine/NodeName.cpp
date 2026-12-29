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

#include "NodePrivate.h"

#include <QThread>

#include <algorithm>
#include <set>
#include <sstream>

#include "Engine/AppInstance.h"
#include "Engine/GroupOutput.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Project.h"
#include "Engine/PythonObjectRef.h"
#include "Engine/RotoContext.h"
#include "Engine/RotoDrawableItem.h"

NATRON_NAMESPACE_ENTER

// Trim underscore followed by digits at the end of baseName (see #732).
static
void trimNumber(std::string &baseName)
{
    std::size_t found_underscore = baseName.rfind('_');
    if (found_underscore != std::string::npos && found_underscore != (baseName.size() - 1)) {
        std::size_t found_nondigit = baseName.find_last_not_of("0123456789");
        if (found_nondigit == found_underscore) {
            baseName.erase(found_underscore);
        }
    }
}

std::string
availableScriptName(const std::string& name,
                    const std::function<bool(const std::string&)>& isUsed)
{
    if ( !isUsed(name) ) {
        return name;
    }
    std::string baseName = name;
    trimNumber(baseName);
    if ( !isUsed(baseName) ) {
        return baseName;
    }
    for (int no = 2;; ++no) {
        const std::string candidate = baseName + '_' + std::to_string(no);
        if ( !isUsed(candidate) ) {
            return candidate;
        }
    }
}

// Each candidate is looked up in the index of the names of the group (NodeCollection::isScriptNameUsed()): reading
// the names of all the nodes for each node made the naming of pasted or loaded nodes quadratic (#1743, #2215).
static std::string
availableScriptName(const NodeCollection& group,
                    const Node* node,
                    const std::string& name)
{
    return availableScriptName(name, [&group, node](const std::string& candidate) {
        return group.isScriptNameUsed(candidate, node);
    });
}

void
Node::initNodeScriptName(const NodeSerialization* serialization, const QString& fixedName)
{
    /*
     If the serialization is not null, we are either pasting a node or loading it from a project.
     */
    NodeCollectionPtr group = getGroup();
    bool isMultiInstanceChild = false;
    if ( !_imp->multiInstanceParentName.empty() ) {
        isMultiInstanceChild = true;
    }

    if (!fixedName.isEmpty()) {

        std::string name = fixedName.toStdString();
        // If the script name is available, use it as is (else we get issue #755).
        // Else look for a similar name by adding a (different) number suffix.
        if (group) {
            name = availableScriptName(*group, this, name);
        }
        //This version of setScriptName will not error if the name is invalid or already taken
        setScriptName_no_error_check(name);

    } else if (serialization) {
        // The serialized cache ID keeps the cache entries of the node valid (e.g. those of the disk cache, from the
        // last time the project was opened), unless another node has it: a copy of a node (pasted, or put into a
        // group with Ctrl+G), or a node of another project of this process (#1855). setScriptName() below then
        // gives the node another one. So does a cache ID that another project gave (pasted from another project), or
        // that has no project prefix (saved by Natron 2.5, whose disk caches 2.6 does not restore, #2173).
        const std::string& serializedCacheID = serialization->getCacheID();
        const AppInstancePtr app = getApp();
        if ( group && !serializedCacheID.empty() && ( !app || app->getProject()->isCacheIDOfProject(serializedCacheID) ) &&
             appPTR->reserveCacheID(serializedCacheID) ) {
            QMutexLocker k(&_imp->nameMutex);
            assert(!_imp->cacheIDReserved);
            _imp->cacheID = serializedCacheID;
            _imp->cacheIDReserved = true;
        }
        std::string name = serialization->getNodeScriptName();
        // If the serialized script name is available, use it as is (else we get issue #755).
        // Else look for a similar name by adding a (different) number suffix.
        if (group) {
            name = availableScriptName(*group, this, name);
        }

        //This version of setScriptName will not error if the name is invalid or already taken
        setScriptName_no_error_check(name);
        setLabel( serialization->getNodeLabel() );

    } else {
        std::string name;
        QString pluginLabel;
        AppManager::AppTypeEnum appType = appPTR->getAppType();
        if (_imp->plugin) {
            if ( ( appType == AppManager::eAppTypeBackground) ||
                 ( appType == AppManager::eAppTypeGui) ||
                 ( appType == AppManager::eAppTypeInterpreter) ) {
                pluginLabel = _imp->plugin->getLabelWithoutSuffix();
            } else {
                pluginLabel = _imp->plugin->getPluginLabel();
            }
        }
        try {
            if (group) {
                group->initNodeName(isMultiInstanceChild ? _imp->multiInstanceParentName + '_' : pluginLabel.toStdString(), &name);
            } else {
                name = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly( pluginLabel.toStdString() );
            }
        } catch (...) {
        }

        setNameInternal(name.c_str(), false);
    }



}


const std::string &
Node::getScriptName() const
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );
    QMutexLocker l(&_imp->nameMutex);

    return _imp->scriptName;
}

std::string
Node::getScriptName_mt_safe() const
{
    QMutexLocker l(&_imp->nameMutex);

    return _imp->scriptName;
}

static void
prependGroupNameRecursive(const NodePtr& group,
                          std::string& name)
{
    name.insert(0, ".");
    name.insert( 0, group->getScriptName_mt_safe() );
    NodeCollectionPtr hasParentGroup = group->getGroup();
    NodeGroupPtr isGrp = std::dynamic_pointer_cast<NodeGroup>(hasParentGroup);
    if (isGrp) {
        prependGroupNameRecursive(isGrp->getNode(), name);
    }
}

std::string
Node::getFullyQualifiedNameInternal(const std::string& scriptName) const
{
    std::string ret = scriptName;
    NodePtr parent = getParentMultiInstance();

    if (parent) {
        prependGroupNameRecursive(parent, ret);
    } else {
        NodeCollectionPtr hasParentGroup = getGroup();
        NodeGroup* isGrp = dynamic_cast<NodeGroup*>( hasParentGroup.get() );
        if (isGrp) {
            NodePtr grpNode = isGrp->getNode();
            if (grpNode) {
                prependGroupNameRecursive(grpNode, ret);
            }
        }
    }

    return ret;
}

std::string
Node::getFullyQualifiedName() const
{
    return getFullyQualifiedNameInternal( getScriptName_mt_safe() );
}

void
Node::setLabel(const std::string& label)
{
    assert( QThread::currentThread() == qApp->thread() );

    {
        QMutexLocker k(&_imp->nameMutex);
        if (label == _imp->label) {
            return;
        }
        _imp->label = label;
    }
    NodeCollectionPtr collection = getGroup();
    if (collection) {
        collection->notifyNodeNameChanged( shared_from_this() );
    }
    Q_EMIT labelChanged( QString::fromUtf8( label.c_str() ) );
}

const std::string&
Node::getLabel() const
{
    assert( QThread::currentThread() == qApp->thread() );
    QMutexLocker k(&_imp->nameMutex);

    return _imp->label;
}

std::string
Node::getLabel_mt_safe() const
{
    QMutexLocker k(&_imp->nameMutex);

    return _imp->label;
}

void
Node::setScriptName_no_error_check(const std::string & name)
{
    setNameInternal(name, false);
}

static void
insertDependenciesRecursive(Node* node,
                            KnobI::ListenerDimsMap* dependencies)
{
    const KnobsVec & knobs = node->getKnobs();

    for (std::size_t i = 0; i < knobs.size(); ++i) {
        KnobI::ListenerDimsMap dimDeps;
        knobs[i]->getListeners(dimDeps);
        for (KnobI::ListenerDimsMap::iterator it = dimDeps.begin(); it != dimDeps.end(); ++it) {
            KnobI::ListenerDimsMap::iterator found = dependencies->find(it->first);
            if ( found != dependencies->end() ) {
                assert( found->second.size() == it->second.size() );
                for (std::size_t j = 0; j < found->second.size(); ++j) {
                    if (it->second[j].isExpr) {
                        found->second[j].isListening |= it->second[j].isListening;
                        found->second[j].isExpr = true;
                    }
                }
            } else {
                dependencies->insert(*it);
            }
        }
    }

    NodeGroup* isGroup = node->isEffectGroup();
    if (isGroup) {
        NodesList nodes = isGroup->getNodes();
        for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
            insertDependenciesRecursive(it->get(), dependencies);
        }
    }
}

// Appends to nodes the active nodes that hold a listener of knob that listens (an expression or a link that reads
// it), once each: not a stale entry, nor a node that the undo stack keeps. Each parameter's listeners on their own:
// a merged map would keep only one entry per listener, which may be one that doesn't listen. The nodes that are not
// part of the project (the internal nodes of a node) stay in, so that a walk over the readers of the readers goes
// through them; they have no saved keys, and the Python project load renews only nodes that have them
static void
appendNodesListening(const KnobIPtr& knob,
                     NodesList* nodes)
{
    KnobI::ListenerDimsMap listeners;
    knob->getListeners(listeners);
    for (KnobI::ListenerDimsMap::const_iterator it = listeners.begin(); it != listeners.end(); ++it) {
        const KnobIPtr listener = it->first.lock();
        const EffectInstance* holder = listener ? dynamic_cast<const EffectInstance*>( listener->getHolder() ) : NULL;
        const NodePtr node = holder ? holder->getNode() : NodePtr();
        if ( !node || !node->isActivated() ) {
            continue;
        }
        const bool listening = std::any_of( it->second.begin(), it->second.end(), [](const KnobI::ListenerDim & d) { return d.isListening; } );
        if ( listening && ( std::find(nodes->begin(), nodes->end(), node) == nodes->end() ) ) {
            nodes->push_back(node);
        }
    }
}

// The same for the parameters of node and of the nodes inside it
static void
appendNodesReadingKnobsRecursive(Node* node,
                                 NodesList* nodes)
{
    for (const KnobIPtr& knob : node->getKnobs()) {
        appendNodesListening(knob, nodes);
    }
    NodeGroup* group = node->isEffectGroup();
    if (group) {
        for (const NodePtr& child : group->getNodes()) {
            appendNodesReadingKnobsRecursive(child.get(), nodes);
        }
    }
}

NodesList
Node::getNodesReadingKnobs()
{
    NodesList nodes;
    appendNodesReadingKnobsRecursive(this, &nodes);

    return nodes;
}

NodesList
Node::getNodesReadingKnobs(const KnobsVec& knobs)
{
    NodesList nodes;
    for (const KnobIPtr& knob : knobs) {
        appendNodesListening(knob, &nodes);
    }

    return nodes;
}

// Recompiles the expressions of the knobs of node and of the nodes inside it, except those of
// the listeners that the caller recompiled.
static void
recompileExpressionsRecursive(Node* node,
                              const KnobI::ListenerDimsMap& recompiled)
{
    // a copy: the expressions run Python, which may add parameters
    KnobsVec knobs = node->getKnobs();
    // and the parameters of the shapes and strokes of a Roto node, whose expressions are compiled with its name
    if ( RotoContextPtr roto = node->getRotoContext() ) {
        const std::list<RotoDrawableItemPtr> items = roto->getAllDrawableItems(); // also those of the deactivated layers
        for (std::list<RotoDrawableItemPtr>::const_iterator it = items.begin(); it != items.end(); ++it) {
            const std::list<KnobIPtr>& itemKnobs = (*it)->getKnobs();
            knobs.insert( knobs.end(), itemKnobs.begin(), itemKnobs.end() );
        }
    }

    for (std::size_t i = 0; i < knobs.size(); ++i) {
        KnobI::ListenerDimsMap::const_iterator found = recompiled.find(knobs[i]);
        for (int d = 0; d < knobs[i]->getDimension(); ++d) {
            if ( ( found != recompiled.end() ) && ( d < static_cast<int>( found->second.size() ) ) &&
                 found->second[d].isListening && found->second[d].isExpr ) {
                continue;
            }
            std::string expr = knobs[i]->getExpression(d);
            if ( expr.empty() ) {
                continue;
            }
            try {
                knobs[i]->setExpression(d, expr, knobs[i]->isExpressionUsingRetVariable(d), false);
            } catch (const std::exception& e) {
                qDebug() << e.what();
            }
        }
    }

    NodeGroup* isGroup = node->isEffectGroup();
    if (isGroup) {
        NodesList nodes = isGroup->getNodes();
        for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
            recompileExpressionsRecursive(it->get(), recompiled);
        }
    }
}

void
Node::setNameInternal(const std::string& name,
                      bool throwErrors)
{
    std::string oldName = getScriptName_mt_safe();
    std::string fullOldName = getFullyQualifiedName();
    std::string newName = name;
    bool onlySpaces = true;

    for (std::size_t i = 0; i < name.size(); ++i) {
        if (name[i] != '_') {
            onlySpaces = false;
            break;
        }
    }
    if (onlySpaces) {
        QString err = tr("The name must at least contain a character");
        if (throwErrors) {
            throw std::runtime_error(err.toStdString());
        } else {
            LogEntry::LogEntryColor c;
            if (getColor(&c.r, &c.g, &c.b)) {
                c.colorSet = true;
            }
            appPTR->writeToErrorLog_mt_safe(QString::fromUtf8(getFullyQualifiedName().c_str()), QDateTime::currentDateTime(), err, false, c, true /*printed*/);
            std::cerr << err.toStdString() << std::endl;

            return;
        }
    }

    NodeCollectionPtr collection = getGroup();
    if (collection) {
        if (throwErrors) {
            try {
                collection->checkNodeName(this, name, false, false, &newName);
            } catch (const std::exception& e) {
                LogEntry::LogEntryColor c;
                if (getColor(&c.r, &c.g, &c.b)) {
                    c.colorSet = true;
                }
                appPTR->writeToErrorLog_mt_safe(QString::fromUtf8(getFullyQualifiedName().c_str()), QDateTime::currentDateTime(), QString::fromUtf8( e.what() ), false, c, true /*printed*/ );
                std::cerr << e.what() << std::endl;

                return;
            }
        } else {
            collection->checkNodeName(this, name, false, false, &newName);
        }
    }


    if (oldName == newName) {
        return;
    }


    if ( !newName.empty() ) {
        if ( NATRON_PYTHON_NAMESPACE::isKeyword(newName) ) {
            throw std::runtime_error(newName + " is a Python keyword");
        }
        bool isAttrDefined = false;
        std::string newPotentialQualifiedName = getApp()->getAppIDString() + "." + getFullyQualifiedNameInternal(newName);
        const PythonObjectRef obj = NATRON_PYTHON_NAMESPACE::getAttrRecursive(newPotentialQualifiedName, appPTR->getMainModule(), &isAttrDefined);
        if (isAttrDefined) {
            std::stringstream ss;
            ss << "A Python attribute with the same name (" << newPotentialQualifiedName << ") already exists.";
            if (throwErrors) {
                throw std::runtime_error( ss.str() );
            } else {
                std::string err = ss.str();
                LogEntry::LogEntryColor c;
                if (getColor(&c.r, &c.g, &c.b)) {
                    c.colorSet = true;
                }
                appPTR->writeToErrorLog_mt_safe(QString::fromUtf8(oldName.c_str()), QDateTime::currentDateTime(), QString::fromUtf8( err.c_str() ), false, c, true /*printed*/ );
                std::cerr << err << std::endl;

                return;
            }
        }
    }

    bool mustSetCacheID;
    {
        QMutexLocker l(&_imp->nameMutex);
        _imp->scriptName = newName;
        mustSetCacheID = _imp->cacheID.empty();
        ///Set the label at the same time if the label is empty
        if ( _imp->label.empty() ) {
            _imp->label = newName;
        }
    }
    if (collection) {
        collection->onNodeScriptNameChanged(this);
    }
    std::string fullySpecifiedName = getFullyQualifiedName();

    if (mustSetCacheID) {
        // Unique in the process, not only in the group: see AppManager::reserveCacheID() (#1855); and unique across
        // the projects of all sessions, with the prefix of the project: see Project::getCacheIDPrefix() (#2173)
        const AppInstancePtr app = getApp();
        const std::string baseCacheID = ( app ? app->getProject()->getCacheIDPrefix() : std::string() ) + fullySpecifiedName;
        std::string cacheID = baseCacheID;
        int i = 1;
        while ( !appPTR->reserveCacheID(cacheID) ) {
            std::stringstream ss;
            ss << baseCacheID;
            ss << i;
            cacheID = ss.str();
            ++i;
        }
        QMutexLocker l(&_imp->nameMutex);
        assert(!_imp->cacheIDReserved);
        _imp->cacheID = cacheID;
        _imp->cacheIDReserved = true;
    }

    if (collection) {
        if ( !oldName.empty() ) {
            if (fullOldName != fullySpecifiedName) {
                try {
                    setNodeVariableToPython(fullOldName, fullySpecifiedName);
                } catch (const std::exception& e) {
                    qDebug() << e.what();
                }
            }
        } else { //if (!oldName.empty()) {
            declareNodeVariableToPython(fullySpecifiedName);
        }

        if (_imp->nodeCreated) {
            ///For all knobs that have listeners, change in the expressions of listeners this knob script-name
            KnobI::ListenerDimsMap dependencies;
            insertDependenciesRecursive(this, &dependencies);
            // The expressions of this node and of the nodes inside it are compiled with their
            // fully-qualified names (thisNode, thisGroup): recompile those that are not listeners
            // (recompiled below), which read no parameter of these nodes, e.g.
            // "thisGroup.getInput(1) is None" (#1686). First, so that the listeners that read
            // them get their new values.
            recompileExpressionsRecursive(this, dependencies);
            for (KnobI::ListenerDimsMap::iterator it = dependencies.begin(); it != dependencies.end(); ++it) {
                KnobIPtr listener = it->first.lock();
                if (!listener) {
                    continue;
                }
                for (std::size_t d = 0; d < it->second.size(); ++d) {
                    if (it->second[d].isListening && it->second[d].isExpr) {
                        listener->replaceNodeNameInExpression(d, oldName, newName);
                    }
                }
            }
        }
    }

    if ( _imp->nodeCreated && !oldName.empty() ) {
        // The script name is in the hash (computeHashInternal()): a renamed node kept the hash of its old name until
        // another change, and got another one when its project was loaded, which then didn't find the images that the
        // disk cache and the viewer cache kept for it (#2004)
        computeHash();
    }

    QString qnewName = QString::fromUtf8( newName.c_str() );
    Q_EMIT scriptNameChanged(qnewName);
    Q_EMIT labelChanged(qnewName);
} // Node::setNameInternal

void
Node::setScriptName(const std::string& name)
{
    if ( refuseChangeIfDeleted() ) {
        throw std::runtime_error( tr("Node %1 was deleted").arg( QString::fromUtf8( getScriptName_mt_safe().c_str() ) ).toStdString() );
    }
    std::string newName;

    if ( getGroup() ) {
        getGroup()->checkNodeName(this, name, false, true, &newName);
    } else {
        newName = name;
    }
    if ( NATRON_PYTHON_NAMESPACE::isKeyword(newName) ) {
        throw std::runtime_error(newName + " is a Python keyword");
    }

    //We do not allow setting the script-name of output nodes because we rely on it with NatronRenderer
    if ( dynamic_cast<GroupOutput*>( _imp->effect.get() ) ) {
        throw std::runtime_error( tr("Changing the script-name of an Output node is not a valid operation.").toStdString() );

        return;
    }


    setNameInternal(newName, true);
}

NATRON_NAMESPACE_EXIT
