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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "NodeUpgrade.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include <QCoreApplication>
#include <QLocale>
#include <QStringList>
#include <QThread>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Curve.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ProjectLoadReport.h"
#include "Engine/TrackMarker.h"
#include "Engine/TrackerContext.h"

NATRON_NAMESPACE_ENTER

namespace {
QString
tr(const char* text)
{
    return QCoreApplication::translate("NodeUpgrade", text);
}

QString
toQString(const std::string& text)
{
    return QString::fromUtf8( text.c_str() );
}

// The first line of an error message (a Python error is followed by its traceback)
QString
firstLine(const std::string& text)
{
    const QStringList lines = toQString(text).split( QLatin1Char('\n') );
    for (const QString& line : lines) {
        if ( !line.trimmed().isEmpty() ) {
            return line.trimmed();
        }
    }

    return QString();
}

// The latest installed major of pluginID, -1 if none
int
latestMajor(const std::string& pluginID)
{
    const std::vector<int> majors = appPTR->getPluginMajorVersions(pluginID);

    return majors.empty() ? -1 : majors.back();
}

// Whether node is inside a PyPlug, or inside a node whose graph the user doesn't edit (the encoder of a Write node,
// the nodes of a Tracker): they are its nodes, made by it
bool
isInsideNodeOfItsOwn(const Node& node)
{
    for (NodeCollectionPtr collection = node.getGroup(); collection; ) {
        const NodeGroup* group = dynamic_cast<const NodeGroup*>( collection.get() );
        if (!group) {
            return false; // the project
        }
        const NodePtr groupNode = group->getNode();
        if ( !groupNode || groupNode->isPyPlug() || !group->isSubGraphUserVisible() ) {
            return true;
        }
        collection = groupNode->getGroup();
    }

    return false;
}

// Whether node is ancestor, or one of the nodes inside it, at any depth (the internal nodes of a Tracker)
bool
isOrIsInside(NodePtr node,
             const Node& ancestor)
{
    while (node) {
        if (node.get() == &ancestor) {
            return true;
        }
        const NodeGroup* group = dynamic_cast<const NodeGroup*>( node->getGroup().get() );
        node = group ? group->getNode() : NodePtr();
    }

    return false;
}

// A parameter of the plug-in that a project saves: not a page, a group, a separator or a button, nor a user
// parameter or a parameter of Natron's (those of the Node page, which every node has)
bool
isPluginValueKnob(const KnobIPtr& knob)
{
    return knob && knob->isDeclaredByPlugin() && !knob->isUserKnob() && knob->getIsPersistent() &&
           !dynamic_cast<const KnobPage*>( knob.get() ) && !dynamic_cast<const KnobGroup*>( knob.get() ) &&
           !dynamic_cast<const KnobSeparator*>( knob.get() ) && !dynamic_cast<const KnobButton*>( knob.get() );
}

// A double with all its digits, to compare values: the shortest text that reads back as the same double ("0.1")
QString
exactNumber(double value)
{
    return QString::number(value, 'g', QLocale::FloatingPointShortest);
}

// A curve of a parametric knob for the user: its number of points (exact: its points with all their digits, to compare
// curves)
QString
curveForUser(const CurvePtr& curve,
             bool exact)
{
    const KeyFrameSet keys = curve ? curve->getKeyFrames_mt_safe() : KeyFrameSet();
    if (!exact) {
        return tr("a curve of %1 points").arg( static_cast<int>( keys.size() ) );
    }
    QStringList points;
    for (const KeyFrame& key : keys) {
        points.push_back( QString::fromUtf8("%1 %2 %3 %4 %5").arg( exactNumber( key.getTime() ), exactNumber( key.getValue() ),
                                                                   exactNumber( key.getLeftDerivative() ), exactNumber( key.getRightDerivative() ),
                                                                   QString::number( static_cast<int>( key.getInterpolation() ) ) ) );
    }

    return QString::fromUtf8("curve[") + points.join( QString::fromUtf8("; ") ) + QLatin1Char(']');
}

// The defaults of knob for the user: "1", "(0, 0)", the ID of the option of a menu (exact: a double with all its
// digits, to compare values)
QString
defaultsForUser(const KnobI& knob,
                bool exact = false)
{
    QStringList values;
    for (int d = 0; d < knob.getDimension(); ++d) {
        if ( const KnobParametric * parametric = dynamic_cast<const KnobParametric * >(&knob) ) {
            values.push_back( curveForUser(parametric->getDefaultParametricCurve(d), exact) );
        } else if ( const KnobChoice * choice = dynamic_cast<const KnobChoice * >(&knob) ) {
            const int index = choice->getDefaultValue(d);
            const std::vector<ChoiceOption> options = choice->getEntries_mt_safe();
            values.push_back( ( (index >= 0) && ( index < static_cast<int>( options.size() ) ) ) ? toQString(options[index].id) : QString::number(index) );
        } else if ( const Knob<double>* isDouble = dynamic_cast<const Knob<double>*>(&knob) ) {
            values.push_back( exact ? exactNumber( isDouble->getDefaultValue(d) ) : QString::number( isDouble->getDefaultValue(d) ) );
        } else if ( const Knob<int>* isInt = dynamic_cast<const Knob<int>*>(&knob) ) {
            values.push_back( QString::number( isInt->getDefaultValue(d) ) );
        } else if ( const Knob<bool>* isBool = dynamic_cast<const Knob<bool>*>(&knob) ) {
            values.push_back( isBool->getDefaultValue(d) ? QString::fromUtf8("on") : QString::fromUtf8("off") );
        } else if ( const Knob<std::string>* isString = dynamic_cast<const Knob<std::string>*>(&knob) ) {
            values.push_back( QLatin1Char('"') + toQString( isString->getDefaultValue(d) ) + QLatin1Char('"') );
        }
    }

    return (values.size() == 1) ? values.front() : QLatin1Char('(') + values.join( QString::fromUtf8(", ") ) + QLatin1Char(')');
}

// Adds to report->defaultsChanged the line of the parameter name when its old and new states differ with all their
// digits (exact, a curve by its points): shown as the user sees them (shown), or with all their digits when they look
// the same (two values that differ past the sixth digit, two curves of as many points). Returns whether they differ.
bool
addDefaultChanged(const std::string& name,
                  const QString& oldExact,
                  const QString& newExact,
                  QString oldShown,
                  QString newShown,
                  NodeUpgradeResult* report)
{
    if (oldExact == newExact) {
        return false;
    }
    if (oldShown == newShown) {
        oldShown = oldExact;
        newShown = newExact;
    }
    report->defaultsChanged.push_back( name + " (" +
                                       tr("%1 in version %2, %3 in version %4").arg(oldShown).arg(report->oldMajor)
                                       .arg(newShown).arg(report->newMajor).toStdString() + ')' );

    return true;
}

// Whether knob is a menu with no options yet, one that its plug-in fills from its inputs (the layers of Shuffle): it
// gets them once the node is connected, and keeps an option ID that it lacks until then (KnobChoice's missing option)
bool
isMenuWithoutOptions(const KnobI& knob)
{
    const KnobChoice* menu = dynamic_cast<const KnobChoice*>(&knob);

    return menu && (menu->getNumEntries() == 0);
}

// The option ID of the default of oldKnob, a menu, when newKnob, a menu with options, has no such option
// (KnobChoice::matchOption_mt_safe()); empty otherwise
std::string
defaultOptionNotIn(const KnobI& oldKnob,
                   const KnobI& newKnob)
{
    const KnobChoice* oldMenu = dynamic_cast<const KnobChoice*>(&oldKnob);
    const KnobChoice* newMenu = dynamic_cast<const KnobChoice*>(&newKnob);
    if ( !oldMenu || !newMenu || isMenuWithoutOptions(*newMenu) ) {
        return std::string();
    }
    const int index = oldMenu->getDefaultValue(0);
    const std::vector<ChoiceOption> options = oldMenu->getEntries_mt_safe();
    if ( (index < 0) || ( index >= static_cast<int>( options.size() ) ) || (newMenu->matchOption_mt_safe(options[index].id) >= 0) ) {
        return std::string();
    }

    return options[index].id;
}

// The knobs of node that other nodes may link to or read in expressions, by their path: the knobs of the node (their
// names), and those of the tracks of a Tracker ("track.knob")
std::vector<std::pair<std::string, KnobIPtr> >
linkableKnobs(const Node& node)
{
    std::vector<std::pair<std::string, KnobIPtr> > knobs;
    for (const KnobIPtr& knob : node.getKnobs()) {
        knobs.push_back( std::make_pair(knob->getName(), knob) );
    }
    if ( const TrackerContextPtr tracker = node.getTrackerContext() ) {
        std::vector<TrackMarkerPtr> markers;
        tracker->getAllMarkers(&markers);
        for (const TrackMarkerPtr& marker : markers) {
            for (const KnobIPtr& knob : marker->getKnobs()) {
                knobs.push_back( std::make_pair(marker->getScriptName_mt_safe() + '.' + knob->getName(), knob) );
            }
        }
    }

    return knobs;
}

KnobIPtr
findLinkableKnob(const Node& node,
                 const std::string& path)
{
    for (const std::pair<std::string, KnobIPtr>& knob : linkableKnobs(node) ) {
        if (knob.first == path) {
            return knob.second;
        }
    }

    return KnobIPtr();
}

// The node that knob belongs to: its effect's node, or the Tracker of a track
NodePtr
ownerNode(const KnobI& knob)
{
    const KnobHolder* holder = knob.getHolder();
    if ( const EffectInstance * effect = dynamic_cast<const EffectInstance * >(holder) ) {
        return effect->getNode();
    }
    if ( const TrackMarker * marker = dynamic_cast<const TrackMarker * >(holder) ) {
        const TrackerContextPtr context = marker->getContext();

        return context ? context->getNode() : NodePtr();
    }

    return NodePtr();
}

// The fully qualified name of the knob for the user: its node's, its track's and its name
std::string
knobForUser(const KnobI& knob)
{
    const NodePtr node = ownerNode(knob);
    std::string name = node ? node->getFullyQualifiedName() + '.' : std::string();
    if ( const TrackMarker * marker = dynamic_cast<const TrackMarker * >( knob.getHolder() ) ) {
        name += marker->getScriptName_mt_safe() + '.';
    }

    return name + knob.getName();
}

// A link or an expression of a knob of another node that reads a knob of the old node, path
struct Dependent
{
    KnobIWPtr listener;
    std::string path; // of the knob of the old node
    int dimension = -1; // of the listener; -1: an alias (the whole knob)
    int masterDimension = -1; // of a link
    std::string expression; // empty for a link
    bool hasRetVariable = false;
    bool isOfClone = false; // a link of a clone of the old node
};

// The links and expressions of the knobs of the other nodes that read a knob of oldNode: not those of oldNode, of
// newNode, or of the nodes inside them (the internal nodes of a Tracker, whose knobs are aliases of its own), which
// each node keeps; the new node restores its own from the serialization of the old one
std::vector<Dependent>
dependentsOf(const Node& oldNode,
             const Node& newNode)
{
    std::vector<Dependent> dependents;
    for (const std::pair<std::string, KnobIPtr>& knob : linkableKnobs(oldNode) ) {
        KnobI::ListenerDimsMap listeners;
        knob.second->getListeners(listeners);
        for (KnobI::ListenerDimsMap::const_iterator it = listeners.begin(); it != listeners.end(); ++it) {
            const KnobIPtr listener = it->first.lock();
            if (!listener) {
                continue;
            }
            const NodePtr owner = ownerNode(*listener);
            if ( owner && ( isOrIsInside(owner, oldNode) || isOrIsInside(owner, newNode) ) ) {
                continue;
            }
            const bool isOfClone = owner && (owner->getMasterNode().get() == &oldNode);
            if (listener->getAliasMaster() == knob.second) {
                Dependent alias;
                alias.listener = listener;
                alias.path = knob.first;
                alias.isOfClone = isOfClone;
                dependents.push_back(alias);
                continue;
            }
            for (int d = 0; d < listener->getDimension(); ++d) {
                const std::pair<int, KnobIPtr> master = listener->getMaster(d);
                if (master.second == knob.second) {
                    Dependent link;
                    link.listener = listener;
                    link.path = knob.first;
                    link.dimension = d;
                    link.masterDimension = master.first;
                    link.isOfClone = isOfClone;
                    dependents.push_back(link);
                } else if ( ( d < static_cast<int>( it->second.size() ) ) && it->second[d].isExpr && it->second[d].isListening &&
                            !listener->getExpression(d).empty() ) {
                    Dependent expression;
                    expression.listener = listener;
                    expression.path = knob.first;
                    expression.dimension = d;
                    expression.expression = listener->getExpression(d);
                    expression.hasRetVariable = listener->isExpressionUsingRetVariable(d);
                    dependents.push_back(expression);
                }
            }
        }
    }

    return dependents;
}

// Removes the links of dependents (they would keep the old knobs, which a node keeps when it is deleted, e.g. those of
// the Group of the old node); the expressions are compiled again once the new node has the name of the old one
void
unlinkDependents(const std::vector<Dependent>& dependents,
                 const Node& oldNode)
{
    for (const Dependent& dependent : dependents) {
        const KnobIPtr listener = dependent.listener.lock();
        if ( !listener || !dependent.expression.empty() ) {
            continue;
        }
        if (dependent.dimension < 0) {
            listener->setKnobAsAliasOfThis(findLinkableKnob(oldNode, dependent.path), false);
        } else {
            listener->unSlave(dependent.dimension, true);
        }
    }
}

// Links the dependents to the knobs of newNode, and compiles their expressions again (they name the node, which has
// the name of the old one): those that fail are listed in report
void
relinkDependents(const std::vector<Dependent>& dependents,
                 const Node& newNode,
                 NodeUpgradeResult* report)
{
    // an expression of several dimensions that reads several knobs is recompiled once per dimension
    std::set<std::pair<KnobI*, int> > recompiled;
    for (const Dependent& dependent : dependents) {
        const KnobIPtr listener = dependent.listener.lock();
        if (!listener) {
            continue;
        }
        const KnobIPtr knob = findLinkableKnob(newNode, dependent.path);
        if ( !dependent.expression.empty() ) {
            if ( !recompiled.insert( std::make_pair(listener.get(), dependent.dimension) ).second ) {
                continue;
            }
            try {
                listener->setExpression(dependent.dimension, dependent.expression, dependent.hasRetVariable, false);
            } catch (const std::exception&) {
                // (failIfInvalid is false: an invalid expression is kept, and reported below)
            }
            std::string error;
            if ( !listener->isExpressionValid(dependent.dimension, &error) ) {
                const QString why = knob ? tr("its expression is invalid: %1").arg( firstLine(error) )
                                    : tr("its expression reads %1, which version %2 doesn't have").arg( toQString( newNode.getFullyQualifiedName() + '.' + dependent.path ) )
                                    .arg(report->newMajor);
                report->linksNotRestored.push_back( knobForUser(*listener) + ": " + why.toStdString() );
            }
            continue;
        }
        bool linked = false;
        if (knob) {
            if (dependent.dimension < 0) {
                linked = listener->setKnobAsAliasOfThis(knob, true);
            } else if ( ( knob->typeName() == listener->typeName() ) && ( dependent.masterDimension < knob->getDimension() ) ) {
                linked = listener->slaveTo(dependent.dimension, knob, dependent.masterDimension);
            }
        }
        if (!linked) {
            report->linksNotRestored.push_back( knobForUser(*listener) + ": " +
                                                ( knob ? tr("its link to %1 doesn't match it in version %2") : tr("its link to %1, which version %2 doesn't have") )
                                                .arg( toQString( newNode.getFullyQualifiedName() + '.' + dependent.path ) ).arg(report->newMajor).toStdString() );
        }
    }
}

// An upgrade that can be undone (NodeUpgradeUndo): the old node, kept out of the graph, the new one, and, for the
// node out of the graph, the links and expressions of the other nodes that read it when it left (swapNodes())
struct Replacement
{
    NodeWPtr oldNode;
    NodeWPtr newNode;
    std::vector<Dependent> oldDependents; // those of the old node, when the upgrade or the last redo took it out
    std::vector<Dependent> newDependents; // those of the new node, when the last undo took it out
    bool newInGraph = true; // which of the two nodes this record put in the graph last
    bool isUpgrade = true; // else the new node is of another plug-in (replaceNode())
    std::vector<std::pair<NodeWPtr, int> > refusedReaders; // the inputs that read the old node and refuse the new one
};

// dependents without the links of the clones of the node that they read, when it leaves the graph for a node of
// another plug-in: Node::deactivate() makes the clones independent, as when the node is deleted, and their links would
// tie some of their parameters to the other node. Node::activate() makes them clones again, and swapNodes() gives them
// their links back.
std::vector<Dependent>
withoutClones(std::vector<Dependent> dependents)
{
    dependents.erase( std::remove_if( dependents.begin(), dependents.end(), [](const Dependent& dependent) {
        return dependent.isOfClone;
    } ), dependents.end() );

    return dependents;
}

// Takes the old node out of the graph once the new node has its place (its outputs, and the links of the other nodes,
// unlinkDependents()): destroyed, or, with replaced (an upgrade that can be undone), deactivated as a deleted node is
// for its undo, and recorded. Its name is free either way, also if its destruction waits for its renders
// (Node::destroyNode()), and its Python variable is gone: the new node gets both.
void
retireOldNode(const NodePtr& oldNode,
              const NodePtr& newNode,
              const std::vector<Dependent>& dependents,
              bool isUpgrade,
              std::vector<Replacement>* replaced)
{
    if (!replaced) {
        oldNode->destroyNode(false, false);

        return;
    }
    // its own links are left as they are, for an undo
    oldNode->deactivate(NodesList(), true, false, true, false, false);
    Replacement replacement;
    replacement.oldNode = oldNode;
    replacement.newNode = newNode;
    replacement.oldDependents = dependents;
    replacement.isUpgrade = isUpgrade;
    replaced->push_back(replacement);
}

// Whether dependents has a link or an expression of the knob and dimension (an alias: -1) that dependent sets
bool
setsTheSameDimension(const std::vector<Dependent>& dependents,
                     const Dependent& dependent)
{
    const KnobIPtr listener = dependent.listener.lock();
    for (const Dependent& other : dependents) {
        if ( (other.dimension == dependent.dimension) && (other.listener.lock() == listener) ) {
            return true;
        }
    }

    return false;
}

// Whether the knob of dependent is still as the swap that recorded it left it: not linked, nor given another
// expression, since (a link or an expression that the user made or changed meanwhile wins). For a link, the tests of
// Node::activate(), which gives back the links that deleting a node removed: an alias needs a knob with no alias, no
// link and no expression in any dimension, a link a dimension with none, and no alias.
bool
isUnchangedSince(const Dependent& dependent)
{
    const KnobIPtr listener = dependent.listener.lock();
    if (!listener) {
        return false;
    }
    if ( !dependent.expression.empty() ) {
        return listener->getExpression(dependent.dimension) == dependent.expression;
    }
    if ( listener->getAliasMaster() ) {
        return false;
    }
    if (dependent.dimension < 0) {
        for (int d = 0; d < listener->getDimension(); ++d) {
            if ( listener->getMaster(d).second || !listener->getExpression(d).empty() ) {
                return false;
            }
        }

        return true;
    }

    return !listener->getMaster(dependent.dimension).second && listener->getExpression(dependent.dimension).empty();
}

// Whether the link of dependent (an alias or a link, not an expression) could move to a knob of node, as
// relinkDependents() links it: then a swap to node moved it, and it is among the dependents of node unless the user
// removed it since
bool
canLinkTo(const Dependent& dependent,
          const Node& node)
{
    const KnobIPtr listener = dependent.listener.lock();
    const KnobIPtr knob = findLinkableKnob(node, dependent.path);
    if ( !listener || !knob || (knob->typeName() != listener->typeName()) ) {
        return false;
    }

    return (dependent.dimension < 0) ? (knob->getDimension() == listener->getDimension()) : (dependent.masterDimension < knob->getDimension());
}

// Connects to node the inputs readers of other nodes. A node without multi-resolution refuses an input of another size than
// its other inputs, which may be among readers, or read one of them: the inputs refused are disconnected, then connected
// once the others have moved. Returns those that are refused again: they stay disconnected.
std::vector<std::pair<NodePtr, int> >
connectReaders(const std::vector<std::pair<NodePtr, int> >& readers,
               const NodePtr& node)
{
    std::vector<std::pair<NodePtr, int> > refused;
    for (const std::pair<NodePtr, int>& reader : readers) {
        if ( !reader.first->replaceInput(node, reader.second) ) {
            refused.push_back(reader);
        }
    }
    for (const std::pair<NodePtr, int>& reader : refused) {
        ignore_result( reader.first->disconnectInput(reader.second) );
    }
    if ( !refused.empty() ) {
        // (their hashes wait for the end of the tree creation, and the size of an input is cached under its hash)
        for (const std::pair<NodePtr, int>& reader : readers) {
            reader.first->computeHash();
        }
    }
    refused.erase( std::remove_if( refused.begin(), refused.end(), [&node](const std::pair<NodePtr, int>& reader) {
        return reader.first->replaceInput(node, reader.second);
    } ), refused.end() );

    return refused;
}

// The undo and the redo of an upgrade: to, out of the graph, takes the place of from, which leaves the graph as a node
// deleted for undo does: to gets the outputs of from, keeps the inputs that it had when it left the graph (those of
// from, as the upgrade gave them), and the dependents, the links and expressions of the other nodes that read from
// now (those made or edited since the last swap included, not those removed), read to. So do those of toDependents,
// recorded when to left the graph, that could not move to from (the links to the knobs that from doesn't have, and,
// unless it is an upgrade, those of the clones of to) and that nothing has replaced since. fromDependents gets those of
// from, for the swap back. Both nodes of an upgrade have the same script name, which only the node in the graph holds.
// Those of a replacement (replaceNode()) have two names: the expressions that name from become invalid, and those of
// toDependents, which name to, are compiled again.
void
swapNodes(const NodePtr& from,
          const NodePtr& to,
          bool isUpgrade,
          const std::vector<Dependent>& toDependents,
          std::vector<Dependent>* fromDependents)
{
    std::vector<Dependent> current = dependentsOf(*from, *to);
    std::vector<Dependent> dependents = isUpgrade ? current : withoutClones(current);
    for (const Dependent& dependent : toDependents) {
        // (an expression names the node: one that reads a knob of from is among the current ones, unless it changed)
        const bool couldMove = dependent.expression.empty() && (isUpgrade || !dependent.isOfClone) && canLinkTo(dependent, *from);
        if ( !setsTheSameDimension(current, dependent) && !couldMove && isUnchangedSince(dependent) ) {
            dependents.push_back(dependent);
        }
    }
    unlinkDependents(current, *from);
    const std::vector<std::pair<NodePtr, int> > outputs = from->getGuiOutputLinks();
    // (in this order: the Python variable of their name is that of from until it leaves the graph)
    // The outputs stay connected to from until restoreInput() moves each of them in one change: disconnected, then
    // connected, one that the user connected during a render would no longer be told of it as of the user's connection.
    from->deactivate(NodesList(), false, false, true, false, false);
    to->activate(NodesList(), false, false);
    for (const std::pair<NodePtr, int>& output : outputs) {
        if ( !output.first->restoreInput(to, output.second) ) {
            ignore_result( output.first->disconnectInput(output.second) ); // not left connected to from
        }
    }
    // (restoreInput() doesn't: those that read a node through the inputs of the readers may be valid again)
    to->getApp()->recheckInvalidExpressions();
    // (what can't be restored, the upgrade reported)
    NodeUpgradeResult ignored;
    relinkDependents(dependents, *to, &ignored);
    *fromDependents = std::move(current);
}

// A link or a valid expression of a knob of the old node itself (path), which the new node restores from the
// serialization of the old one
struct OwnLink
{
    std::string path;
    std::string typeName; // of the knob
    int dimensions = 0; // of the knob
    int dimension = -1; // -1: an alias (the whole knob)
    std::string master; // the knob it is linked to, for the user; empty for an expression
};

std::vector<OwnLink>
ownLinksOf(const Node& node)
{
    std::vector<OwnLink> links;
    for (const std::pair<std::string, KnobIPtr>& knob : linkableKnobs(node) ) {
        OwnLink link;
        link.path = knob.first;
        link.typeName = knob.second->typeName();
        link.dimensions = knob.second->getDimension();
        if ( const KnobIPtr alias = knob.second->getAliasMaster() ) {
            link.master = knobForUser(*alias);
            links.push_back(link);
            continue;
        }
        for (int d = 0; d < link.dimensions; ++d) {
            link.dimension = d;
            const KnobIPtr master = knob.second->getMaster(d).second;
            link.master = master ? knobForUser(*master) : std::string();
            if ( master || ( !knob.second->getExpression(d).empty() && knob.second->isExpressionValid(d, 0) ) ) {
                links.push_back(link);
            }
        }
    }

    return links;
}

// The links and expressions of links (those of the old node) that newNode doesn't have, or has invalid, in report:
// those of the parameters that both versions declare alike, or whose values were converted to another type
// (converted, by name: their links to a number of another type are restored, a number reading a number); the others
// are not carried over, and reported so
void
checkOwnLinks(const std::vector<OwnLink>& links,
              const Node& newNode,
              const std::set<std::string>& converted,
              NodeUpgradeResult* report)
{
    for (const OwnLink& link : links) {
        const KnobIPtr knob = findLinkableKnob(newNode, link.path);
        if ( !knob || ( (knob->typeName() != link.typeName) && !converted.count(link.path) ) || (knob->getDimension() != link.dimensions) ) {
            continue;
        }
        QString why;
        if ( !link.master.empty() ) {
            if ( !( (link.dimension < 0) ? knob->getAliasMaster() : knob->getMaster(link.dimension).second ) ) {
                why = tr("its link to %1 isn't restored").arg( toQString(link.master) );
            }
        } else {
            std::string error;
            if ( knob->getExpression(link.dimension).empty() ) {
                why = tr("its expression isn't restored");
            } else if ( !knob->isExpressionValid(link.dimension, &error) ) {
                why = tr("its expression is invalid: %1").arg( firstLine(error) );
            }
        }
        if ( !why.isEmpty() ) {
            report->linksNotRestored.push_back( knobForUser(*knob) + ": " + why.toStdString() );
        }
    }
}

// Why node, of its project, can't be upgraded as a node to report->newMajor (empty if it can)
QString
whyNotUpgradable(const Node& node,
                 const NodeUpgradeResult& report)
{
    if ( !node.isPartOfProject() || !node.isActivated() ) {
        return tr("it is not one of the nodes of the project");
    }
    if ( isInsideNodeOfItsOwn(node) ) {
        return tr("it is one of the nodes of a PyPlug or of another node, which made it");
    }
    if ( embeddedReaderOrWriter(node) ) {
        return (node.getPluginID() == PLUGINID_NATRON_WRITE) ?
               tr("choose its encoder again in its Encoder menu to get version %1").arg(report.newMajor) :
               tr("choose its decoder again in its Decoder menu to get version %1").arg(report.newMajor);
    }
    if ( node.isMultiInstance() || node.getParentMultiInstance() ) {
        return tr("it is a track of a Tracker of Natron 2.0");
    }
    const AppInstancePtr app = node.getApp();
    if ( app && (app->getUndoGroupDepth() > 0) ) {
        return tr("an undo group is open, and the upgrade can't be undone");
    }

    return QString();
}

NodePtr
createNode(const NodePtr& node,
           int major,
           const NodeSerializationPtr& serialization,
           bool outOfProject)
{
    CreateNodeArgs args( node->getPluginID(), node->getGroup() );
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, major, 0);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    if (serialization) {
        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
    }
    if (outOfProject) {
        args.setProperty<bool>(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<bool>(kCreateNodeArgsPropNoNodeGUI, true);
    }

    return node->getApp()->createNode(args);
}

// The node of the new version that upgrade() makes out of the project, for its parameters and their defaults:
// destroyed by destroy(), or when it goes, on any path
class ProbeNode
{
public:
    explicit ProbeNode(const NodePtr& node)
        : _node(node)
    {
    }

