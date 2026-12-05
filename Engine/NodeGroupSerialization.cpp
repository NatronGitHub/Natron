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
    // after the last / or \ (a path saved on Windows may use backslashes)
    const QString fileName = savedPath.mid( std::max( savedPath.lastIndexOf( QLatin1Char('/') ), savedPath.lastIndexOf( QLatin1Char('\\') ) ) + 1 );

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

NodesRestoreStatus
NodeCollectionSerialization::restoreFromSerialization(const std::list<NodeSerializationPtr> & serializedNodes,
                                                      const NodeCollectionPtr& group,
                                                      bool createNodes,
                                                      std::map<std::string, bool>* moduleUpdatesProcessed)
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

        if ( !(*it)->getMultiInstanceParentName().empty() ) {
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
        if ( !pythonModuleAbsolutePath.empty() ) {
            unsigned int savedPythonModuleVersion = (*it)->getPythonModuleVersion();
            // The path that has been saved in the project might not be corresponding on this computer.
            const QString qPyModulePath = findPyPlugScript(pythonModuleAbsolutePath);


            //This is a python group plug-in, try to find the corresponding .py file, maybe a more recent version of the plug-in exists.
            QFileInfo pythonModuleInfo(qPyModulePath);
            // "Load PyPlugs in projects from .py if possible" off, or no .py found: load the Group saved in the project (#1646)
            if ( !pythonModuleInfo.exists() || !appPTR->getCurrentSettings()->isLoadFromPyPlugsEnabled() ) {
                pluginID = PLUGINID_NATRON_GROUP;
                usingPythonModule = false;
            } else {
                std::string pythonPluginID, pythonPluginLabel, pythonIcFilePath, pythonGrouping, pythonDesc;
                unsigned int pyVersion;
                QString pythonModuleName = pythonModuleInfo.fileName();
                if ( pythonModuleName.endsWith( QString::fromUtf8(".py") ) ) {
                    pythonModuleName = pythonModuleName.remove(pythonModuleName.size() - 3, 3);
                }

                std::string stdModuleName = pythonModuleName.toStdString();
                bool istoolset;
                if ( NATRON_PYTHON_NAMESPACE::getGroupInfos(pythonModuleInfo.path().toStdString() + '/', stdModuleName, &pythonPluginID, &pythonPluginLabel, &pythonIcFilePath, &pythonGrouping, &pythonDesc, &istoolset, &pyVersion) ) {
                    if (pyVersion != savedPythonModuleVersion) {
                        std::map<std::string, bool>::iterator found = moduleUpdatesProcessed->find(stdModuleName);
                        if ( found != moduleUpdatesProcessed->end() ) {
                            if (found->second) {
                                pluginID = pythonPluginID;
                                usingPythonModule = true;
                            } else {
                                // "No" for an earlier node of this PyPlug: the Group saved in the project, as for that node
                                pluginID = PLUGINID_NATRON_GROUP;
                                usingPythonModule = false;
                            }
                        } else {
                            StandardButtonEnum rep = Dialogs::questionDialog( ( (pyVersion > savedPythonModuleVersion) ? tr("New PyPlug version") : tr("Old PyPlug version") ).toStdString(),
                                                                              ( tr("Version %1 of PyPlug \"%2\" was found in the PyPlug search path.").arg(pyVersion).arg( QString::fromUtf8( stdModuleName.c_str() ) ).toStdString() + '\n' +
                                                                                tr("This file is using version %1.").arg(savedPythonModuleVersion).toStdString() + '\n' +
                                                                               ( (pyVersion > savedPythonModuleVersion) ? tr("Would you like to use the newer version? Save the project to keep it.") : tr("Would you like to use the older version? Save the project to keep it.") ).toStdString() + '\n' +
                                                                               tr("If you click 'No', the PyPlug found in this file will be used instead.").toStdString() ),
                                                                              false,
                                                                              StandardButtons(eStandardButtonYes | eStandardButtonNo) );
                            if (rep == eStandardButtonYes) {
                                pluginID = pythonPluginID;
                                usingPythonModule = true;
                            } else {
                                pluginID = PLUGINID_NATRON_GROUP;
                                usingPythonModule = false;
                            }
                            moduleUpdatesProcessed->insert( std::make_pair(stdModuleName, rep == eStandardButtonYes) );
                        }
                    } else {
                        pluginID = pythonPluginID;
                        usingPythonModule = true;
                    }
                } else {
                    // the script can't be imported: load the Group saved in the project, as when no script is found
                    // (the saved PyPlug ID may not be registered, which would drop the node and its children)
                    pluginID = PLUGINID_NATRON_GROUP;
                    usingPythonModule = false;
                }
            }
        } // if (!pythonModuleAbsolutePath.empty()) {

        if (!createNodes) {
            ///We are in the case where we loaded a PyPlug: it probably created all the nodes in the group already but didn't
            ///load their serialization
            n = group->getNodeByName( (*it)->getNodeScriptName() );
        }

        int majorVersion, minorVersion;
        if (usingPythonModule) {
            //We already asked the user whether he/she wanted to load a newer version of the PyPlug, let the loadNode function accept it
            majorVersion = -1;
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
        if ( !usingPythonModule && !pythonModuleAbsolutePath.empty() && n->getPluginPythonModule().empty() ) {
            // The PyPlug could not be imported (AppInstance::setGroupLabelIDAndVersion()): the node is a Group with
            // the nodes saved in the project, and it would be saved without its PyPlug.
            QString text( tr("ERROR: The PyPlug %1 of the node %2 could not be found or imported (see the messages above): it was loaded as a Group with "
                             "the nodes saved in the project, and saving the project would drop the PyPlug.")
                          .arg( QString::fromUtf8( pythonModuleAbsolutePath.c_str() ) )
                          .arg( QString::fromUtf8( n->getFullyQualifiedName().c_str() ) ) );
            appPTR->writeToErrorLog_mt_safe(tr("Project"), QDateTime::currentDateTime(), text);
            status.showErrorLog = true;
            status.dataLost = true;
        }
        if (!createNodes && n) {
            // If we created the node using a PyPlug, deserialize the project too to override any modification made by the user.
            n->loadKnobs(**it);
        }
        assert(n);

        createdNodes[n] = *it;

        const std::list<NodeSerializationPtr>& children = (*it)->getNodesCollection();
        if ( !children.empty() && !usingPythonModule) {
            NodeGroup* isGrp = n->isEffectGroup();
            if (isGrp) {
                EffectInstancePtr sharedEffect = isGrp->shared_from_this();
                NodeGroupPtr sharedGrp = std::dynamic_pointer_cast<NodeGroup>(sharedEffect);
                // the errors in the group (e.g. a child whose plug-in is missing) are errors of the project
                status |= NodeCollectionSerialization::restoreFromSerialization(children, sharedGrp, !usingPythonModule, moduleUpdatesProcessed);
            } else {
                ///For multi-instances, wait for the group to be entirely created then load the sub-tracks in a separate loop.
                assert( n->isMultiInstance() );
                multiInstancesToRecurse.push_back(*it);
            }
        }
    } // for (std::list<NodeSerializationPtr>::const_iterator it = serializedNodes.begin(); it != serializedNodes.end(); ++it) {

    for (std::list<NodeSerializationPtr>::const_iterator it = multiInstancesToRecurse.begin(); it != multiInstancesToRecurse.end(); ++it) {
        status |= NodeCollectionSerialization::restoreFromSerialization( (*it)->getNodesCollection(), group, true, moduleUpdatesProcessed );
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
                appPTR->writeToErrorLog_mt_safe( tr("Project"), QDateTime::currentDateTime(),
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

        const std::vector<std::string> & oldInputs = it->second->getOldInputs();
        if ( !oldInputs.empty() ) {
            /*
             * Prior to Natron v2 OpenFX effects had their inputs reversed internally
             */
            bool isOfxEffect = it->first->isOpenFXNode();

            for (U32 j = 0; j < oldInputs.size(); ++j) {
                if ( !oldInputs[j].empty() && !group->connectNodes(isOfxEffect ? oldInputs.size() - 1 - j : j, oldInputs[j], it->first) ) {
                    if (createNodes) {
                        qDebug() << tr("Failed to connect node %1 to %2 (this is normal if loading a PyPlug)")
                                    .arg( QString::fromUtf8( it->second->getNodeScriptName().c_str() ) )
                                    .arg( QString::fromUtf8( oldInputs[j].c_str() ) );
                    }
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
                    if (createNodes) {
                        qDebug() << tr("Failed to connect node %1 to %2 (this is normal if loading a PyPlug)")
                                    .arg( QString::fromUtf8( it->second->getNodeScriptName().c_str() ) )
                                    .arg( QString::fromUtf8( it2->second.c_str() ) );
                    }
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
                    if (createNodes) {
                        qDebug() << tr("Failed to connect node %1 to %2 (this is normal if loading a PyPlug)")
                                    .arg( QString::fromUtf8( it->first->getPluginLabel().c_str() ) )
                                    .arg( QString::fromUtf8( oldInputs[j].c_str() ) );
                    }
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
                    if (createNodes) {
                        qDebug() << tr("Failed to connect node %1 to %2 (this is normal if loading a PyPlug)")
                                    .arg( QString::fromUtf8( it->first->getPluginLabel().c_str() ) )
                                    .arg( QString::fromUtf8( it2->second.c_str() ) );
                    }
                }
            }
        }
    }

    return status;
} // NodeCollectionSerialization::restoreFromSerialization

NATRON_NAMESPACE_EXIT
