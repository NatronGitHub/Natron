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

#include "NodeGroupSerialization.h"

#include <algorithm> // std::max
#include <cassert>
#include <stdexcept>

#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QStringList>

#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Settings.h"
#include "Engine/AppInstance.h"
#include "Engine/NodeGroup.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/Project.h"
#include "Engine/Plugin.h"
#include "Engine/ProjectSerialization.h"
#include "Engine/RotoLayer.h"
#include "Engine/ViewerInstance.h"


NATRON_NAMESPACE_ENTER

QString
MissingPluginNode::describe(const std::list<MissingPluginNode>& nodes)
{
    QStringList lines;

    for (std::list<MissingPluginNode>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        lines.push_back( QCoreApplication::translate("NodeCollection", "%1: %2")
                         .arg( QString::fromUtf8( it->name.c_str() ) )
                         .arg(it->reason) );
    }

    return lines.join( QLatin1Char('\n') );
}

QString
PyPlugVersionNode::describe(const std::list<PyPlugVersionNode>& nodes)
{
    QStringList lines;

    for (const PyPlugVersionNode& node : nodes) {
        const QString name = QString::fromUtf8( node.name.c_str() );
        const QString id = QString::fromUtf8( node.pyPlugID.c_str() );
        if (node.askedByPythonScript) {
            lines.push_back( QCoreApplication::translate("NodeCollection", "%1 (%2): uses the installed version %3; the project's Python script asks for version %4, which is not installed.")
                             .arg(name, id).arg(node.installedVersion).arg(node.savedVersion) );
        } else if (!node.loadedFromProject) {
            lines.push_back( QCoreApplication::translate("NodeCollection", "%1 (%2): uses the installed version %3; the project, saved by a Natron older than 2.6, has version %4.")
                             .arg(name, id).arg(node.installedVersion).arg(node.savedVersion) );
        } else if (node.installedVersion < 0) {
            lines.push_back( QCoreApplication::translate("NodeCollection", "%1 (%2): uses version %3, saved in the project; the PyPlug is not installed or can't be imported.")
                             .arg(name, id).arg(node.savedVersion) );
        } else {
            lines.push_back( QCoreApplication::translate("NodeCollection", "%1 (%2): uses version %3, saved in the project; version %4 is installed.")
                             .arg(name, id).arg(node.savedVersion).arg(node.installedVersion) );
        }
    }

    return lines.join( QLatin1Char('\n') );
}

QString
PyPlugVersionNode::scriptEditorReport(const std::list<PyPlugVersionNode>& nodes)
{
    return QCoreApplication::translate("NodeCollection", "Project load: PyPlugs saved with another version than the installed one, or not installed:\n%1")
           .arg( describe(nodes) );
}

void
NodeCollectionSerialization::initialize(const NodeCollection& group)
{
    NodesList nodes;

    group.getActiveNodes(&nodes);

    _serializedNodes.clear();

    for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( !(*it)->getParentMultiInstance() && (*it)->isPartOfProject() ) {
            NodeSerializationPtr state = std::make_shared<NodeSerialization>(*it);
            _serializedNodes.push_back(state);
        }
    }
    // the Viewers of the project file, in background mode (see restoreFromSerialization())
    const std::list<NodeSerializationPtr> viewers = group.getViewersWithoutGui();
    _serializedNodes.insert( _serializedNodes.end(), viewers.begin(), viewers.end() );
}

static QString lookForFileRecursively(const QString& dirPath, const QString& filenameUnPathed)
{
    QDir d(dirPath);
    if (!d.exists()) {
        return QString();
    }
    if (d.exists(filenameUnPathed)) {
        return d.absoluteFilePath(filenameUnPathed);
    }
    QStringList subDirs = d.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
    for (QStringList::const_iterator it = subDirs.begin(); it != subDirs.end(); ++it) {
        // entryList() gives names: not relative to the current directory (#1645)
        QString ret = lookForFileRecursively(d.absoluteFilePath(*it), filenameUnPathed);
        if (!ret.isEmpty()) {
            return ret;
        }
    }
    return QString();

}