    ~ProbeNode()
    {
        try {
            destroy();
        } catch (const std::exception&) {
        }
    }

    ProbeNode(const ProbeNode&) = delete;
    ProbeNode& operator=(const ProbeNode&) = delete;

    const NodePtr& get() const
    {
        return _node;
    }

    void destroy()
    {
        if (_node) {
            const NodePtr node = _node;
            _node.reset();
            node->destroyNode(true, false);
        }
    }

private:
    NodePtr _node;
};

// What a parameter holds, for the conversions of values between types (convertedKnob())
enum class ValueKind
{
    eNone, eNumber, eBool, eMenu
};

ValueKind
valueKindOf(const KnobI& knob)
{
    if ( dynamic_cast<const KnobParametric * >(&knob) || dynamic_cast<const KnobButton * >(&knob) ||
         dynamic_cast<const KnobSeparator * >(&knob) || dynamic_cast<const KnobGroup * >(&knob) || dynamic_cast<const KnobPage * >(&knob) ) {
        return ValueKind::eNone;
    }
    if ( dynamic_cast<const KnobChoice * >(&knob) ) {
        return ValueKind::eMenu;
    }
    if ( dynamic_cast<const Knob<bool>*>(&knob) ) {
        return ValueKind::eBool;
    }
    if ( dynamic_cast<const Knob<int>*>(&knob) || dynamic_cast<const Knob<double>*>(&knob) ) {
        return ValueKind::eNumber;
    }

    return ValueKind::eNone;
}

// The value (default) of dimension d of knob, of a ValueKind other than eNone, as a number: a checkbox is 0 or 1, a
// menu the index of its option
double
numberOf(KnobI& knob,
         int d,
         bool isDefault)
{
    if ( Knob<double>* isDouble = dynamic_cast<Knob<double>*>(&knob) ) {
        return isDefault ? isDouble->getDefaultValue(d) : isDouble->getValue(d);
    }
    if ( Knob<int>* isInt = dynamic_cast<Knob<int>*>(&knob) ) {
        return isDefault ? isInt->getDefaultValue(d) : isInt->getValue(d);
    }
    if ( Knob<bool>* isBool = dynamic_cast<Knob<bool>*>(&knob) ) {
        return ( isDefault ? isBool->getDefaultValue(d) : isBool->getValue(d) ) ? 1. : 0.;
    }

    return 0.;
}

// Whether value, of a knob converted to kind to, whose values are integers if isInteger, converts: a NaN or an infinity
// has no integer (its static_cast<int> would be undefined). The values read from a knob are clamped to its range
// (Knob::clampToMinMax() makes a NaN its maximum) and its keyframes are finite (Curve rejects the others): a guard
bool
converts(double value,
         ValueKind to,
         bool isInteger)
{
    return ( (to != ValueKind::eMenu) && !isInteger ) || std::isfinite(value);
}

// value converted for a knob of kind to, whose values are integers if isInteger: rounded (*rounded set) for an integer,
// a menu of two options from a checkbox (off is the first option) and a checkbox from such a menu. A value that doesn't
// convert (converts()) is returned as it is.
double
convertedNumber(double value,
                ValueKind to,
                bool isInteger,
                bool* rounded)
{
    if (to == ValueKind::eBool) {
        return (value != 0.) ? 1. : 0.;
    }
    if ( !converts(value, to, isInteger) ) {
        return value;
    }
    if ( (to == ValueKind::eMenu) || isInteger ) {
        const double integer = std::round( std::max( std::min( value, static_cast<double>( std::numeric_limits<int>::max() ) ),
                                                     static_cast<double>( std::numeric_limits<int>::min() ) ) );
        if (integer != value) {
            *rounded = true;
        }

        return integer;
    }

    return value;
}

// The serialization of newKnob, a knob of a node of the new version that has another type than oldKnob, of the old
// node, with the values and animation of oldKnob converted to its type, and its expressions and links, which are
// restored by their text and by the names of the knobs that they read (NodeUpgradeResult::paramsConverted); null if
// they can't be converted, with why. *rounded: a value was rounded to an integer.
KnobSerializationPtr
convertedKnob(const KnobIPtr& oldKnob,
              const KnobIPtr& newKnob,
              QString* why,
              bool* rounded)
{
    *rounded = false;
    const ValueKind from = valueKindOf(*oldKnob);
    const ValueKind to = valueKindOf(*newKnob);
    const KnobChoice* oldMenu = dynamic_cast<const KnobChoice*>( oldKnob.get() );
    const KnobChoice* newMenu = dynamic_cast<const KnobChoice*>( newKnob.get() );
    const bool numbers = (from == ValueKind::eNumber) && (to == ValueKind::eNumber);
    // (a menu of two options is a checkbox, its first option off)
    const bool checkboxAndMenu = ( (from == ValueKind::eBool) && newMenu && (newMenu->getNumEntries() == 2) ) ||
                                 ( oldMenu && (oldMenu->getNumEntries() == 2) && (to == ValueKind::eBool) );
    if (!numbers && !checkboxAndMenu) {
        *why = tr("its values can't be converted");

        return KnobSerializationPtr();
    }
    for (int d = 0; d < oldKnob->getDimension(); ++d) {
        if ( !numbers && oldKnob->isAnimated(d) ) {
            *why = tr("its animation can't be converted");

            return KnobSerializationPtr();
        }
    }
    const KnobSerializationPtr converted = makeDetachedKnobSerialization(newKnob);
    const KnobIPtr target = converted ? converted->getKnob() : KnobIPtr();
    if (!target) {
        *why = tr("its values can't be converted");

        return KnobSerializationPtr();
    }
    const bool isInteger = dynamic_cast<const Knob<int>*>( target.get() ) != nullptr;
    for (int d = 0; d < oldKnob->getDimension(); ++d) {
        if ( oldKnob->isAnimated(d) ) {
            const CurvePtr fromCurve = oldKnob->getCurve(ViewIdx(0), d);
            const CurvePtr toCurve = target->getCurve(ViewIdx(0), d);
            if (!fromCurve || !toCurve) {
                *why = tr("its animation can't be converted");

                return KnobSerializationPtr();
            }
            const KeyFrameSet keyframes = fromCurve->getKeyFrames_mt_safe();
            for (const KeyFrame& key : keyframes) {
                if ( !converts(key.getValue(), to, isInteger) ) {
                    *why = tr("a value is not a finite number");

                    return KnobSerializationPtr();
                }
            }
            toCurve->clearKeyFrames();
            for (const KeyFrame& key : keyframes) {
                ignore_result( toCurve->addKeyFrame( KeyFrame( key.getTime(), convertedNumber(key.getValue(), to, isInteger, rounded),
                                                               key.getLeftDerivative(), key.getRightDerivative(), key.getInterpolation() ) ) );
            }
            continue;
        }
        const double oldValue = numberOf(*oldKnob, d, false);
        if ( !converts(oldValue, to, isInteger) ) {
            *why = tr("a value is not a finite number");

            return KnobSerializationPtr();
        }
        const double value = convertedNumber(oldValue, to, isInteger, rounded);
        if ( KnobChoice * menu = dynamic_cast<KnobChoice * >( target.get() ) ) {
            menu->setValue(static_cast<int>(value), ViewSpec::all(), d);
            const std::vector<ChoiceOption> options = newMenu->getEntries_mt_safe();
            if ( (d == 0) && (value >= 0.) && ( static_cast<std::size_t>(value) < options.size() ) ) {
                converted->setChoiceOptionID(options[static_cast<std::size_t>(value)].id);
            }
        } else if ( Knob<double>* isDouble = dynamic_cast<Knob<double>*>( target.get() ) ) {
            isDouble->setValue(value, ViewSpec::all(), d);
        } else if ( Knob<int>* isInt = dynamic_cast<Knob<int>*>( target.get() ) ) {
            isInt->setValue(static_cast<int>(value), ViewSpec::all(), d);
        } else if ( Knob<bool>* isBool = dynamic_cast<Knob<bool>*>( target.get() ) ) {
            isBool->setValue(value != 0., ViewSpec::all(), d);
        }
    }
    converted->setLinksAndExpressionsFrom(oldKnob);

    return converted;
} // convertedKnob

// Compares the parameters of the old node with those of a node of the new version (probe): fills the lists of report,
// removes from serialization (that of the old node) the parameters that the new version declares with another type
// or other dimensions, adds to it those that the old node had at a default that the new version changed (from
// withDefaults, the serialization of the old node with its knobs at their defaults), so that the new node gets the
// old node's values, replaces those whose values are converted to another type (convertedNames), and returns the
// knobs of probe, by name, whose defaults the new node keeps
std::map<std::string, KnobIPtr>
compareParams(const Node& oldNode,
              const Node& probe,
              const NodeSerialization& withDefaults,
              NodeSerialization* serialization,
              std::set<std::string>* convertedNames,
              NodeUpgradeResult* report)
{
    std::map<std::string, KnobIPtr> newKnobs;
    for (const KnobIPtr& knob : probe.getKnobs()) {
        newKnobs[knob->getName()] = knob;
    }
    std::set<std::string> oldNames;
    for (const KnobIPtr& knob : oldNode.getKnobs()) {
        oldNames.insert( knob->getName() );
        const std::map<std::string, KnobIPtr>::const_iterator found = newKnobs.find( knob->getName() );
        const KnobIPtr newKnob = ( found == newKnobs.end() ) ? KnobIPtr() : found->second;
        const bool atDefault = !serialization->hasKnob( knob->getName() );
        QString why;
        if (!newKnob) {
            if ( isPluginValueKnob(knob) ) {
                why = tr("not in version %1").arg(report->newMajor);
            } else if ( !knob->isUserKnob() ) {
                // a parameter that Natron made for the old version, such as the channels of an input it lacks
                serialization->removeKnobValues( knob->getName() );
            }
        } else if ( (newKnob->typeName() != knob->typeName() ) && (newKnob->getDimension() == knob->getDimension()) &&
                    isPluginValueKnob(knob) && isPluginValueKnob(newKnob) ) {
            // converted to the new type (NodeUpgradeResult::paramsConverted)
            const QString types = tr("%1 in version %2, %3 in version %4")
                                  .arg( toQString( knob->typeName() ) ).arg(report->oldMajor)
                                  .arg( toQString( newKnob->typeName() ) ).arg(report->newMajor);
            QString notConverted;
            bool rounded = false;
            const KnobSerializationPtr converted = convertedKnob(knob, newKnob, &notConverted, &rounded);
            if (!converted) {
                why = tr("type %1 in version %2, %3 in version %4: %5")
                      .arg( toQString( knob->typeName() ) ).arg(report->oldMajor)
                      .arg( toQString( newKnob->typeName() ) ).arg(report->newMajor).arg(notConverted);
            } else {
                serialization->removeKnobValues( knob->getName() );
                bool sameDefaults = true;
                for (int d = 0; d < knob->getDimension(); ++d) {
                    bool ignored = false;
                    sameDefaults = sameDefaults &&
                                   ( convertedNumber(numberOf(*knob, d, true), valueKindOf(*newKnob), dynamic_cast<const Knob<int>*>( newKnob.get() ) != nullptr, &ignored) ==
                                     numberOf(*newKnob, d, true) );
                }
                if (!atDefault) {
                    serialization->addKnobValues(converted);
                    convertedNames->insert( knob->getName() );
                    report->paramsConverted.push_back( knob->getName() + " (" + types.toStdString() + ( rounded ? tr(", rounded") : QString() ).toStdString() + ')' );
                } else if (!sameDefaults) {
                    // at a default that changed, as below
                    serialization->addKnobValues(converted);
                    convertedNames->insert( knob->getName() );
                    report->defaultsChanged.push_back( knob->getName() + " (" +
                                                       tr("%1 in version %2, %3 in version %4").arg( defaultsForUser(*knob) ).arg(report->oldMajor)
                                                       .arg( defaultsForUser(*newKnob) ).arg(report->newMajor).toStdString() + ')' );
                }

                continue;
            }
        } else if ( newKnob->typeName() != knob->typeName() ) {
            why = tr("type %1 in version %2, %3 in version %4")
                  .arg( toQString( knob->typeName() ) ).arg(report->oldMajor)
                  .arg( toQString( newKnob->typeName() ) ).arg(report->newMajor);
        } else if ( newKnob->getDimension() != knob->getDimension() ) {
            why = tr("%1 in version %2, %3 dimensions in version %4")
                  .arg( knob->getDimension() ).arg(report->oldMajor).arg( newKnob->getDimension() ).arg(report->newMajor);
        } else if ( atDefault && isPluginValueKnob(knob) && isPluginValueKnob(newKnob) ) {
            // left at its default: if the new version changed it, the new node gets the old default, which renders as
            // the old node did, unless it is an option that the new menu lacks (the new default is kept, as a value
            // not carried over). A menu without options yet gets the old option, unreported: the new default is
            // known only once the plug-in fills the menu, and may be the same option.
            const std::string lostOption = defaultOptionNotIn(*knob, *newKnob);
            if ( !lostOption.empty() ) {
                why = tr("its default option %1 is not in version %2").arg( toQString(lostOption) ).arg(report->newMajor);
            } else {
                bool changed = isMenuWithoutOptions(*newKnob) && ( dynamic_cast<const KnobChoice*>( knob.get() ) != nullptr );
                if (!changed) {
                    changed = addDefaultChanged( knob->getName(), defaultsForUser(*knob, true), defaultsForUser(*newKnob, true),
                                                 defaultsForUser(*knob), defaultsForUser(*newKnob), report );
                }
                if (changed) {
                    for (const KnobSerializationPtr& saved : withDefaults.getKnobsValues()) {
                        if ( saved->getName() == knob->getName() ) {
                            serialization->addKnobValues(saved);
                            break;
                        }
                    }
                }
            }
        }
        if ( why.isEmpty() ) {
            continue;
        }
        if (atDefault) {
            why += tr(", at its default");
        }
        serialization->removeKnobValues( knob->getName() );
        report->paramsNotCarriedOver.push_back( knob->getName() + " (" + why.toStdString() + ')' );
    }
    for (const KnobIPtr& knob : probe.getKnobs()) {
        if ( isPluginValueKnob(knob) && !oldNames.count( knob->getName() ) ) {
            report->newParams.push_back( knob->getName() );
        }
    }

    return newKnobs;
}

// Whether replaceNode() can't replace a node of the plug-in, nor create one: they are more than a node of the graph
// (the tab of a Viewer, the nodes over a Backdrop, the inputs and the output of a Group)
bool
isPluginNotReplaceable(const std::string& pluginID)
{
    return (pluginID == PLUGINID_NATRON_VIEWER) || (pluginID == PLUGINID_NATRON_BACKDROP) ||
           (pluginID == PLUGINID_NATRON_INPUT) || (pluginID == PLUGINID_NATRON_OUTPUT);
}

// Whether the plug-in is a toolset, whose script adds nodes to the graph and makes no node of its own
// (AppInstance::createNodeFromPythonModule())
bool
isToolset(const std::string& pluginID,
          int major)
{
    try {
        const Plugin* const plugin = appPTR->getPluginBinary(toQString(pluginID), major, -1, false);

        return plugin && plugin->getToolsetScript();
    } catch (const std::exception&) {
        return false; // not found: the creation reports it
    }
}

// Why replaceNode() can't replace node (empty if it can)
QString
whyNotReplaceable(const Node& node)
{
    if ( !node.isPartOfProject() || !node.isActivated() ) {
        return tr("it is not one of the nodes of the project");
    }
    if ( isInsideNodeOfItsOwn(node) ) {
        return tr("it is one of the nodes of a PyPlug or of another node, which made it");
    }
    if ( node.isMultiInstance() || node.getParentMultiInstance() ) {
        return tr("it is a track of a Tracker of Natron 2.0");
    }
    if ( isPluginNotReplaceable( node.getPluginID() ) ) {
        return tr("it is a Viewer, a Backdrop, or the Input or the Output of a Group");
    }
    const AppInstancePtr app = node.getApp();
    if ( app && (app->getUndoGroupDepth() > 0) ) {
        return tr("an undo group is open");
    }

    return QString();
}

// Connects the inputs of oldNode to newNode, a node of another plug-in, as the user would (replaceNode())
void
connectInputsOfReplaced(const Node& oldNode,
                        const NodePtr& newNode)
{
    std::vector<int> remaining; // the inputs of oldNode that have no input of the same label
    for (int i = 0; i < oldNode.getNInputs(); ++i) {
        const NodePtr input = oldNode.getRealGuiInput(i);
        if (!input) {
            continue;
        }
        const int newInput = newNode->getInputNumberFromLabel( oldNode.getInputLabel(i) );
        if ( (newInput < 0) || ( newNode->getEffectInstance()->isInputMask(newInput) != oldNode.getEffectInstance()->isInputMask(i) ) ||
             !newNode->connectInput(input, newInput) ) {
            remaining.push_back(i);
        }
    }
    for (int i : remaining) {
        for (int j = 0; j < newNode->getNInputs(); ++j) {
            // (never an image as a mask, which would hide the effect without a word)
            if ( !newNode->getRealGuiInput(j) &&
                 ( newNode->getEffectInstance()->isInputMask(j) == oldNode.getEffectInstance()->isInputMask(i) ) &&
                 newNode->connectInput(oldNode.getRealGuiInput(i), j) ) {
                break;
            }
        }
    }
}

// Connects to newNode the inputs of the other nodes that read oldNode. If one of them can't read newNode, all of them
// read oldNode again.
bool
connectOutputsOfReplaced(const NodePtr& oldNode,
                         const NodePtr& newNode)
{
    const std::vector<std::pair<NodePtr, int> > outputs = oldNode->getGuiOutputLinks();
    if ( !outputs.empty() && !newNode->canOthersConnectToThisNode() ) {
        return false;
    }
    if ( connectReaders(outputs, newNode).empty() ) {
        return true;
    }
    for (const std::pair<NodePtr, int>& output : outputs) {
        ignore_result( output.first->restoreInput(oldNode, output.second) );
    }

    return false;
}

// The new node takes the place of the old one in the graph: its inputs (by their labels, else by their numbers), the
// outputs, and the position, size and colour of the old node
void
takePlaceInGraph(const Node& oldNode,
                 const NodePtr& newNode,
                 NodeUpgradeResult* report)
{
    // the connections themselves, not what the group redirections make of them: getGuiInput() gives, for a group, the
    // node that its Output node reads
    for (int i = 0; i < oldNode.getNInputs(); ++i) {
        const NodePtr input = oldNode.getRealGuiInput(i);
        if (!input) {
            continue;
        }
        int newInput = newNode->getInputNumberFromLabel( oldNode.getInputLabel(i) );
        if ( (newInput < 0) && (i < newNode->getNInputs()) && !newNode->getRealGuiInput(i) ) {
            newInput = i;
        }
        if ( (newInput < 0) || !newNode->connectInput(input, newInput) ) {
            report->inputsNotReconnected.push_back( oldNode.getInputLabel(i) + " (" + input->getFullyQualifiedName() + ')' );
        }
    }
    for ( const std::pair<NodePtr, int>& reader : connectReaders(oldNode.getGuiOutputLinks(), newNode) ) {
        report->refusedReaders.push_back(reader);
    }
    if ( oldNode.hasGuiData() ) {
        double x, y, w, h, r, g, b;
        oldNode.getPosition(&x, &y);
        newNode->setPosition(x, y);
        oldNode.getSize(&w, &h);
        newNode->setSize(w, h);
        if ( oldNode.getColor(&r, &g, &b) ) {
            newNode->setColor(r, g, b);
        }
    }
}

// Whether knob is a user parameter with a value (not a page, a group, a separator or a button)
bool
isUserValueKnob(const KnobIPtr& knob)
{
    return knob && knob->isUserKnob() &&
           !dynamic_cast<const KnobPage*>( knob.get() ) && !dynamic_cast<const KnobGroup*>( knob.get() ) &&
           !dynamic_cast<const KnobSeparator*>( knob.get() ) && !dynamic_cast<const KnobButton*>( knob.get() );
}

// Whether knob is at its default: no value set, no animation, no expression and no link
bool
isAtDefault(const KnobI& knob)
{
    if ( knob.hasModifications() ) {
        return false;
    }
    for (int d = 0; d < knob.getDimension(); ++d) {
        if ( knob.isAnimated(d) || !knob.getExpression(d).empty() || knob.getMaster(d).second ) {
            return false;
        }
    }

    return true;
}

// The knob of newNode that stands for knob, a knob of oldNode or of a node inside it (which are destroyed): the knob of
// the same name of newNode, or of its node of the same path (null if it has none); knob itself if it is of another node
KnobIPtr
knobOfNewNode(const KnobIPtr& knob,
              const Node& oldNode,
              const NodePtr& newNode)
{
    const NodePtr owner = ownerNode(*knob);
    if ( !isOrIsInside(owner, oldNode) ) {
        return knob;
    }
    std::string path = knob->getName();
    if ( const TrackMarker * marker = dynamic_cast<const TrackMarker * >( knob->getHolder() ) ) {
        path = marker->getScriptName_mt_safe() + '.' + path;
    }
    if (owner.get() == &oldNode) {
        return findLinkableKnob(*newNode, path);
    }
    // the path of owner inside oldNode
    const std::string prefix = oldNode.getFullyQualifiedName() + '.';
    const std::string ownerName = owner->getFullyQualifiedName();
    const NodeCollectionPtr group = std::dynamic_pointer_cast<NodeCollection>( newNode->getEffectInstance() );
    if ( !group || (ownerName.compare(0, prefix.size(), prefix) != 0) ) {
        return KnobIPtr();
    }
    const NodePtr newOwner = group->getNodeByFullySpecifiedName( ownerName.substr( prefix.size() ) );

    return newOwner ? findLinkableKnob(*newOwner, path) : KnobIPtr();
}

// Whether knob is one of the parameters that Natron makes for every node, with a value that the user may set (Disable,
// Hide inputs, Lifetime...): not a callback, which a PyPlug's script sets
bool
isNodeSettingKnob(const KnobIPtr& knob)
{
    static const char* const callbacks[] = {
        "onParamChanged", "onInputChanged", "afterNodeCreated", "beforeNodeRemoval", "beforeFrameRender", "beforeRender",
        "afterFrameRender", "afterRender"
    };
    if ( !knob || knob->isUserKnob() || knob->isDeclaredByPlugin() || !knob->getIsPersistent() ||
         dynamic_cast<const KnobPage * >( knob.get() ) || dynamic_cast<const KnobGroup * >( knob.get() ) ||
         dynamic_cast<const KnobSeparator * >( knob.get() ) || dynamic_cast<const KnobButton * >( knob.get() ) ) {
        return false;
    }
    for (const char * callback : callbacks) {
        if (knob->getName() == callback) {
            return false;
        }
    }

    return true;
}

// The value of dimension d of knob for the user, as defaultsForUser() writes a default (exact: a double with all its
// digits, to compare values)
QString
valueForUser(const KnobIPtr& knob,
             int d,
             bool exact)
{
    if ( KnobParametric * parametric = dynamic_cast<KnobParametric * >( knob.get() ) ) {
        // its curve, not getValue() (a KnobParametric is a Knob<double>)
        return curveForUser(parametric->getParametricCurve(d), exact);
    } else if ( KnobChoice * choice = dynamic_cast<KnobChoice * >( knob.get() ) ) {
        const int index = choice->getValue(d);
        const std::vector<ChoiceOption> options = choice->getEntries_mt_safe();

        return ( (index >= 0) && ( index < static_cast<int>( options.size() ) ) ) ? toQString(options[index].id) : QString::number(index);
    } else if ( Knob<double>* isDouble = dynamic_cast<Knob<double>*>( knob.get() ) ) {
        return exact ? exactNumber( isDouble->getValue(d) ) : QString::number( isDouble->getValue(d) );
    } else if ( Knob<int>* isInt = dynamic_cast<Knob<int>*>( knob.get() ) ) {
        return QString::number( isInt->getValue(d) );
    } else if ( Knob<bool>* isBool = dynamic_cast<Knob<bool>*>( knob.get() ) ) {
        return isBool->getValue(d) ? QString::fromUtf8("on") : QString::fromUtf8("off");
    } else if ( Knob<std::string>* isString = dynamic_cast<Knob<std::string>*>( knob.get() ) ) {
        return QLatin1Char('"') + toQString( isString->getValue(d) ) + QLatin1Char('"');
    }

    return QString();
}

// The name of knob for the user, from node if it is a knob of node or of a node inside it ("thisNode.blur.size"),
// so that a knob of the old node and the same knob of another instance of its PyPlug have the same name
std::string
knobFromNode(const KnobI& knob,
             const Node& node)
{
    const NodePtr owner = ownerNode(knob);
    if ( !isOrIsInside(owner, node) ) {
        return knobForUser(knob);
    }
    const std::string prefix = node.getFullyQualifiedName();
    const std::string full = knobForUser(knob);

    return "thisNode" + full.substr( prefix.size() );
}

// What the user sees of knob of node, a parameter of a PyPlug node, in each dimension: its value, its expression or its
// link ("1", "(0, expression 1+1)", "link to thisNode.blur.size"); for an alias, the expressions and links of the
// parameter it is an alias of. exact: the values with all their digits, to compare them.
QString
stateForUser(const KnobIPtr& knob,
             const Node& node,
             bool exact)
{
    const KnobIPtr source = knob->getAliasMaster() ? knob->getAliasMaster() : knob;
    QStringList values;
    for (int d = 0; d < knob->getDimension(); ++d) {
        const std::string expression = source->getExpression(d);
        const KnobIPtr master = source->getMaster(d).second;
        if ( !expression.empty() ) {
            values.push_back( tr("expression %1").arg( toQString(expression) ) );
        } else if (master) {
            values.push_back( tr("link to %1").arg( toQString( knobFromNode(*master, node) ) ) );
        } else {
            values.push_back( valueForUser(knob, d, exact) );
        }
    }

    return (values.size() == 1) ? values.front() : QLatin1Char('(') + values.join( QString::fromUtf8(", ") ) + QLatin1Char(')');
}

// Whether knob of the old PyPlug node, node, is as the old version made it, as left by the user: the same values,
// expressions and links as the knob of the same name of probe, a new node of the old version, if there is one;
// else at its default, which is not what the script made when it set another value (as an exported PyPlug does for an
// alias, whose default is that of the parameter it is an alias of): it then keeps its value. A knob that follows the
// parameter it is an alias of keeps it too, and so does an animated knob.
bool
isAsTheOldVersionMadeIt(const KnobIPtr& knob,
                        const Node& node,
                        const NodePtr& probe)
{
    const KnobIPtr source = knob->getAliasMaster() ? knob->getAliasMaster() : knob;
    for (int d = 0; d < source->getDimension(); ++d) {
        if ( source->isAnimated(d) ) {
            return false;
        }
    }
    // a value that valueForUser() can't show can't be compared
    bool comparable = true;
    for (int d = 0; d < knob->getDimension(); ++d) {
        comparable = comparable && !valueForUser(knob, d, true).isEmpty();
    }
    const KnobIPtr probeKnob = (probe && comparable) ? probe->getKnobByName( knob->getName() ) : KnobIPtr();
    if ( probeKnob && ( probeKnob->typeName() == knob->typeName() ) && ( probeKnob->getDimension() == knob->getDimension() ) ) {
        return stateForUser(knob, node, true) == stateForUser(probeKnob, *probe, true);
    }

    return !knob->getAliasMaster() && isAtDefault(*knob);
}

// A node of oldMajor, the version of node, a PyPlug, out of the project, to compare node with: null if that version
// isn't installed any more, or if it is but its node couldn't be made (*failed)
NodePtr
probeOfOldVersion(const NodePtr& node,
                  int oldMajor,
                  bool* failed)
{
    *failed = false;
    Plugin* plugin = 0;
    try {
        plugin = appPTR->getPluginBinary(toQString( node->getPluginID() ), oldMajor, -1, false);
    } catch (const std::exception&) {
    }
    if ( !plugin || (plugin->getMajorVersion() != oldMajor) || !plugin->isActivated() ) {
        return NodePtr();
    }
    // (silent: an error of its script is printed, AppInstance::createNodeFromPythonModule())
    const NodePtr probe = createNode(node, oldMajor, NodeSerializationPtr(), true);
    if ( !probe || (probe->getMajorVersion() != oldMajor) ) {
        if (probe) {
            probe->destroyNode(true, false);
        }
        *failed = true;

        return NodePtr();
    }

    return probe;
}

// Calls upgradeInstance(app, group, fromVersion, old) of the module of the PyPlug of newNode, if it defines it (the
// PyPlug imports its Ext file's functions): group is newNode, old is oldNode, still readable. Its error, if any, goes
// to report->upgradeInstanceError.
void
callUpgradeInstance(const Node& oldNode,
                    const Node& newNode,
                    NodeUpgradeResult* report)
{
    Plugin* plugin = 0;
    try {
        plugin = appPTR->getPluginBinary(QString::fromUtf8( newNode.getPluginID().c_str() ), report->newMajor, -1, false);
    } catch (const std::exception&) {
    }
    if (!plugin) {
        return;
    }
    QString moduleName, modulePath;
    plugin->getPythonModuleNameAndPath(&moduleName, &modulePath);
    const std::string app = newNode.getApp()->getAppIDString();
    const std::string script = "import sys\n"
                               "_natronUpgradeInstance = getattr(sys.modules.get(" +
                               NATRON_PYTHON_NAMESPACE::pythonStringLiteral(moduleName).toStdString() + "), 'upgradeInstance', None)\n"
                                                                             "try:\n"
                                                                             "    if callable(_natronUpgradeInstance):\n"
                                                                             "        _natronUpgradeInstance(" + app + ", " + app + '.' + newNode.getFullyQualifiedName() + ", " +
                               std::to_string(report->oldMajor) + ", " + app + '.' + oldNode.getFullyQualifiedName() + ")\n"
                                                                             "finally:\n"
                                                                             "    del _natronUpgradeInstance\n";
    std::string error;
    if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, 0) ) {
        report->upgradeInstanceError = error;
    }
}

