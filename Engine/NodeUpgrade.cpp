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

#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include <QCoreApplication>
#include <QStringList>
#include <QThread>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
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

// The defaults of knob for the user: "1", "(0, 0)", the ID of the option of a menu
QString
defaultsForUser(const KnobI& knob)
{
    QStringList values;
    for (int d = 0; d < knob.getDimension(); ++d) {
        if ( const KnobChoice * choice = dynamic_cast<const KnobChoice * >(&knob) ) {
            const int index = choice->getDefaultValue(d);
            const std::vector<ChoiceOption> options = choice->getEntries_mt_safe();
            values.push_back( ( (index >= 0) && ( index < static_cast<int>( options.size() ) ) ) ? toQString(options[index].id) : QString::number(index) );
        } else if ( const Knob<double>* isDouble = dynamic_cast<const Knob<double>*>(&knob) ) {
            values.push_back( QString::number( isDouble->getDefaultValue(d) ) );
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
            if (listener->getAliasMaster() == knob.second) {
                Dependent alias;
                alias.listener = listener;
                alias.path = knob.first;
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
                                    : tr("its expression reads %1, which version %2 doesn't have").arg( toQString(dependent.path) ).arg(report->newMajor);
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
                                                .arg( toQString(dependent.path) ).arg(report->newMajor).toStdString() );
        }
    }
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
// those of the parameters that both versions declare alike (the others are not carried over, and reported so)
void
checkOwnLinks(const std::vector<OwnLink>& links,
              const Node& newNode,
              NodeUpgradeResult* report)
{
    for (const OwnLink& link : links) {
        const KnobIPtr knob = findLinkableKnob(newNode, link.path);
        if ( !knob || (knob->typeName() != link.typeName) || (knob->getDimension() != link.dimensions) ) {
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

// Compares the parameters of the old node with those of a node of the new version (probe): fills the lists of report,
// removes from serialization (that of the old node) the parameters that the new version declares with another type
// or other dimensions, and returns the knobs of probe, by name, whose defaults the new node keeps
std::map<std::string, KnobIPtr>
compareParams(const Node& oldNode,
              const Node& probe,
              NodeSerialization* serialization,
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
        } else if ( newKnob->typeName() != knob->typeName() ) {
            why = tr("type %1 in version %2, %3 in version %4")
                  .arg( toQString( newKnob->typeName() ) ).arg(report->newMajor)
                  .arg( toQString( knob->typeName() ) ).arg(report->oldMajor);
        } else if ( newKnob->getDimension() != knob->getDimension() ) {
            why = tr("%1 dimensions in version %2, %3 in version %4")
                  .arg( newKnob->getDimension() ).arg(report->newMajor).arg( knob->getDimension() ).arg(report->oldMajor);
        } else if ( atDefault && isPluginValueKnob(knob) && isPluginValueKnob(newKnob) ) {
            // left at its default, it gets the default of the new version
            const QString oldDefault = defaultsForUser(*knob);
            const QString newDefault = defaultsForUser(*newKnob);
            if (oldDefault != newDefault) {
                report->defaultsChanged.push_back( knob->getName() + " (" +
                                                   tr("%1 in version %2, %3 in version %4").arg(oldDefault).arg(report->oldMajor)
                                                   .arg(newDefault).arg(report->newMajor).toStdString() + ')' );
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
    NodesWList outputs;
    oldNode.getOutputs_mt_safe(outputs);
    std::set<Node*> visited;
    for (const NodeWPtr& output : outputs) {
        const NodePtr node = output.lock();
        if ( !node || !visited.insert( node.get() ).second ) {
            continue;
        }
        for (int i = 0; i < node->getNInputs(); ++i) {
            if (node->getRealGuiInput(i).get() == &oldNode) {
                ignore_result( node->replaceInput(newNode, i) );
            }
        }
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

// Upgrades the PyPlug node to report->newMajor: not done, the PyPlug's script makes its nodes
void
upgradePyPlug(const NodePtr& /*node*/,
              NodeUpgradeResult* report)
{
    report->reason = tr("it is a PyPlug, whose version is the PyPlug's: create it again from the PyPlug");
}

// Upgrades node, which can be upgraded, to report->newMajor
void
upgrade(const NodePtr& node,
        NodeUpgradeResult* report)
{
    if ( node->isPyPlug() ) {
        upgradePyPlug(node, report);

        return;
    }
    const std::string pluginID = node->getPluginID();
    Plugin* plugin = 0;
    try {
        plugin = appPTR->getPluginBinary(toQString(pluginID), report->newMajor, -1, false);
    } catch (const std::exception&) {
    }
    if (!plugin) {
        report->reason = tr("version %1 isn't installed").arg(report->newMajor);

        return;
    }
    std::string notOffered;
    if ( !plugin->isOffered(&notOffered) ) {
        report->reason = tr("version %1 can't be used here: %2").arg(report->newMajor).arg( toQString(notOffered) );

        return;
    }
    const NodeSerializationPtr serialization = makeDetachedNodeSerialization(node, false);
    if (!serialization) {
        report->reason = tr("its parameters can't be read");

        return;
    }
    ProbeNode probe( createNode(node, report->newMajor, NodeSerializationPtr(), true) );
    if ( !probe.get() ) {
        report->reason = tr("version %1 can't be created").arg(report->newMajor);

        return;
    }
    const std::map<std::string, KnobIPtr> newKnobs = compareParams(*node, *probe.get(), serialization.get(), report);

    // The new node, made from the parameters of the old one as a project of the new version would be loaded (the
    // plug-in gets them before its create instance action), named after the old one ("Transform1_1")
    const NodePtr newNode = createNode(node, report->newMajor, serialization, false);
    if (!newNode) {
        report->reason = tr("version %1 can't be created").arg(report->newMajor);
        report->paramsNotCarriedOver.clear();
        report->newParams.clear();
        report->defaultsChanged.clear();

        return;
    }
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
    // its name is free once it is destroyed, even if its destruction waits for its renders (Node::destroyNode())
    node->destroyNode(false, false);
    try {
        newNode->setScriptName(oldName);
    } catch (const std::exception& e) {
        report->linksNotRestored.push_back( tr("the node is named %1: %2").arg( toQString( newNode->getScriptName() ) )
                                            .arg( toQString( e.what() ) ).toStdString() );
    }
    checkOwnLinks(ownLinks, *newNode, report);
    relinkDependents(dependents, *newNode, report);
    report->upgraded = true;
    report->node = newNode;
    if ( const AppInstancePtr app = newNode->getApp() ) {
        app->triggerAutoSave();
    }
} // upgrade

void
appendUpgrades(const NodeCollectionPtr& group,
               std::list<NodeUpgradeResult>* reports)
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
            reports->push_back( upgradeNodeToLatestMajor(node) );
            continue;
        }
        // (the nodes of a PyPlug, a Write node and a Tracker are their own)
        NodeGroup* isGroup = node->isEffectGroup();
        if ( isGroup && !node->isPyPlug() && isGroup->isSubGraphUserVisible() ) {
            appendUpgrades(std::dynamic_pointer_cast<NodeCollection>( node->getEffectInstance() ), reports);
        }
    }
}
} // anonymous namespace

NodeUpgradeResult
upgradeNodeToLatestMajor(const NodePtr& node)
{
    assert( QThread::currentThread() == qApp->thread() );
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
    if (report.newMajor <= report.oldMajor) {
        // the latest version, or a plug-in that is no longer installed
        report.newMajor = report.oldMajor;

        return report;
    }
    report.reason = whyNotUpgradable(*node, report);
    if ( report.reason.isEmpty() ) {
        upgrade(node, &report);
    }

    return report;
}

std::list<NodeUpgradeResult>
upgradeNodesToLatestMajors(const NodeCollectionPtr& group)
{
    assert( QThread::currentThread() == qApp->thread() );
    std::list<NodeUpgradeResult> reports;
    if (group) {
        appendUpgrades(group, &reports);
    }

    return reports;
}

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
    appendList(tr("New parameters, at their defaults"), report.newParams);
    appendList(tr("Defaults changed"), report.defaultsChanged);
    appendList(tr("Links and expressions not restored"), report.linksNotRestored);
    appendList(tr("Inputs not reconnected"), report.inputsNotReconnected);

    return text;
}

NATRON_NAMESPACE_EXIT