QString
NodeCollectionSerialization::findPyPlugScript(const std::string& savedModule)
{
    QString savedPath = QString::fromUtf8( savedModule.c_str() );
    //Workaround a bug introduced in Natron where we were not saving the .py extension
    if ( !savedPath.endsWith( QString::fromUtf8(".py") ) ) {
        savedPath.append( QString::fromUtf8(".py") );
    }
    const QString fileName = pyPlugFileName(savedPath);

    // the PyPlugs of this Natron first (Plugin::getPythonModule() has no .py extension)
    const PluginsMap& plugins = appPTR->getPluginsList();
    for (PluginsMap::const_iterator it = plugins.begin(); it != plugins.end(); ++it) {
        for (PluginVersionsOrdered::const_reverse_iterator itv = it->second.rbegin(); itv != it->second.rend(); ++itv) {
            const QString& module = (*itv)->getPythonModule();
            if ( !module.isEmpty() ) {
                const QString script = module + QString::fromUtf8(".py");
                if ( (QFileInfo(script).fileName() == fileName) && QFile::exists(script) ) {
                    return script;
                }
            }
        }
    }

    // a file name alone is not looked for in the current directory
    if ( !QFileInfo(savedPath).isRelative() && QFile::exists(savedPath) ) {
        return savedPath;
    }

    // search by file name: the saved path doesn't exist here (#1645)
    const QStringList natronPaths = appPTR->getAllNonOFXPluginsPaths();
    for (int i = 0; i < natronPaths.size(); ++i) {
        const QString found = lookForFileRecursively(natronPaths[i], fileName);
        if ( !found.isEmpty() ) {
            return found;
        }
    }

    return QString();
}

QString
NodeCollectionSerialization::pyPlugFileName(const QString& path)
{
    return path.mid( std::max( path.lastIndexOf( QLatin1Char('/') ), path.lastIndexOf( QLatin1Char('\\') ) ) + 1 );
}

namespace {
// The ID and version of the installed PyPlug of a node that a project saved with the module savedModule and the
// plug-in ID savedID (see NodeCollectionSerialization::findPyPlugScript()), or false if it is not found, its script
// can't be imported, or it is another PyPlug, whose script has the same file name. An empty savedID, or the Group
// plug-in ID that old projects saved for a PyPlug (see NodeSerialization::loadAfterScriptName()), takes the PyPlug
// of any ID.
bool
getInstalledPyPlug(const std::string& savedModule,
                   const std::string& savedID,
                   std::string* pluginID,
                   unsigned int* version)
{
    const QFileInfo info( NodeCollectionSerialization::findPyPlugScript(savedModule) );

    if ( !info.exists() ) {
        return false;
    }
    QString moduleName = info.fileName();
    if ( moduleName.endsWith( QString::fromUtf8(".py") ) ) {
        moduleName.chop(3);
    }
    std::string label, iconFilePath, grouping, description;
    bool isToolset;

    if ( !NATRON_PYTHON_NAMESPACE::getGroupInfos(info.path().toStdString() + '/', moduleName.toStdString(), pluginID, &label,
                                                 &iconFilePath, &grouping, &description, &isToolset, version) ) {
        return false;
    }

    return savedID.empty() || (savedID == PLUGINID_NATRON_GROUP) || (*pluginID == savedID);
}

// Whether each PyPlug that serialization saved inside it (in the Groups and PyPlugs inside it too) is installed with
// its saved version: the script of the outer PyPlug, which makes them, then makes them as they were saved
bool
nestedPyPlugsAreInstalled(const NodeSerialization& serialization)
{
    for (const NodeSerializationPtr& child : serialization.getNodesCollection()) {
        if ( !child->getPythonModule().empty() ) {
            std::string pluginID;
            unsigned int version = 0;
            if ( !getInstalledPyPlug(child->getPythonModule(), child->getPluginID(), &pluginID, &version) ||
                 (version != child->getPythonModuleVersion()) ) {
                return false;
            }
        }
        if ( !nestedPyPlugsAreInstalled(*child) ) {
            return false;
        }
    }

    return true;
}
} // anonymous namespace

bool
NodeCollectionSerialization::isMadeByInstalledScript(const NodeSerialization& serialization,
                                                     bool savedWholeGroup,
                                                     std::string* installedID,
                                                     int* installedVersion)
{
    assert( !serialization.getPythonModule().empty() );
    std::string pluginID;
    unsigned int version = 0;
    // a project saved by an older Natron: the PyPlug of that file name, as that Natron loaded it
    if ( !getInstalledPyPlug(serialization.getPythonModule(), savedWholeGroup ? serialization.getPluginID() : std::string(), &pluginID, &version) ) {
        return false;
    }
    if (installedID) {
        *installedID = pluginID;
    }
    if (installedVersion) {
        *installedVersion = (int)version;
    }
    if (!savedWholeGroup) {
        // a project saved by an older Natron, which didn't save the whole Group: the installed version, as that
        // Natron loaded it
        return true;
    }

    return (version == serialization.getPythonModuleVersion()) && nestedPyPlugsAreInstalled(serialization);
}