// Upgrades node, a PyPlug, to newMajor (report): the installed script of the new version makes the new node and the
// nodes inside it, which keep the values of that version; the new node gets the label of the old one, and the values,
// expressions and links of the user parameters of the old one that the new version has (with the same type and
// dimensions), and of the parameters that Natron makes for every node (Disable...), except those that are as the old
// version made them, which keep what the new version makes (as a parameter at its default gets the new default in
// upgrade()). The node's callbacks are those that the script set. upgradeInstance() of the new version is then called,
// while the old node can still be read. With replaced, the old node is kept for an undo (retireOldNode()).
void
upgradePyPlug(const NodePtr& node,
              NodeUpgradeResult* report,
              std::vector<Replacement>* replaced)
{
    const NodePtr newNode = createNode(node, report->newMajor, NodeSerializationPtr(), false);
    if ( !newNode || (newNode->getMajorVersion() != report->newMajor) ) {
        if (newNode) {
            newNode->destroyNode(true, false);
        }
        report->reason = tr("version %1 can't be created").arg(report->newMajor);

        return;
    }
    // what the old version makes, to tell what the user changed
    ProbeNode probe( probeOfOldVersion(node, report->oldMajor, &report->oldVersionNotCompared) );

    // the user parameters of the old node and the settings of every node, those that the new version has with the same
    // type and dimensions
    std::vector<std::pair<KnobIPtr, KnobIPtr> > carried;
    for (const KnobIPtr& knob : node->getKnobs()) {
        const bool isSetting = isNodeSettingKnob(knob);
        if ( !isUserValueKnob(knob) && !isSetting ) {
            continue;
        }
        const KnobIPtr newKnob = newNode->getKnobByName( knob->getName() );
        QString why;
        if ( isSetting ? !isNodeSettingKnob(newKnob) : !isUserValueKnob(newKnob) ) {
            why = tr("not in version %1").arg(report->newMajor);
        } else if ( newKnob->typeName() != knob->typeName() ) {
            why = tr("type %1 in version %2, %3 in version %4")
                  .arg( toQString( knob->typeName() ) ).arg(report->oldMajor)
                  .arg( toQString( newKnob->typeName() ) ).arg(report->newMajor);
        } else if ( newKnob->getDimension() != knob->getDimension() ) {
            why = tr("%1 in version %2, %3 dimensions in version %4")
                  .arg( knob->getDimension() ).arg(report->oldMajor).arg( newKnob->getDimension() ).arg(report->newMajor);
        }
        if ( why.isEmpty() ) {
            carried.push_back( std::make_pair(knob, newKnob) );
            continue;
        }
        if ( isAsTheOldVersionMadeIt( knob, *node, probe.get() ) ) {
            if (isSetting) {
                continue; // (e.g. the channels of an input that the new version doesn't have)
            }
            why += tr(", at its default");
        }
        report->paramsNotCarriedOver.push_back( knob->getName() + " (" + why.toStdString() + ')' );
    }
    for (const KnobIPtr& knob : newNode->getKnobs()) {
        if ( isUserValueKnob(knob) && !node->getKnobByName( knob->getName() ) ) {
            report->newParams.push_back( knob->getName() );
        }
    }
    // Their values, animations, expressions and links, copied from the old node, which still exists (a PyPlug's
    // serialization saves its user parameters whole, and loading it would recreate them over those of the script).
    // A parameter that a script made an alias of a parameter of an inner node is copied through that parameter.
    std::set<std::string> keptAsMade; // the parameters that keep what the new version makes
    for (const std::pair<KnobIPtr, KnobIPtr>& knobs : carried) {
        const KnobIPtr from = knobs.first->getAliasMaster() ? knobs.first->getAliasMaster() : knobs.first;
        const KnobIPtr to = knobs.second->getAliasMaster() ? knobs.second->getAliasMaster() : knobs.second;
        if ( (from->typeName() != to->typeName()) || (from->getDimension() != to->getDimension()) ) {
            report->paramsNotCarriedOver.push_back( knobs.first->getName() + " (" +
                                                    tr("an alias of another parameter").toStdString() + ')' );
            continue;
        }
        if ( isAsTheOldVersionMadeIt( knobs.first, *node, probe.get() ) ) {
            // what the new version makes, as for a parameter at its default in upgrade()
            keptAsMade.insert( knobs.first->getName() );
            const KnobIPtr probeKnob = probe.get() ? probe.get()->getKnobByName( knobs.first->getName() ) : KnobIPtr();
            if ( !isNodeSettingKnob(knobs.first) ) {
                addDefaultChanged( knobs.first->getName(),
                                   probeKnob ? stateForUser(probeKnob, *probe.get(), true) : defaultsForUser(*knobs.first, true),
                                   stateForUser(knobs.second, *newNode, true),
                                   probeKnob ? stateForUser(probeKnob, *probe.get(), false) : defaultsForUser(*knobs.first),
                                   stateForUser(knobs.second, *newNode, false), report );
            }
            continue;
        }
        // Without the old version to compare with, an expression or link that the new version's script set wins over
        // the old one, which the script of the old version may have set
        bool newHasLinks = false;
        for (int d = 0; d < to->getDimension(); ++d) {
            newHasLinks = newHasLinks || !to->getExpression(d).empty() || to->getMaster(d).second;
        }
        if ( !probe.get() && newHasLinks && ( stateForUser(knobs.first, *node, true) != stateForUser(knobs.second, *newNode, true) ) ) {
            keptAsMade.insert( knobs.first->getName() );
            report->linksNotRestored.push_back( knobForUser(*knobs.first) + ": " +
                                                tr("%1 isn't carried over: version %2 sets %3")
                                                .arg( stateForUser(knobs.first, *node, false) ).arg(report->newMajor)
                                                .arg( stateForUser(knobs.second, *newNode, false) ).toStdString() );
            continue;
        }
        to->cloneAndUpdateGui( from.get() );
        for (int d = 0; d < from->getDimension(); ++d) {
            const std::pair<int, KnobIPtr> master = from->getMaster(d);
            if (!master.second) {
                continue;
            }
            // a link to the old node, or to a node inside it, which are destroyed: to the same knob of the new node
            const KnobIPtr newMaster = knobOfNewNode(master.second, *node, newNode);
            const bool linked = newMaster && ( newMaster->typeName() == to->typeName() ) &&
                                ( master.first < newMaster->getDimension() ) && to->slaveTo(d, newMaster, master.first);
            // (checkOwnLinks() below reports those of the user parameters themselves)
            if ( !linked && (from != knobs.first) ) {
                report->linksNotRestored.push_back( knobForUser(*from) + ": " +
                                                    tr("its link to %1 isn't restored").arg( toQString( knobForUser(*master.second) ) ).toStdString() );
            }
        }
    }
    probe.destroy();
    const std::string oldName = node->getScriptName();
    // the links and expressions to check once the new node has the old one's name: not those of the parameters that
    // keep what the new version makes, listed above
    std::vector<OwnLink> ownLinks;
    for (const OwnLink& link : ownLinksOf(*node)) {
        if ( !keptAsMade.count(link.path) ) {
            ownLinks.push_back(link);
        }
    }

    takePlaceInGraph(*node, newNode, report);
    // (the new node was named after its version, and Natron gave it that name as label)
    newNode->setLabel( node->getLabel() );
    callUpgradeInstance(*node, *newNode, report);
    // as upgrade() does below
    const std::vector<Dependent> dependents = dependentsOf(*node, *newNode);
    unlinkDependents(dependents, *node);
    retireOldNode(node, newNode, dependents, true, replaced);
    try {
        newNode->setScriptName(oldName);
    } catch (const std::exception& e) {
        report->linksNotRestored.push_back( tr("the node is named %1: %2").arg( toQString( newNode->getScriptName() ) )
                                            .arg( toQString( e.what() ) ).toStdString() );
    }
    checkOwnLinks(ownLinks, *newNode, std::set<std::string>(), report);
    relinkDependents(dependents, *newNode, report);
    report->upgraded = true;
    report->node = newNode;
    if ( const AppInstancePtr app = newNode->getApp() ) {
        app->triggerAutoSave();
    }
} // upgradePyPlug

// Upgrades node, which can be upgraded (upgradeCandidate()), to report->newMajor; with replaced, the old node is kept
// for an undo (retireOldNode())
void
upgrade(const NodePtr& node,
        NodeUpgradeResult* report,
        std::vector<Replacement>* replaced)
{
    if ( node->isPyPlug() ) {
        upgradePyPlug(node, report, replaced);

        return;
    }
    const NodeSerializationPtr serialization = makeDetachedNodeSerialization(node, false);
    // with the knobs at their defaults, for those whose defaults changed
    const NodeSerializationPtr withDefaults = makeDetachedNodeSerialization(node, false, true);
    if (!serialization || !withDefaults) {
        report->reason = tr("its parameters can't be read");

        return;
    }
    ProbeNode probe( createNode(node, report->newMajor, NodeSerializationPtr(), true) );
    std::set<std::string> convertedNames;
    if ( !probe.get() ) {
        report->reason = tr("version %1 can't be created").arg(report->newMajor);

        return;
    }
    const std::map<std::string, KnobIPtr> newKnobs = compareParams(*node, *probe.get(), *withDefaults, serialization.get(), &convertedNames, report);

    // The new node, made from the parameters of the old one as a project of the new version would be loaded (the
    // plug-in gets them before its create instance action), named after the old one ("Transform1_1")
    const NodePtr newNode = createNode(node, report->newMajor, serialization, false);
    if (!newNode) {
        report->reason = tr("version %1 can't be created").arg(report->newMajor);
        report->paramsNotCarriedOver.clear();
        report->paramsConverted.clear();
        report->newParams.clear();
        report->defaultsChanged.clear();

        return;
    }
    // The age of the knobs, loaded with them, and the name are those of the old node, and so would be the hash: the
    // caches would give the images of the old version
    newNode->incrementKnobsAge();
    // A loaded knob also gets the defaults of the old version: it keeps those of the new one
    for (const KnobSerializationPtr& saved : serialization->getKnobsValues()) {
        const KnobIPtr knob = newNode->getKnobByName( saved->getName() );
        const std::map<std::string, KnobIPtr>::const_iterator found = newKnobs.find( saved->getName() );
        if ( knob && ( found != newKnobs.end() ) && ( found->second->typeName() == knob->typeName() ) ) {
            knob->cloneDefaultValues( found->second.get() );
        }
    }
    probe.destroy();

    // Its expressions and links, those that name the old node naming the new one, whose name it gets below
    const std::string oldName = node->getScriptName();
    std::map<std::string, std::string> names;
    names[oldName] = newNode->getScriptName();
    newNode->restoreSerializationLinks(*serialization, names);
    const std::vector<OwnLink> ownLinks = ownLinksOf(*node);

    takePlaceInGraph(*node, newNode, report);
    const std::vector<Dependent> dependents = dependentsOf(*node, *newNode);
    unlinkDependents(dependents, *node);
    retireOldNode(node, newNode, dependents, true, replaced);
    try {
        newNode->setScriptName(oldName);
    } catch (const std::exception& e) {
        report->linksNotRestored.push_back( tr("the node is named %1: %2").arg( toQString( newNode->getScriptName() ) )
                                            .arg( toQString( e.what() ) ).toStdString() );
    }
    checkOwnLinks(ownLinks, *newNode, convertedNames, report);
    relinkDependents(dependents, *newNode, report);
    report->upgraded = true;
    report->node = newNode;
    if ( const AppInstancePtr app = newNode->getApp() ) {
        app->triggerAutoSave();
    }
} // upgrade