int
NodeCollectionSerialization::getInstalledPyPlugVersion(const std::string& savedModule,
                                                       const std::string& savedID)
{
    std::string pluginID;
    unsigned int version = 0;

    return getInstalledPyPlug(savedModule, savedID, &pluginID, &version) ? static_cast<int>(version) : -1;
}

std::string
NodeCollectionSerialization::getPluginIDForCopy(const NodeSerialization& serialization,
                                                bool* madeByScript)
{
    // a copy made by Natron 2.5 (through the system clipboard), which didn't save the whole Group: the installed
    // version, as 2.5 pasted it (#2993)
    *madeByScript = !serialization.getPythonModule().empty() &&
                    isMadeByInstalledScript(serialization, serialization.isSavedByNatron26OrLater(), nullptr, nullptr);
    if ( !serialization.getPythonModule().empty() && !*madeByScript ) {
        return PLUGINID_NATRON_GROUP;
    }

    return serialization.getPluginID();
}

bool
NodeCollectionSerialization::isScriptNodeOfSavedPlugin(const Node& node,
                                                       const NodeSerialization& saved,
                                                       const std::string& savedPluginID)
{
    return ( node.getPluginID() == savedPluginID ) &&
           ( node.isPyPlug() || ( saved.getPluginMajorVersion() < 0 ) || ( node.getMajorVersion() == saved.getPluginMajorVersion() ) );
}