// The report of node before its upgrade: its versions, and why it can't be upgraded (reason), as far as it is known
// before the new version is created. node is upgraded if newMajor > oldMajor and reason is empty.
NodeUpgradeResult
upgradeCandidate(const NodePtr& node)
{
    NodeUpgradeResult report;
    if (!node) {
        return report;
    }
    report.node = node;
    report.nodeName = node->getFullyQualifiedName();
    const NodePtr embedded = embeddedReaderOrWriter(*node);
    report.pluginID = ( embedded ? embedded : node )->getPluginID();
    report.oldMajor = ( embedded ? embedded : node )->getMajorVersion();
    report.newMajor = latestMajor(report.pluginID);
    report.isPyPlug = node->isPyPlug();
    if (report.newMajor <= report.oldMajor) {
        // the latest version, or a plug-in that is no longer installed
        report.newMajor = report.oldMajor;

        return report;
    }
    report.reason = whyNotUpgradable(*node, report);
    if ( !report.reason.isEmpty() || report.isPyPlug ) {
        // (the installed script of a PyPlug makes its new node, upgradePyPlug())
        return report;
    }
    Plugin* plugin = 0;
    try {
        plugin = appPTR->getPluginBinary(toQString(report.pluginID), report.newMajor, -1, false);
    } catch (const std::exception&) {
    }
    if (!plugin) {
        report.reason = tr("version %1 isn't installed").arg(report.newMajor);

        return report;
    }
    std::string notOffered;
    if ( !plugin->isOffered(&notOffered) ) {
        report.reason = tr("version %1 can't be used here: %2").arg(report.newMajor).arg( toQString(notOffered) );
    }

    return report;
}

// upgradeNodeToLatestMajor() inside a node tree creation (upgradeAsNodeTree())
NodeUpgradeResult
upgradeNode(const NodePtr& node,
            std::vector<Replacement>* replaced)
{
    NodeUpgradeResult report = upgradeCandidate(node);
    if ( (report.newMajor > report.oldMajor) && report.reason.isEmpty() ) {
        upgrade(node, &report, replaced);
    }

    return report;
}

// The new nodes of the reports
NodesList
createdNodes(const std::list<NodeUpgradeResult>& reports)
{
    NodesList nodes;
    for (const NodeUpgradeResult& report : reports) {
        const NodePtr node = report.node.lock();
        if (report.upgraded && node) {
            nodes.push_back(node);
        }
    }

    return nodes;
}

// The inputs that a Viewer shows (A and B)
struct ViewerInputs
{
    NodeWPtr viewer;
    int a;
    int b;
};

std::vector<ViewerInputs>
inputsOfViewers(const AppInstancePtr& app)
{
    std::vector<ViewerInputs> inputs;
    NodesList nodes;
    app->getProject()->getNodes_recursive(nodes, true);
    for (const NodePtr& node : nodes) {
        const InspectorNode* const viewer = node->isEffectViewer() ? dynamic_cast<const InspectorNode*>( node.get() ) : nullptr;
        if (viewer) {
            ViewerInputs shown;
            shown.viewer = node;
            viewer->getActiveInputs(shown.a, shown.b);
            inputs.push_back(shown);
        }
    }

    return inputs;
}