NodesRestoreStatus
NodeCollectionSerialization::restoreFromSerialization(const std::list<NodeSerializationPtr> & serializedNodes,
                                                      const NodeCollectionPtr& group,
                                                      bool createNodes)
{
    NodesRestoreStatus status;
    NodeGroup* isNodeGroup = dynamic_cast<NodeGroup*>( group.get() );
    QString groupName;

    if (isNodeGroup) {
        groupName = QString::fromUtf8( isNodeGroup->getNode()->getLabel().c_str() );
    } else {
        groupName = tr("top-level");
    }
    AppInstancePtr appInst = group->getApplication();
    if (!appInst) {
        return status;
    }
    appInst->updateProjectLoadStatus( tr("Creating nodes in group: %1").arg(groupName) );
    // The source of the lines that the restore writes to the error log: the PyPlug whose script made the nodes (a project
    // load or a paste of it, which tell the same), else the project.
    const QString logSource = ( !createNodes && isNodeGroup && isNodeGroup->getNode() ) ?
                              QString::fromUtf8( isNodeGroup->getNode()->getFullyQualifiedName().c_str() ) : tr("Project");

    // A project saved by Natron 2.6 or later has every parameter of a node that has an expression, a link, or another
    // value than its default (NodeSerialization), so its saved state is the whole state of a node that the script of
    // a PyPlug made (Node::loadKnobs() with overScriptValues). Older versions didn't save a parameter with an expression
    // and the default value, and the plug-ins have parameters that they didn't have: the saved values only go over the
    // script's.
    const bool savedBy26 = !appInst->getProject()->isLoadingProjectOlderThan26();

    ///If a parent of a multi-instance node doesn't exist anymore but the children do, we must recreate the parent.
    ///Problem: we have lost the nodes connections. To do so we restore them using the serialization of a child.
    ///This map contains all the parents that must be reconnected and an iterator to the child serialization
    std::map<NodePtr, std::list<NodeSerializationPtr>::const_iterator > parentsToReconnect;
    std::list<NodeSerializationPtr> multiInstancesToRecurse;
    std::map<NodePtr, NodeSerializationPtr> createdNodes;
    for (std::list<NodeSerializationPtr>::const_iterator it = serializedNodes.begin(); it != serializedNodes.end(); ++it) {
        std::string pluginID = (*it)->getPluginID();

        if ( appPTR->isBackground() && ( (pluginID == PLUGINID_NATRON_VIEWER) || (pluginID == "Viewer") ) ) {
            // there are no Viewers in background mode: keep it, to save it with the project
            group->addViewerWithoutGui(*it);
            continue;
        }

        ///If the node is a multiinstance child find in all the serialized nodes if the parent exists.
        ///If not, create it

        // (the parent of a child of a PyPlug is the PyPlug script's)
        if ( createNodes && !(*it)->getMultiInstanceParentName().empty() ) {
            bool foundParent = false;
            for (std::list<NodeSerializationPtr>::const_iterator it2 = serializedNodes.begin();
                 it2 != serializedNodes.end(); ++it2) {
                if ( (*it2)->getNodeScriptName() == (*it)->getMultiInstanceParentName() ) {
                    foundParent = true;
                    break;
                }
            }
            if (!foundParent) {
                ///Maybe it was created so far by another child who created it so look into the nodes

                NodePtr parent = group->getNodeByName( (*it)->getMultiInstanceParentName() );
                if (parent) {
                    foundParent = true;
                }
                ///Create the parent
                if (!foundParent) {
                    CreateNodeArgs args(pluginID, group);
                    // the major of its children (#2930)
                    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, (*it)->getPluginMajorVersion(), 0);
                    args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
                    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
                    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
                    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
                    
                    NodePtr parent = appInst->createNode(args);
                    // If it failed, createNode() already reported why.
                    if (parent) {
                        try {
                            parent->setScriptName( (*it)->getMultiInstanceParentName().c_str() );
                        } catch (...) {
                        }

                        parentsToReconnect.insert( std::make_pair(parent, it) );
                    }
                }
            }
        } // if ( !(*it)->getMultiInstanceParentName().empty() ) {

        const std::string& pythonModuleAbsolutePath = (*it)->getPythonModule();
        NodePtr n;
        bool usingPythonModule = false;
        // with usingPythonModule, the version of the installed PyPlug that is used
        int pyPlugVersion = -1;
        // a PyPlug whose saved version is not the installed one, or which is not installed: reported once created
        bool hasVersionNode = false;
        PyPlugVersionNode versionNode;
        // (a PyPlug inside a PyPlug is made by the script of the outer one: it is looked up below)
        if ( createNodes && !pythonModuleAbsolutePath.empty() ) {
            const unsigned int savedVersion = (*it)->getPythonModuleVersion();
            std::string installedID;
            int installedVersion = -1;
            versionNode.pyPlugID = pluginID;
            versionNode.savedVersion = (int)savedVersion;
            // Otherwise the Group saved in the project, with its saved PyPlug ID and version (see
            // AppInstance::createNodeInternal()): "Load PyPlugs in projects from .py if possible" is off (#1646), no
            // script is found, or the script can't be imported (the saved PyPlug ID may not be registered, which would
            // drop the node and its children); or, in a project saved by Natron 2.6 or later, which has the whole
            // Group, the installed version is not the saved one, here or in a PyPlug inside it (#2950).
            if ( !appPTR->getCurrentSettings()->isLoadFromPyPlugsEnabled() ) {
                pluginID = PLUGINID_NATRON_GROUP;
            } else if ( isMadeByInstalledScript(**it, savedBy26, &installedID, &installedVersion) ) {
                pluginID = installedID;
                usingPythonModule = true;
                pyPlugVersion = installedVersion;
                // a project saved by an older Natron, with another version than the installed one
                if ( installedVersion != (int)savedVersion ) {
                    hasVersionNode = true;
                    versionNode.pyPlugID = installedID;
                    versionNode.installedVersion = installedVersion;
                }
            } else {
                pluginID = PLUGINID_NATRON_GROUP;
                versionNode.installedVersion = installedVersion;
                versionNode.loadedFromProject = true;
                if (installedVersion < 0) {
                    // (old projects saved the Group plug-in ID of a PyPlug, see NodeSerialization::loadAfterScriptName())
                    hasVersionNode = (versionNode.pyPlugID != PLUGINID_NATRON_GROUP);
                } else {
                    // the saved version may be the installed one, when a PyPlug inside it has another version
                    hasVersionNode = ( installedVersion != (int)savedVersion );
                }
            }
        } // if (!pythonModuleAbsolutePath.empty()) {

        if (!createNodes) {
            // A node inside a PyPlug, which its script made: the project's values replace the script's (loadKnobs()
            // below). It gets them after the create instance action of its plug-in, which the script ran: an OpenFX
            // plug-in is told of the values that differ from those of that action once the inputs are restored
            // (Node::recordKnobsSeenByCreateInstance(), #2796). A node that the script doesn't make (the script
            // changed, or a Python script renamed or added the node) is not created, and a node that the script now
            // makes with another plug-in or another major version of it doesn't get the saved values: the nodes of a
            // PyPlug and their connections are its script's (#2488).
            n = group->getNodeByName( (*it)->getNodeScriptName() );
            QString notRestored;
            if (!n) {
                notRestored = tr("This PyPlug's script makes no node named %1: its saved values are not restored.")
                              .arg( QString::fromUtf8( (*it)->getNodeScriptName().c_str() ) );
            } else if ( !isScriptNodeOfSavedPlugin(*n, **it, pluginID) ) {
                // (the version of a PyPlug inside it is checked below)
                notRestored = tr("This PyPlug's script makes %1 a %2 version %3 node, but a %4 version %5 node was saved: its saved values are not restored.")
                              .arg( QString::fromUtf8( (*it)->getNodeScriptName().c_str() ) )
                              .arg( QString::fromUtf8( n->getPluginID().c_str() ) )
                              .arg( n->getMajorVersion() )
                              .arg( QString::fromUtf8( pluginID.c_str() ) )
                              .arg( (*it)->getPluginMajorVersion() );
            }
            if ( !notRestored.isEmpty() ) {
                // The PyPlug changed without a new version: the node has the values of the script, as when Natron 2.5
                // loaded the project. A line in the error log (which the GUI opens, as for every line written while a
                // project loads, or a paste writes), not an error of the load. Its source is the PyPlug's node, as the
                // line is the same for a project load and a paste of the PyPlug (#3029).
                appPTR->writeToErrorLog_mt_safe(logSource, QDateTime::currentDateTime(), notRestored);
                continue;
            }
        }

        int majorVersion, minorVersion;
        if (usingPythonModule) {
            // the version of the script found at the saved path, which is the saved version, or the installed one in a
            // project saved by a Natron older than 2.6: another version of the same PyPlug may be installed too
            majorVersion = pyPlugVersion;
            minorVersion = -1;
        } else {
            majorVersion = (*it)->getPluginMajorVersion();
            minorVersion = (*it)->getPluginMinorVersion();
        }

        if (!n) {
            CreateNodeArgs args(pluginID, group);
            args.setProperty<int>(kCreateNodeArgsPropPluginVersion, majorVersion, 0);
            args.setProperty<int>(kCreateNodeArgsPropPluginVersion, minorVersion, 1);
            args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, *it);
            args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
            args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true); // also load deprecated plugins
            if (!(*it)->getMultiInstanceParentName().empty()) {
                args.setProperty<std::string>(kCreateNodeArgsPropMultiInstanceParentName, (*it)->getMultiInstanceParentName());
            }
            args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
            n = appInst->createNode(args);
            if (!n) {
                // a placeholder, which keeps the serialization: the project load keeps it or deletes it (see
                // ProjectPrivate::restoreFromSerialization())
                MissingPluginNode missing;
                missing.name = isNodeGroup ? isNodeGroup->getNode()->getFullyQualifiedName() + '.' + (*it)->getNodeScriptName() : (*it)->getNodeScriptName();
                missing.pluginID = pluginID;
                missing.pluginMajorVersion = majorVersion;
                missing.pluginMinorVersion = minorVersion;
                missing.reason = PlaceholderNode::getMissingPluginReason(pluginID, majorVersion, minorVersion);
                CreateNodeArgs placeholderArgs(PLUGINID_NATRON_PLACEHOLDER, group);
                placeholderArgs.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, *it);
                placeholderArgs.setProperty<bool>(kCreateNodeArgsPropSilent, true);
                placeholderArgs.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
                placeholderArgs.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
                n = appInst->createNode(placeholderArgs);
                if (n) {
                    missing.placeholder = n;
                    missing.name = n->getFullyQualifiedName();
                }
                QString text( tr("ERROR: The node %1 (%2 version %3.%4) cannot be created: %5.")
                              .arg( QString::fromUtf8( missing.name.c_str() ) )
                              .arg( QString::fromUtf8( pluginID.c_str() ) )
                              .arg(majorVersion).arg(minorVersion)
                              .arg(missing.reason) );
                appPTR->writeToErrorLog_mt_safe(tr("Project"), QDateTime::currentDateTime(), text);
                status.showErrorLog = true;
                status.missingPlugins.push_back(missing);
                const std::vector<std::string>& oldInputs = (*it)->getOldInputs();
                if ( n && std::any_of( oldInputs.begin(), oldInputs.end(), [](const std::string& input) { return !input.empty(); } ) ) {
                    // a project of Natron 1, which saved the inputs by index: the placeholder can't save them by
                    // label (see NodeSerialization::NodeSerialization())
                    appPTR->writeToErrorLog_mt_safe( tr("Project"), QDateTime::currentDateTime(),
                                                     tr("ERROR: The input connections of %1, saved by Natron 1, are lost when the project is saved.")
                                                     .arg( QString::fromUtf8( missing.name.c_str() ) ) );
                    status.dataLost = true;
                }
                const ProjectBeingLoadedInfo info = appInst->getProjectBeingLoadedInfo();
                if ( n && (info.vMajor >= 0) && ( (info.vMajor < 2) || ( (info.vMajor == 2) && (info.vMinor < 3) ) ) ) {
                    // Node::loadKnob() converts the parameter names and options of the plug-ins saved before 2.3
                    // (filterKnobNameCompat()); the placeholder saves them unconverted in a 2.6 project, which no
                    // longer converts them
                    appPTR->writeToErrorLog_mt_safe( tr("Project"), QDateTime::currentDateTime(),
                                                     tr("ERROR: The project was saved by Natron %1.%2: some parameters of %3 may not be restored if the project is saved and opened with the plug-in.")
                                                     .arg(info.vMajor).arg(info.vMinor)
                                                     .arg( QString::fromUtf8( missing.name.c_str() ) ) );
                    status.dataLost = true;
                }
            }
        }
        if (!n) {
            status.dataLost = true;
            continue;
        }
        const bool isPlaceholder = dynamic_cast<PlaceholderNode*>( n->getEffectInstance().get() ) != 0;
        if (isPlaceholder) {
            // it keeps its children (a Group's nodes, the tracks of a multi-instance) in its serialization
            createdNodes[n] = *it;
            continue;
        } else {
            if ( !usingPythonModule && n->getPlugin() &&
                 (n->getPlugin()->getMajorVersion() != (int)majorVersion) && ( n->getPluginID() == pluginID) ) {
                // If the node has a IOContainer don't do this check: when loading older projects that had a
                // ReadOIIO node for example in version 2, we would now create a new Read meta-node with version 1 instead
                QString text( tr("WARNING: The node %1 (%2) version %3.%4 "
                                 "was found in the script but was loaded "
                                 "with version %5.%6 instead.")
                              .arg( QString::fromUtf8( (*it)->getNodeScriptName().c_str() ) )
                              .arg( QString::fromUtf8( pluginID.c_str() ) )
                              .arg(majorVersion)
                              .arg(minorVersion)
                              .arg( n->getPlugin()->getMajorVersion() )
                              .arg( n->getPlugin()->getMinorVersion() ) );
                appPTR->writeToErrorLog_mt_safe(tr("Project"), QDateTime::currentDateTime(), text);
                // a warning: the node is loaded, and saved, with the version it has now
                status.showErrorLog = true;
            }
        }
        if ( createNodes && !usingPythonModule && !pythonModuleAbsolutePath.empty() && n->getPluginPythonModule().empty() ) {
            // An old project, which saved the Group plug-in ID of a PyPlug that can't be imported (AppInstance::setSavedGroupPyPlug()):
            // the node is a Group with the nodes saved in the project, and it would be saved without its PyPlug.
            QString text( tr("ERROR: The PyPlug %1 of the node %2 could not be found or imported (see the messages above): it was loaded as a Group with "
                             "the nodes saved in the project, and saving the project would drop the PyPlug.")
                          .arg( QString::fromUtf8( pythonModuleAbsolutePath.c_str() ) )
                          .arg( QString::fromUtf8( n->getFullyQualifiedName().c_str() ) ) );
            appPTR->writeToErrorLog_mt_safe(tr("Project"), QDateTime::currentDateTime(), text);
            status.showErrorLog = true;
            status.dataLost = true;
        }
        if (!createNodes) {
            // the values that the project saved, which replace those of the script; the decoder (encoder) of a Read
            // (Write) node, which was told of the script's values, is told of those that change, as of a user edit
            // (#2423); another OpenFX plug-in once the inputs are restored (Node::recordKnobsSeenByCreateInstance())
            n->loadSavedValuesOverScript(**it, savedBy26);
        }
        assert(n);
        if (hasVersionNode) {
            versionNode.name = n->getFullyQualifiedName();
            status.pyPlugVersions.push_back(versionNode);
        }

        createdNodes[n] = *it;

        const std::list<NodeSerializationPtr>& children = (*it)->getNodesCollection();
        if ( !children.empty() ) {
            // the nodes of a PyPlug, and those of a Group or a PyPlug inside it, are made by the script of the PyPlug
            const bool madeByScript = usingPythonModule || !createNodes;
            NodeGroup* isGrp = n->isEffectGroup();
            if ( isGrp && madeByScript && n->isPyPlug() && ( n->getMajorVersion() != (int)(*it)->getPythonModuleVersion() ) ) {
                // The installed version of the PyPlug, which is not the project's (a project saved by a Natron older
                // than 2.6, see above, or a PyPlug made by the script of another one in such a project): its nodes may not
                // be those that were saved, and the saved values would undo the changes of that version.
                if (!createNodes) {
                    PyPlugVersionNode nested;
                    nested.name = n->getFullyQualifiedName();
                    nested.pyPlugID = n->getPluginID();
                    nested.savedVersion = (int)(*it)->getPythonModuleVersion();
                    nested.installedVersion = n->getMajorVersion();
                    status.pyPlugVersions.push_back(nested);
                }
            } else if (isGrp) {
                EffectInstancePtr sharedEffect = isGrp->shared_from_this();
                NodeGroupPtr sharedGrp = std::dynamic_pointer_cast<NodeGroup>(sharedEffect);
                // the errors in the group (e.g. a child whose plug-in is missing) are errors of the project
                status |= NodeCollectionSerialization::restoreFromSerialization(children, sharedGrp, !madeByScript);
            } else {
                ///For multi-instances, wait for the group to be entirely created then load the sub-tracks in a separate loop.
                assert( n->isMultiInstance() );
                multiInstancesToRecurse.push_back(*it);
            }
        }
    } // for (std::list<NodeSerializationPtr>::const_iterator it = serializedNodes.begin(); it != serializedNodes.end(); ++it) {

    for (std::list<NodeSerializationPtr>::const_iterator it = multiInstancesToRecurse.begin(); it != multiInstancesToRecurse.end(); ++it) {
        // the tracks of a multi-instance node of a PyPlug are its script's, as the node
        status |= NodeCollectionSerialization::restoreFromSerialization( (*it)->getNodesCollection(), group, createNodes );
    }


    appInst->updateProjectLoadStatus( tr("Restoring graph links in group: %1").arg(groupName) );


    /// Connect the nodes together
    for (std::map<NodePtr, NodeSerializationPtr>::const_iterator it = createdNodes.begin(); it != createdNodes.end(); ++it) {
        if ( appPTR->isBackground() && ( it->first->isEffectViewer() ) ) {
            //ignore viewers on background mode
            continue;
        }

        ///for all nodes that are part of a multi-instance, fetch the main instance node pointer
        const std::string & parentName = it->second->getMultiInstanceParentName();
        if ( !parentName.empty() ) {
            it->first->fetchParentMultiInstancePointer();
            //Do not restore connections as we just use the ones of the parent anyway
            continue;
        }

        ///restore slave/master link if any
        const std::string & masterNodeName = it->second->getMasterNodeName();
        // a placeholder keeps its link in its serialization; it has none of the knobs of a node linked to it
        const bool isPlaceholder = dynamic_cast<PlaceholderNode*>( it->first->getEffectInstance().get() ) != 0;
        if ( !masterNodeName.empty() && !isPlaceholder ) {
            ///find such a node
            NodePtr masterNode = it->first->getApp()->getNodeByFullySpecifiedName(masterNodeName);
            if ( masterNode && dynamic_cast<PlaceholderNode*>( masterNode->getEffectInstance().get() ) ) {
                masterNode.reset();
            }

            if (!masterNode) {
                appPTR->writeToErrorLog_mt_safe( logSource, QDateTime::currentDateTime(),
                                                 tr("Cannot restore the link between %1 and %2.")
                                                 .arg( QString::fromUtf8( it->second->getNodeScriptName().c_str() ) )
                                                 .arg( QString::fromUtf8( masterNodeName.c_str() ) ) );
                status.showErrorLog = true;
                status.dataLost = true;
            } else {
                it->first->getEffectInstance()->slaveAllKnobs( masterNode->getEffectInstance().get(), true );
            }
        }

        if ( !parentName.empty() ) {
            //The parent will have connection mades for its children
            continue;
        }
        if (!createNodes) {
            // the nodes of a PyPlug are connected by its script
            continue;
        }

        const std::vector<std::string> & oldInputs = it->second->getOldInputs();
        if ( !oldInputs.empty() ) {
            /*
             * Prior to Natron v2 OpenFX effects had their inputs reversed internally
             */
            bool isOfxEffect = it->first->isOpenFXNode();

            for (U32 j = 0; j < oldInputs.size(); ++j) {
                if ( !oldInputs[j].empty() && !group->connectNodes(isOfxEffect ? oldInputs.size() - 1 - j : j, oldInputs[j], it->first) ) {
                    qDebug() << tr("Failed to connect node %1 to %2")
                                .arg( QString::fromUtf8( it->second->getNodeScriptName().c_str() ) )
                                .arg( QString::fromUtf8( oldInputs[j].c_str() ) );
                }
            }
        } else {
            const std::map<std::string, std::string>& inputs = it->second->getInputs();
            for (std::map<std::string, std::string>::const_iterator it2 = inputs.begin(); it2 != inputs.end(); ++it2) {
                if ( it2->second.empty() ) {
                    continue;
                }
                int index = it->first->getInputNumberFromLabel(it2->first);
                if (index == -1) {
                    appPTR->writeToErrorLog_mt_safe( tr("Project"), QDateTime::currentDateTime(),
                                                     tr("Could not find input named %1")
                                                     .arg( QString::fromUtf8( it2->first.c_str() ) ) );
                    // the connection is lost
                    status.showErrorLog = true;
                    status.dataLost = true;
                    continue;
                }
                if ( !it2->second.empty() && !group->connectNodes(index, it2->second, it->first) ) {
                    qDebug() << tr("Failed to connect node %1 to %2")
                                .arg( QString::fromUtf8( it->second->getNodeScriptName().c_str() ) )
                                .arg( QString::fromUtf8( it2->second.c_str() ) );
                }
            }
        }
    } // for (std::list<NodeSerializationPtr>::const_iterator it = serializedNodes.begin(); it != serializedNodes.end(); ++it) {

    // the Viewers kept in background mode follow their inputs from now on
    group->connectViewersWithoutGui();

    ///Now that the graph is setup, restore expressions
    {
        std::map<std::string, std::string> oldNewScriptNamesMapping;
        for (std::map<NodePtr, NodeSerializationPtr>::const_iterator it = createdNodes.begin(); it != createdNodes.end(); ++it) {
            if ( appPTR->isBackground() && ( it->first->isEffectViewer() ) ) {
                //ignore viewers on background mode
                continue;
            }
            it->first->storeKnobsLinks(*it->second, oldNewScriptNamesMapping);
            // restoreKnobsLinks() is called on all nodes at the end of ProjectPrivate::restoreFromSerialization()
        }
    }

    ///Also reconnect parents of multiinstance nodes that were created on the fly
    for (std::map<NodePtr, std::list<NodeSerializationPtr>::const_iterator >::const_iterator
         it = parentsToReconnect.begin(); it != parentsToReconnect.end(); ++it) {
        const std::vector<std::string> & oldInputs = (*it->second)->getOldInputs();
        if ( !oldInputs.empty() ) {
            /*
             * Prior to Natron v2 OpenFX effects had their inputs reversed internally
             */
            bool isOfxEffect = it->first->isOpenFXNode();

            for (U32 j = 0; j < oldInputs.size(); ++j) {
                if ( !oldInputs[j].empty() && !group->connectNodes(isOfxEffect ? oldInputs.size() - 1 - j : j, oldInputs[j], it->first) ) {
                    qDebug() << tr("Failed to connect node %1 to %2")
                                .arg( QString::fromUtf8( it->first->getPluginLabel().c_str() ) )
                                .arg( QString::fromUtf8( oldInputs[j].c_str() ) );
                }
            }
        } else {
            const std::map<std::string, std::string>& inputs = (*it->second)->getInputs();
            for (std::map<std::string, std::string>::const_iterator it2 = inputs.begin(); it2 != inputs.end(); ++it2) {
                if ( it2->second.empty() ) {
                    continue;
                }
                int index = it->first->getInputNumberFromLabel(it2->first);
                if (index == -1) {
                    appPTR->writeToErrorLog_mt_safe( tr("Project"), QDateTime::currentDateTime(),
                                                     tr("Could not find input named %1").arg( QString::fromUtf8( it2->first.c_str() ) ) );
                    // the connection is lost
                    status.showErrorLog = true;
                    status.dataLost = true;
                    continue;
                }
                if ( !it2->second.empty() && !group->connectNodes(index, it2->second, it->first) ) {
                    qDebug() << tr("Failed to connect node %1 to %2")
                                .arg( QString::fromUtf8( it->first->getPluginLabel().c_str() ) )
                                .arg( QString::fromUtf8( it2->second.c_str() ) );
                }
            }
        }
    }

    return status;
} // NodeCollectionSerialization::restoreFromSerialization

NATRON_NAMESPACE_EXIT