// Shows again the inputs of the Viewers that are still connected: a Viewer shows as A an input that is connected again
// (InspectorNode::refreshActiveInputs()), such as one that reads a node upgraded or replaced
void
showInputsOfViewers(const std::vector<ViewerInputs>& inputs)
{
    for (const ViewerInputs& shown : inputs) {
        const NodePtr node = shown.viewer.lock();
        InspectorNode* const viewer = dynamic_cast<InspectorNode*>( node.get() );
        if (!viewer) {
            continue;
        }
        int a, b;
        viewer->getActiveInputs(a, b);
        const int newA = ( (shown.a < 0) || viewer->getRealGuiInput(shown.a) ) ? shown.a : a;
        const int newB = ( (shown.b < 0) || viewer->getRealGuiInput(shown.b) ) ? shown.b : b;
        if ( (newA != a) || (newB != b) ) {
            viewer->setActiveInputs(newA, newB);
        }
    }
}

// Runs upgrades, which create nodes and connect them, as a node tree creation (a paste, CreatingNodeTreeFlag_RAII):
// the effects whose inputs the upgrades connect, the new nodes and the nodes downstream of them, are told of them once
// the upgrades are done (AppInstance::notifyInputsConnectedInNodeTree(), kProjectLoadChangeReason), not as of inputs
// that the user connects, where plug-ins set parameters from their inputs and would replace the values that the
// upgrade carried over (Transform centres itself on its input and keys its translation, CornerPin sets its points from
// the input's region of definition, Grade and the other colour plug-ins set (Un)premult from the input's
// premultiplication).
// OFX 1.5.1 has no rule for this. Its kOfxActionInstanceChanged gives kOfxChangeUserEdited as "the user or host
// changed the instance somehow and caused a change to something, this includes undo/redos, resets and loading values
// from files or presets", and kOfxChangePluginEdited as "the plugin itself has changed the value of the instance in
// some action". openfx main (after 1.5.1) adds to kOfxActionInstanceChanged: "when a host loads a plugin instance from
// a saved project, if the input clips are not connected at that time, the host must call `instanceChanged` after
// kOfxActionCreateInstance and after the host has hooked up all clips, with property kOfxPropType = kOfxTypeClip and
// kOfxPropChangeReason = kOfxChangePluginEdited". Natron extends that rule to the nodes that a paste, a clone or a
// PyPlug creates and to the nodes downstream of them (OfxEffectInstance.cpp, kProjectLoadChangeReason); an upgrade
// loads the new node as a project saved with the new version would be loaded, one more case of that extension.
// The nodes that read a node replaced with another plug-in (replaceNode()) are connected so too, by the replacement as
// by its undo and its redo: told as of a user edit, they would replace values that its undo couldn't give back (a
// CornerPin sets its points once, Transform compensates its translation for its new center).
// A PyPlug's upgradeInstance() runs inside it too, as its createInstance() does: the data that depend on the inputs
// of the new node's nodes are computed, and their plug-ins told of their inputs, once the upgrade is done.
// upgrades returns the new nodes. Inside an enclosing node tree creation (a Python project's script that upgrades
// nodes), that creation tells the nodes and refreshes the previews once it ends. If an upgrade throws, the nodes that
// it connected are neither refreshed nor told (InputsConnectedInNodeTree_RAII discards them), as after a paste that
// fails; the upgrades report their errors rather than throw.
// The Viewers still show the inputs that they showed.
template <typename Upgrades>
void
upgradeAsNodeTree(const AppInstancePtr& app,
                  const Upgrades& upgrades)
{
    if (!app) {
        ignore_result( upgrades() );

        return;
    }
    InputsConnectedInNodeTree_RAII inputsConnected( app.get() );
    NodesList created;
    {
        const CreatingNodeTreeFlag_RAII createNodeTree(app);
        const std::vector<ViewerInputs> viewers = inputsOfViewers(app);
        created = upgrades();
        showInputsOfViewers(viewers);
    }
    if ( created.empty() ) {
        return;
    }
    inputsConnected.keep(); // told by forceComputeInputDependentDataOnAllTrees(), or by the enclosing tree creation
    if ( app->isCreatingNodeTree() ) {
        return;
    }
    // after the tree creation, which skips the refresh of every node (Node::refreshInputRelatedDataRecursiveInternal())
    app->getProject()->forceComputeInputDependentDataOnAllTrees();
    // and the previews, which are not computed while a node tree is being created (RefreshPreviewsOfCreatedNodes_RAII)
    refreshPreviewsOfNodes(app, created);
}

void
appendUpgrades(const NodeCollectionPtr& group,
               std::list<NodeUpgradeResult>* reports,
               std::vector<Replacement>* replaced)
{
    // a copy: the upgrades replace nodes
    const NodesList nodes = group->getNodes();
    for (const NodePtr& node : nodes) {
        if ( !node->isPartOfProject() || !node->isActivated() ) {
            continue;
        }
        const NodePtr embedded = embeddedReaderOrWriter(*node);
        const std::string pluginID = ( embedded ? embedded : node )->getPluginID();
        const int major = ( embedded ? embedded : node )->getMajorVersion();
        if ( latestMajor(pluginID) > major ) {
            reports->push_back( upgradeNode(node, replaced) );
            continue;
        }
        // (the nodes of a PyPlug, a Write node and a Tracker are their own)
        NodeGroup* isGroup = node->isEffectGroup();
        if ( isGroup && !node->isPyPlug() && isGroup->isSubGraphUserVisible() ) {
            appendUpgrades(std::dynamic_pointer_cast<NodeCollection>( node->getEffectInstance() ), reports, replaced);
        }
    }
}

// Once all the nodes are upgraded: tries again the inputs that refused a new node, since the size of the other inputs of
// their node may have changed too, reports those still refused, and keeps them in replaced for the undo
void
finishRefusedReaders(std::list<NodeUpgradeResult>* reports,
                     std::vector<Replacement>* replaced)
{
    for (NodeUpgradeResult& report : *reports) {
        std::vector<std::pair<NodeWPtr, int> > refused;
        refused.swap(report.refusedReaders);
        for (const std::pair<NodeWPtr, int>& link : refused) {
            const NodePtr reader = link.first.lock();
            if (!reader) {
                continue;
            }
            for ( const NodePtr& node : createdNodes(*reports) ) {
                node->computeHash(); // (as in connectReaders())
            }
            // (a reader that was upgraded too is out of the graph)
            if ( reader->isActivated() && reader->replaceInput(report.node.lock(), link.second) ) {
                continue;
            }
            report.refusedReaders.push_back(link);
            report.inputsNotReconnected.push_back( reader->getFullyQualifiedName() + '.' + reader->getInputLabel(link.second) + " (" + report.nodeName + ')' );
        }
        for (std::size_t i = 0; replaced && !report.refusedReaders.empty() && i < replaced->size(); ++i) {
            if ( (*replaced)[i].newNode.lock() == report.node.lock() ) {
                (*replaced)[i].refusedReaders = report.refusedReaders;
            }
        }
    }
}

// Whether group, or a Group in it, has a node that upgradeNodesToLatestMajors() would upgrade
bool
hasUpgradableNode(const NodeCollection& group)
{
    for (const NodePtr& node : group.getNodes()) {
        if ( !node->isPartOfProject() || !node->isActivated() ) {
            continue;
        }
        const NodeUpgradeResult candidate = upgradeCandidate(node);
        if (candidate.newMajor > candidate.oldMajor) {
            if ( candidate.reason.isEmpty() ) {
                return true;
            }
            continue;
        }
        // as appendUpgrades() visits them
        NodeGroup* isGroup = node->isEffectGroup();
        if ( isGroup && !node->isPyPlug() && isGroup->isSubGraphUserVisible() && hasUpgradableNode(*isGroup) ) {
            return true;
        }
    }

    return false;
}
} // anonymous namespace

struct NodeUpgradeUndo::Implementation
{
    std::vector<Replacement> replacements; // in the order of the upgrades
    bool undone = false;

    // The app of the nodes, from the first replacement that has one of its nodes still
    AppInstancePtr app() const
    {
        for (const Replacement& replacement : replacements) {
            if ( const NodePtr node = replacement.oldNode.lock() ) {
                return node->getApp();
            }
            if ( const NodePtr node = replacement.newNode.lock() ) {
                return node->getApp();
            }
        }

        return AppInstancePtr();
    }

    // Whether from is in the graph and to out of it, as this record left them: else an edit outside it (a node
    // deleted in the graph of its Group, whose own undo history has the deletion, or a script) took a node out or put
    // one back, and the swap would give two nodes in the graph the same name
    static bool canSwap(const NodePtr& from,
                        const NodePtr& to)
    {
        return from && to && from->isActivated() && !to->isActivated();
    }
};

NodeUpgradeUndo::NodeUpgradeUndo()
    : _imp(new Implementation)
{
}

NodeUpgradeUndo::~NodeUpgradeUndo()
{
    // the nodes out of the graph: the old ones, or the new ones after an undo (as a command that deletes nodes, or
    // that creates them, destroys them when it leaves the undo stack)
    for (const Replacement& replacement : _imp->replacements) {
        // (only the node that this record took out: one that an edit outside it took out is that edit's)
        const NodePtr node = ( replacement.newInGraph ? replacement.oldNode : replacement.newNode ).lock();
        if ( node && !node->isActivated() ) {
            try {
                node->destroyNode(false, false);
            } catch (const std::exception&) {
            }
        }
    }
}

bool
NodeUpgradeUndo::empty() const
{
    return _imp->replacements.empty();
}

bool
NodeUpgradeUndo::isUndone() const
{
    return _imp->undone;
}

void
NodeUpgradeUndo::undo()
{
    assert( QThread::currentThread() == qApp->thread() );
    if ( _imp->undone || _imp->replacements.empty() ) {
        return;
    }
    _imp->undone = true;
    const AppInstancePtr app = _imp->app();
    // as the upgrades connected the new nodes (upgradeAsNodeTree()): the old nodes are told of their inputs once
    // they are all back
    upgradeAsNodeTree(app, [this]() {
        NodesList restored;
        for (std::vector<Replacement>::reverse_iterator it = _imp->replacements.rbegin(); it != _imp->replacements.rend(); ++it) {
            const NodePtr oldNode = it->oldNode.lock();
            const NodePtr newNode = it->newNode.lock();
            if ( Implementation::canSwap(newNode, oldNode) && it->newInGraph ) {
                swapNodes(newNode, oldNode, it->isUpgrade, it->oldDependents, &it->newDependents);
                // the inputs that the upgrade disconnected, unless they were connected since
                for (const std::pair<NodeWPtr, int>& link : it->refusedReaders) {
                    const NodePtr reader = link.first.lock();
                    if ( reader && reader->isActivated() && !reader->getRealGuiInput(link.second) ) {
                        ignore_result( reader->restoreInput(oldNode, link.second) );
                    }
                }
                it->newInGraph = false;
                restored.push_back(oldNode);
            }
        }

        return restored;
    });
    if (app) {
        app->triggerAutoSave();
    }
}

void
NodeUpgradeUndo::redo()
{
    assert( QThread::currentThread() == qApp->thread() );
    if (!_imp->undone) {
        return;
    }
    _imp->undone = false;
    const AppInstancePtr app = _imp->app();
    upgradeAsNodeTree(app, [this]() {
        NodesList upgraded;
        for (Replacement& replacement : _imp->replacements) {
            const NodePtr oldNode = replacement.oldNode.lock();
            const NodePtr newNode = replacement.newNode.lock();
            if ( Implementation::canSwap(oldNode, newNode) && !replacement.newInGraph ) {
                swapNodes(oldNode, newNode, replacement.isUpgrade, replacement.newDependents, &replacement.oldDependents);
                // (swapNodes() doesn't check the sizes: the upgrade disconnected them)
                for (const std::pair<NodeWPtr, int>& link : replacement.refusedReaders) {
                    const NodePtr reader = link.first.lock();
                    if ( reader && (reader->getRealGuiInput(link.second) == newNode) ) {
                        ignore_result( reader->disconnectInput(link.second) );
                    }
                }
                replacement.newInGraph = true;
                upgraded.push_back(newNode);
            }
        }

        return upgraded;
    });
    if (app) {
        app->triggerAutoSave();
    }
}

NodeUpgradeResult
upgradeNodeToLatestMajor(const NodePtr& node,
                         NodeUpgradeUndo* undo)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert( !undo || !undo->isUndone() );
    std::list<NodeUpgradeResult> reports;
    upgradeAsNodeTree(node ? node->getApp() : AppInstancePtr(), [&]() {
        std::vector<Replacement>* const replaced = undo ? &undo->_imp->replacements : nullptr;
        reports.push_back( upgradeNode(node, replaced) );
        finishRefusedReaders(&reports, replaced);

        return createdNodes(reports);
    });

    return reports.front();
}

std::list<NodeUpgradeResult>
upgradeNodesToLatestMajors(const NodeCollectionPtr& group,
                           NodeUpgradeUndo* undo)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert( !undo || !undo->isUndone() );
    std::list<NodeUpgradeResult> reports;
    if (group) {
        upgradeAsNodeTree(group->getApplication(), [&]() {
            std::vector<Replacement>* const replaced = undo ? &undo->_imp->replacements : nullptr;
            appendUpgrades(group, &reports, replaced);
            finishRefusedReaders(&reports, replaced);

            return createdNodes(reports);
        });
    }

    return reports;
}

bool
isNodeUpgradable(const NodePtr& node)
{
    const NodeUpgradeResult candidate = upgradeCandidate(node);

    return (candidate.newMajor > candidate.oldMajor) && candidate.reason.isEmpty();
}

bool
hasUpgradableNodes(const NodeCollectionPtr& group)
{
    return group && hasUpgradableNode(*group);
}

bool
isNodeReplaceable(const NodePtr& node)
{
    return node && whyNotReplaceable(*node).isEmpty();
}

NodePtr
replaceNode(const NodePtr& node,
            const std::string& pluginID,
            int major,
            NodeUpgradeUndo* undo,
            QString* reason)
{
    assert( QThread::currentThread() == qApp->thread() );
    assert( node && undo && reason && !undo->isUndone() );
    *reason = whyNotReplaceable(*node);
    if ( reason->isEmpty() && isPluginNotReplaceable(pluginID) ) {
        *reason = tr("a Viewer, a Backdrop, or the Input or the Output of a Group can't take its place");
    }
    if ( reason->isEmpty() && isToolset(pluginID, major) ) {
        *reason = tr("a toolset, which adds several nodes, can't take its place");
    }
    if ( !reason->isEmpty() ) {
        return NodePtr();
    }

    double x = 0., y = 0., w = 0., h = 0.;
    node->getPosition(&x, &y);
    node->getSize(&w, &h);

    // Created as by the user (its settings panel, the file dialog of a Read), but for the connections and the undo
    CreateNodeArgs args( pluginID, node->getGroup() );
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, major, 0);
    args.setProperty<double>(kCreateNodeArgsPropNodeInitialPosition, x, 0);
    args.setProperty<double>(kCreateNodeArgsPropNodeInitialPosition, y, 1);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    const NodePtr newNode = node->getApp()->createNode(args);
    if (!newNode) {
        return NodePtr();
    }
    if ( newNode->hasGuiData() ) {
        // centred on the old one, which may have another size (a Dot, a preview)
        double newW = 0., newH = 0.;
        newNode->getSize(&newW, &newH);
        newNode->setPosition(x + (w - newW) / 2., y + (h - newH) / 2.);
    }

    // The inputs are connected as by the user, not as an upgrade does (upgradeAsNodeTree()): the plug-in sets the
    // parameters of the new node from them (Transform centres itself on its input)
    connectInputsOfReplaced(*node, newNode);
    // The nodes downstream keep their parameters, as by the undo and the redo
    bool replaced = false;
    upgradeAsNodeTree(node->getApp(), [&]() {
        replaced = connectOutputsOfReplaced(node, newNode);
        if (!replaced) {
            return NodesList(1, node); // the nodes that read it again are refreshed
        }
        const std::vector<Dependent> dependents = dependentsOf(*node, *newNode);
        unlinkDependents(dependents, *node);
        retireOldNode(node, newNode, dependents, false, &undo->_imp->replacements);
        // (the links that can't go to the new node are lost, as when a node is deleted; an undo restores them)
        NodeUpgradeResult ignored;
        relinkDependents(withoutClones(dependents), *newNode, &ignored);

        return NodesList(1, newNode);
    });
    if (!replaced) {
        newNode->destroyNode(true, false);
        *reason = tr("the nodes that it is connected to can't read the new node");

        return NodePtr();
    }
    newNode->getApp()->triggerAutoSave();

    return newNode;
} // replaceNode

QString
describeNodeUpgrade(const NodeUpgradeResult& report)
{
    const QString name = toQString(report.nodeName);
    const QString plugin = pluginForUser(report.pluginID, report.oldMajor);
    QString text;
    if (report.upgraded) {
        text = tr("%1 (%2): upgraded from version %3 to version %4.").arg(name, plugin).arg(report.oldMajor).arg(report.newMajor);
    } else if ( !report.reason.isEmpty() ) {
        text = tr("%1 (%2): version %3, not upgraded to version %4: %5.").arg(name, plugin).arg(report.oldMajor).arg(report.newMajor).arg(report.reason);
    } else {
        text = tr("%1 (%2): version %3 is the latest version.").arg(name, plugin).arg(report.oldMajor);
    }
    const auto appendList = [&text](const QString & title, const std::vector<std::string>& items) {
        if ( items.empty() ) {
            return;
        }
        QStringList list;
        for (const std::string& item : items) {
            list.push_back( toQString(item) );
        }
        text += QString::fromUtf8("\n    ") + title + QString::fromUtf8(": ") + list.join( QString::fromUtf8("; ") );
    };
    appendList(tr("Parameters not carried over"), report.paramsNotCarriedOver);
    appendList(tr("Parameters converted to another type"), report.paramsConverted);
    appendList(tr("New parameters, at their defaults"), report.newParams);
    // (the node of a PyPlug gets what its new version makes, the other nodes the old values)
    appendList(report.isPyPlug ? tr("Defaults changed") : tr("Defaults changed, old values kept"), report.defaultsChanged);
    appendList(tr("Links and expressions not restored"), report.linksNotRestored);
    appendList(tr("Inputs not reconnected"), report.inputsNotReconnected);
    if ( report.upgraded && report.isPyPlug ) {
        text += QString::fromUtf8("\n    ") + tr("The nodes inside it are those of version %1, with its values").arg(report.newMajor);
    }
    if (report.oldVersionNotCompared) {
        text += QString::fromUtf8("\n    ") + tr("Version %1 couldn't make a node to compare with (its error is in the error log): the parameters that its "
                                  "script set keep their values").arg(report.oldMajor);
    }
    if ( !report.upgradeInstanceError.empty() ) {
        text += QString::fromUtf8("\n    ") + tr("Error in upgradeInstance(): %1").arg( QString::fromUtf8( report.upgradeInstanceError.c_str() ).trimmed() );
    }

    return text;
}

NATRON_NAMESPACE_EXIT
