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

#include "ProjectPrivate.h"

#include <algorithm>
#include <iostream>
#include <iterator> // std::size
#include <list>
#include <map>
#include <mutex>
#include <set>
#include <vector>
#include <cassert>
#include <stdexcept>
#include <sstream> // stringstream

#include <QDebug>
#include <QTimer>
#include <QDateTime>
#include <QFile>
#include <QDir>
#include <QRandomGenerator>
#include <QStringList>

#include "Global/PythonUtils.h"
#include "Global/StrUtils.h"

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GroupInput.h"
#include "Engine/Knob.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OcioParamNames.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/Project.h"
#include "Engine/ProjectLoadReport.h"
#include "Engine/ProjectSerialization.h"
#include "Engine/PythonObjectRef.h"
#include "Engine/RotoDrawableItem.h"
#include "Engine/RotoLayer.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/ViewerInstance.h"


NATRON_NAMESPACE_ENTER

NATRON_NAMESPACE_ANONYMOUS_ENTER

// Append to names, once, the name of node if it is a node of app, as the user sees it: the Write or Read node rather
// than the reader or writer it embeds.
void
appendNodeName(NodePtr node,
               const AppInstance* app,
               std::vector<std::string>* names)
{
    if ( !node || (node->getApp().get() != app) ) {
        return;
    }
    NodePtr container = node->getIOContainer();
    if (container) {
        node = container;
    }
    const std::string name = node->getFullyQualifiedName();
    if ( std::find(names->begin(), names->end(), name) == names->end() ) {
        names->push_back(name);
    }
}

// the same for the nodes whose effects are in holders
void
appendNodeNames(const std::set<KnobHolder*>& holders,
                const AppInstance* app,
                std::vector<std::string>* names)
{
    for (std::set<KnobHolder * >::const_iterator h = holders.begin(); h != holders.end(); ++h) {
        EffectInstance* effect = dynamic_cast<EffectInstance*>(*h);
        appendNodeName(effect ? effect->getNode() : NodePtr(), app, names);
    }
}

// the names of the nodes that still exist, in their order (see appendNodeName())
void
appendNodeNames(const std::vector<NodeWPtr>& nodes,
                const AppInstance* app,
                std::vector<std::string>* names)
{
    for (const NodeWPtr& node : nodes) {
        appendNodeName(node.lock(), app, names);
    }
}

// "a, b, c"
QString
joinNames(const std::vector<std::string>& names)
{
    std::string joined;
    for (std::size_t i = 0; i < names.size(); ++i) {
        joined += (i ? ", " : "") + names[i];
    }

    return QString::fromUtf8( joined.c_str() );
}

// the time of SOURCE_DATE_EPOCH, if set (Project::getSourceDateEpoch())
qint64
currentMSecsSinceEpoch()
{
    qint64 secs;
    if ( Project::getSourceDateEpoch(&secs) ) {
        return secs * 1000;
    }

    return QDateTime::currentMSecsSinceEpoch();
}

std::mutex creationClockMutex;
Project::CreationClock creationClock = currentMSecsSinceEpoch; // protected by creationClockMutex
qint64 lastCreationTime = 0; // protected by creationClockMutex

NATRON_NAMESPACE_ANONYMOUS_EXIT

qint64
ProjectPrivate::newCreationTime()
{
    std::lock_guard<std::mutex> l(creationClockMutex);
    lastCreationTime = std::max(creationClock(), lastCreationTime + 1);

    return lastCreationTime;
}

quint32
ProjectPrivate::processCacheIDTag()
{
    // (also while SOURCE_DATE_EPOCH is set: a save gives the file a tag made from the project, ProjectSerialization)
    // Not the PID: processes in containers that share a disk cache folder may have the same PID
    static const quint32 tag = QRandomGenerator::system()->generate();

    return tag;
}

bool
Project::getSourceDateEpoch(qint64* secsSinceEpoch)
{
    // read at each use: a test or a script may set it
    const QByteArray value = qgetenv("SOURCE_DATE_EPOCH").trimmed();
    if ( value.isEmpty() ) {
        return false;
    }
    bool ok = false;
    const qint64 secs = value.toLongLong(&ok);
    // a number of seconds, a time that QDateTime can hold (the spec: an integer, no sign)
    if ( !ok || (secs < 0) || (secs > Q_INT64_C(253402300799)) ) { // 9999-12-31T23:59:59Z
        // The spec says that a malformed value SHOULD make the tool fail: a warning, once per process, as a save
        // doesn't fail for it
        static std::once_flag warned;
        std::call_once(warned, [&value]() {
            std::cerr << "Warning: SOURCE_DATE_EPOCH=" << value.constData()
                      << " is not a number of seconds since 1970-01-01 00:00:00 UTC: it is ignored, and project files are not reproducible."
                      << std::endl;
        });

        return false;
    }
    *secsSinceEpoch = secs;

    return true;
}

Project::CreationClock
Project::setCreationClockForTesting(CreationClock clock)
{
    std::lock_guard<std::mutex> l(creationClockMutex);
    CreationClock previous = creationClock;
    creationClock = clock ? clock : currentMSecsSinceEpoch;

    return previous;
}

ProjectPrivate::ProjectPrivate(Project* project)
    : _publicInterface(project)
    , projectLock()
    , hasProjectBeenSavedByUser(false)
    , fileFormat(eProjectFileFormatNone)
    , ageSinceLastSave( QDateTime::fromMSecsSinceEpoch( newCreationTime() ) )
    , lastAutoSave(ageSinceLastSave) // a new project is up to date until its first change (markModified())
    , projectCreationTime(ageSinceLastSave)
    , cacheIDTag( processCacheIDTag() )
    , builtinFormats()
    , additionalFormats()
    , formatMutex()
    , envVars()
    , projectName()
    , projectPath()
    , formatKnob()
    , addFormatKnob()
    , previewMode()
    , colorSpace8u()
    , colorSpace16u()
    , colorSpace32f()
    , natronVersion()
    , originalAuthorName()
    , lastAuthorName()
    , projectCreationDate()
    , saveDate()
    , onProjectLoadCB()
    , onProjectSaveCB()
    , onProjectCloseCB()
    , onNodeCreated()
    , onNodeDeleted()
    , timeline( new TimeLine(project) )
    , autoSetProjectFormat( appPTR->getCurrentSettings()->isAutoProjectFormatEnabled() )
    , autoSetProjectFormatPendingReaders()
    , autoSetProjectFormatRetryScheduled(false)
    , isLoadingProjectMutex()
    , isLoadingProject(false)
    , isLoadingProjectInternal(false)
    , isSavingProjectMutex()
    , isSavingProject(false)
    , isSavingProjectCond()
    , savingProjectThread(0)
    , waitingSaves(0)
    , resetCount(0)
    , autoSaveTimer( new QTimer() )
    , projectClosing(false)
    , resetting(false)
    , tlsData( new TLSHolder<Project::ProjectTLSData>() )

{
    autoSaveTimer->setSingleShot(true);
}

// The links, aliases and expressions of the other nodes to the parameters of node, which the load deletes (its plug-in
// is missing): they are written to the log. Deleting the node unlinks them, with their values, and makes the
// expressions invalid (Node::deactivate()), as a node deleted in the node graph does. Node::deactivate() keeps those of
// the node's parent Group (for undo): the deletion of the load can't be undone, and a link to a deleted node would be
// saved without its node, so that the project would not load again. They are unlinked here.
static void
unlinkDependentsOfDeletedNode(const NodePtr& node)
{
    const NodeGroup* parentGroup = dynamic_cast<const NodeGroup*>( node->getGroup().get() );
    const KnobsVec& knobs = node->getKnobs();

    for (KnobsVec::const_iterator k = knobs.begin(); k != knobs.end(); ++k) {
        KnobI::ListenerDimsMap listeners;
        (*k)->getListeners(listeners);
        for (KnobI::ListenerDimsMap::const_iterator it = listeners.begin(); it != listeners.end(); ++it) {
            const KnobIPtr listener = it->first.lock();
            // (a parameter of a Roto shape has no holder: its expressions are its Roto node's)
            EffectInstance* effect = listener ? dynamic_cast<EffectInstance*>( listener->getExpressionHolder() ) : 0;
            const NodePtr listenerNode = effect ? effect->getNode() : NodePtr();
            if ( !listenerNode || (listenerNode == node) ) {
                continue;
            }
            if ( parentGroup && (effect == parentGroup) ) {
                node->unlinkListenerOfDeletedKnob(effect, listener, *k, /*recordForActivate=*/false);
            }
            // a parameter of a Roto shape: the shape's name too (main thread, as the load)
            std::string listenerName = listener->getName();
            std::string itemName;
            if ( listener->getExpressionItemScriptName(&itemName) ) {
                listenerName = itemName + '.' + listenerName;
            }
            appPTR->writeToErrorLog_mt_safe( ProjectPrivate::tr("Project"), QDateTime::currentDateTime(),
                                             ProjectPrivate::tr("Warning: %1.%2 depended on %3.%4, whose node was deleted: its link is removed, or its expression is invalid.")
                                             .arg( QString::fromUtf8( listenerNode->getFullyQualifiedName().c_str() ),
                                                   QString::fromUtf8( listenerName.c_str() ),
                                                   QString::fromUtf8( node->getFullyQualifiedName().c_str() ),
                                                   QString::fromUtf8( (*k)->getName().c_str() ) ) );
        }
    }
}

bool
ProjectPrivate::isSavedUnderBlenderOcioConfig(const ProjectSerialization& obj) const
{
    for (const KnobSerializationPtr& k : obj.getProjectKnobsValues()) {
        if ( k->getName() != envVars->getName() ) {
            continue;
        }
        KnobStringBase* saved = dynamic_cast<KnobStringBase*>( k->getKnob().get() );
        if (!saved) {
            break;
        }
        std::list<std::vector<std::string> > table;
        envVars->decodeFromKnobTableFormat(saved->getValue(), &table);
        for (const std::vector<std::string>& row : table) {
            if ( (row.size() >= 2) && (row[0] == NATRON_OCIO_ENV_VAR_NAME) ) {
                return Natron25OcioRoles::isBlenderConfigFolder(row[1]);
            }
        }
        break;
    }

    return true;
}

// The role names of the blender configuration that Project::restoreNatron25OcioColorSpace() replaced while a project
// saved by Natron 2.5 or earlier under that configuration loaded: one message for all of them, and a warning for the
// colorspaces that the configuration of the nodes doesn't have, which the plug-ins report as missing. The project is
// marked modified: saved, it keeps the colorspaces. projectName: the file, which the warning names (in a Precomp, it
// goes to the main project's window).
void
ProjectPrivate::reportNatron25OcioRoleChanges(const QString& projectName)
{
    assert(natron25OcioRoles);
    {
        QMutexLocker l(&projectLock);
        ageSinceLastSave = QDateTime();
    }
    const QString config = natron25OcioRoles->getConfigFile();
    QStringList changes, missing;
    for (const Natron25OcioRoleChange& change : natron25OcioRoleChanges) {
        const QString line = tr("%1: %2 -> %3").arg( QString::fromUtf8( change.param.c_str() ), QString::fromUtf8( change.role.c_str() ),
                                                     QString::fromUtf8( change.colorspace.c_str() ) );
        changes << line;
        if (!change.inConfig) {
            missing << line;
        }
    }
    _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Project load (%4): the colorspaces that %1 2.5 or earlier saved as roles of its "
                                                                  "blender OpenColorIO configuration, which the configuration in use (%2) gives "
                                                                  "other colorspaces, now name the colorspaces of these roles in blender (the project "
                                                                  "is marked modified): %3")
                                                               .arg( QString::fromUtf8(NATRON_APPLICATION_NAME), config, changes.join( QString::fromUtf8(", ") ),
                                                                     projectName ).toStdString() );
    if ( !missing.empty() ) {
        // the remedy of the note at the end of the load (reportOcioConfigOfLoadedProject()): the project's own
        // configuration, unless the OCIO environment variable at startup overrides it
        QString remedy;
        if ( appPTR->getCurrentSettings()->getOcioEnvAtStartup().isEmpty() ) {
            remedy = tr("set the OpenColorIO Configuration of the LUT page of the Project Settings to the config.ocio file of "
                        "its blender folder, and save the project; then restart %1 and open the project again.");
        } else {
            remedy = tr("restart %1 with the OCIO environment variable, which overrides the configuration of the project, "
                        "set to the config.ocio file of its blender folder, and open the project again.");
        }
        Dialogs::warningDialog( "OpenColorIO",
                                tr("The project %4 was saved by %1 2.5 or earlier under the blender OpenColorIO configuration, the "
                                   "default of these versions. These colorspaces that it used have no equivalent in the "
                                   "configuration in use (%2), and their nodes report them as missing: %3\n"
                                   "Choose other colorspaces in these nodes, or download and unzip %5, and %6")
                                .arg( QString::fromUtf8(NATRON_APPLICATION_NAME), config, missing.join( QString::fromUtf8(", ") ), projectName,
                                      Settings::getBlenderOcioConfigUrl(), remedy.arg( QString::fromUtf8(NATRON_APPLICATION_NAME) ) ).toStdString() );
        // the note at the end of the load says the same (reportOcioConfigOfLoadedProject()): one warning
        ocioConfigWarnedOfNatron25Roles = true;
    }
}

NodesRestoreStatus
ProjectPrivate::restoreFromSerialization(const ProjectSerialization & obj,
                                         const QString& name,
                                         const QString& path)
{
    /*1st OFF RESTORE THE PROJECT KNOBS*/
    NodesRestoreStatus status;
    // filled while the nodes are created (Project::notifyValuesChangedByCreateInstance()), listed below
    createInstanceChangedNodes.clear();
    createInstanceAnimatedNotSetNodes.clear();
    // filled while the nodes are created (Project::restoreNatron25OcioColorSpace()), reported below
    natron25OcioRoles.reset();
    natron25OcioRoleChanges.clear();
    // filled while the nodes are created (Project::noteLoadedOcioColorSpace()), read at the end of the load
    loadedOcioColorSpaces.clear();
    // before the [OCIO] project path is set to the configuration in use, below
    natron25SavedUnderBlender = _publicInterface->isLoadingProjectOlderThan26() && isSavedUnderBlenderOcioConfig(obj);
    bool pyPlugsUpdated = false; // a PyPlug of the file has the installed version, not the saved one
    std::vector<std::string> linksErrors;
    {
        CreatingNodeTreeFlag_RAII creatingNodeTreeFlag( _publicInterface->getApp() );

        {
            QMutexLocker l(&projectLock);
            projectCreationTime = QDateTime::fromMSecsSinceEpoch( obj.getCreationDate() );
            cacheIDTag = obj.getCacheIDTag();
        }

        _publicInterface->getApp()->updateProjectLoadStatus( tr("Restoring project settings...") );

        /*we must restore the entries in the combobox before restoring the value*/
        std::vector<ChoiceOption> entries;

        for (std::list<Format>::const_iterator it = builtinFormats.begin(); it != builtinFormats.end(); ++it) {
            QString formatStr = ProjectPrivate::generateStringFromFormat(*it);
            if ( !it->getName().empty() ) {
                entries.push_back( ChoiceOption(it->getName(), formatStr.toStdString(), "") );
            } else {
                entries.push_back( ChoiceOption( formatStr.toStdString() ) );
            }
        }

        const std::list<Format> & objAdditionalFormats = obj.getAdditionalFormats();
        for (std::list<Format>::const_iterator it = objAdditionalFormats.begin(); it != objAdditionalFormats.end(); ++it) {
            QString formatStr = ProjectPrivate::generateStringFromFormat(*it);
            if ( !it->getName().empty() ) {
                entries.push_back( ChoiceOption(it->getName(), formatStr.toStdString(), "") );
            } else {
                entries.push_back( ChoiceOption( formatStr.toStdString() ) );
            }
        }
        {
            QMutexLocker k(&formatMutex);
            additionalFormats = objAdditionalFormats;
            autoSetProjectFormat = false;
        }

        formatKnob->populateChoices(entries);

        const std::list<KnobSerializationPtr> & projectSerializedValues = obj.getProjectKnobsValues();
        const std::vector<KnobIPtr> & projectKnobs = _publicInterface->getKnobs();

        /// 1) restore project's knobs.
        for (U32 i = 0; i < projectKnobs.size(); ++i) {
            ///try to find a serialized value for this knob
            for (std::list<KnobSerializationPtr>::const_iterator it = projectSerializedValues.begin(); it != projectSerializedValues.end(); ++it) {
                if ( (*it)->getName() == projectKnobs[i]->getName() ) {
                    ///EDIT: Allow non persistent params to be loaded if we found a valid serialization for them
                    //if ( projectKnobs[i]->getIsPersistent() ) {

                    KnobChoice* isChoice = dynamic_cast<KnobChoice*>( projectKnobs[i].get() );
                    if (isChoice) {
                        const TypeExtraData* extraData = (*it)->getExtraData();
                        const ChoiceExtraData* choiceData = dynamic_cast<const ChoiceExtraData*>(extraData);
                        assert(choiceData);
                        if (choiceData) {
                            KnobChoice* choiceSerialized = dynamic_cast<KnobChoice*>( (*it)->getKnob().get() );
                            assert(choiceSerialized);
                            if (choiceSerialized) {
                                std::string optionID = choiceData->_choiceString;
                                // first, try to get the id the easy way ( see choiceMatch() )
                                int id = isChoice->choiceRestorationId(choiceSerialized, optionID);
                                if ( optionID.empty() && (isChoice == formatKnob.get()) ) {
                                    // a format saved without its label, as only Natron 0.9 saved it: its index is in
                                    // the built-in formats of then, the ones of before Natron 2.2
                                    const ProjectBeingLoadedInfo& info = _publicInterface->getApp()->getProjectBeingLoadedInfo();
                                    if ( (info.vMajor < 2) || ( (info.vMajor == 2) && (info.vMinor < 2) ) ) {
                                        id = formatIndexFromBefore22( choiceSerialized->getValue() );
                                    }
                                }
//#pragma message WARN("TODO: choice id filters")
                                //if (id < 0) {
                                //    // no luck, try the filters
                                //    filterKnobChoiceOptionCompat(getPluginID(), serialization.getPluginMajorVersion(), serialization.getPluginMinorVersion(), projectInfos.vMajor, projectInfos.vMinor, projectInfos.vRev, serializedName, &optionID);
                                //    id = isChoice->choiceRestorationId(choiceSerialized, optionID);
                                //}
                                isChoice->choiceRestoration(choiceSerialized, optionID, id, std::vector<std::string>(), choiceData->_keyframeChoiceStrings);
                            }
                        }
                    } else {
                        const KnobIPtr& knob = projectKnobs[i];
                        loadKnobWithCallbackRule(*knob, **it, [&knob, &it]() {
                            knob->clone( (*it)->getKnob() );
                        });
                    }
                    //}
                    break;
                }
            }
            if (projectKnobs[i] == envVars) {
                ///For eAppTypeBackgroundAutoRunLaunchedFromGui don't change the project path since it is controlled
                ///by the main GUI process.
                ///An empty path (the auto-save of an untitled project): the project has no folder yet (#1900).
                if ( !path.isEmpty() && (appPTR->getAppType() != AppManager::eAppTypeBackgroundAutoRunLaunchedFromGui) ) {
                    autoSetProjectDirectory(path);
                }
                _publicInterface->onOCIOConfigPathChanged(appPTR->getOCIOConfigPath(), false);
            } else if (projectKnobs[i] == natronVersion) {
                std::string v = natronVersion->getValue();
                if (v == "Natron v1.0.0") {
                    _publicInterface->getApp()->setProjectWasCreatedWithLowerCaseIDs(true);
                }
            }
        }

        // A project saved by Natron 2.5 or earlier has no "Natron 2.5 Alpha to Color": it converts alpha-only images as
        // they did. A project saved by 2.6 without it has the default; one with it got its value above.
        if ( std::none_of( projectSerializedValues.begin(), projectSerializedValues.end(),
        [this](const KnobSerializationPtr & k) { return k->getName() == natron25AlphaToColor->getName(); } ) ) {
            natron25AlphaToColor->setValue( _publicInterface->isLoadingProjectOlderThan26() );
            // set while the project loads, the value doesn't update whether it differs from the default, which
            // tells whether the project saves it
            natron25AlphaToColor->computeHasModifications();
        }

        // the OpenColorIO configuration of the project, which its nodes read when they are made
        _publicInterface->applyOcioConfigOfLoadedProject();

        /// 2) restore the timeline
        timeline->seekFrame(obj.getCurrentTime(), false, 0, eTimelineChangeReasonOtherSeek);


        /// 3) Restore the nodes

        status = NodeCollectionSerialization::restoreFromSerialization(obj.getNodesSerialization().getNodesSerialization(),
                                                                       _publicInterface->shared_from_this(), true);
        // the PyPlugs whose installed version is used, not the saved one: projects saved by a Natron older than 2.6
        pyPlugsUpdated = std::any_of( status.pyPlugVersions.begin(), status.pyPlugVersions.end(),
        [](const PyPlugVersionNode & node) { return !node.loadedFromProject; } );
        if ( !status.pyPlugVersions.empty() && _publicInterface->getApp()->isBackground() ) {
            // a message, as for the other changes of the load (see below), not an entry of the error log; the GUI
            // lists them in the report of the load (AppInstance::showPluginVersionsReport()), in the Script Editor too
            _publicInterface->getApp()->appendPlainTextToScriptEditor( PyPlugVersionNode::scriptEditorReport(status.pyPlugVersions).toStdString() );
        }

        // restore the Knob links stored in the Knobs during NodeCollectionSerialization::restoreFromSerialization(),
        // before the placeholders are deleted below: the links to them are then removed as when a node is deleted
        {
            NodesList allNodes; // released before the deletion
            const std::map<std::string, std::string> oldNewScriptNamesMapping;
            _publicInterface->getNodes_recursive(allNodes, false);
            for (NodesList::iterator n = allNodes.begin(); n != allNodes.end(); ++n) {
                // find all KnobIs in the node, restore links
                std::vector<KnobIPtr> knobs = (*n)->getKnobs(); // copy the knobs vector
                for (std::vector<KnobIPtr>::iterator k = knobs.begin(); k != knobs.end(); ++k) {
                    // Even if there are links errors, do our best to restore the project, then display an error dialog.
                    try {
                        (*k)->restoreLinks(allNodes, oldNewScriptNamesMapping, true); // error if links cannot be restored
                    } catch (const std::exception& e) {
                        linksErrors.push_back( e.what() );
                    }
                }
            }
        }

        // the nodes whose plug-in is missing or unsupported are placeholders: keep them, delete them, or fail (#2134)
        if ( !status.missingPlugins.empty() ) {
            const QString file = path + name;
            bool listShown = false;
            const MissingPluginsActionEnum action = missingPluginsAction ? *missingPluginsAction :
                                                    _publicInterface->getApp()->chooseMissingPluginsAction(file, status.missingPlugins, &listShown);
            const QString list = MissingPluginNode::describe(status.missingPlugins);
            switch (action) {
            case eMissingPluginsActionPlaceholder:
                // nothing is lost: saving the project writes them back
                appPTR->writeToErrorLog_mt_safe( tr("Project"), QDateTime::currentDateTime(),
                                                 tr("These nodes are placeholders, which keep their parameters, and are disabled (they pass their input through):\n%1").arg(list) );
                break;
            case eMissingPluginsActionDelete:
                for (std::list<MissingPluginNode>::const_iterator it = status.missingPlugins.begin(); it != status.missingPlugins.end(); ++it) {
                    if ( NodePtr placeholder = it->placeholder.lock() ) {
                        unlinkDependentsOfDeletedNode(placeholder);
                        placeholder->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
                    }
                }
                appPTR->writeToErrorLog_mt_safe( tr("Project"), QDateTime::currentDateTime(),
                                                 tr("These nodes were deleted:\n%1").arg(list) );
                status.dataLost = true;
                break;
            case eMissingPluginsActionFail:
            default:
                throw MissingPluginsError( tr("%1 has nodes whose plug-in is missing or unsupported on this machine:\n%2\n"
                                              "To load it anyway, delete these nodes or replace them with placeholder nodes, "
                                              "which keep their parameters and are disabled: see the --missing-plugins option of %3Renderer, "
                                              "or the missingPlugins argument of App.loadProject().")
                                           .arg(file, list, QString::fromUtf8(NATRON_APPLICATION_NAME)).toStdString(),
                                           listShown );
            }
        }

        _publicInterface->getApp()->updateProjectLoadStatus( tr("Restoring graph stream preferences...") );
    } // CreatingNodeTreeFlag_RAII creatingNodeTreeFlag(_publicInterface->getApp());

    // The nodes, their links and their expressions are restored. The refresh of the input-related data and the
    // "inputs restored" actions below each ask for the RoD of the tree upstream, so that a node whose RoD fails (a Read
    // without its file) was asked again, through the whole chain above, by each effect downstream of it: O(n^2) for a
    // chain of n effects (#1850). The RoD failures are remembered during each of these two steps, and forgotten
    // after it: the metadata, which the key of a failure doesn't include, is refreshed by the first step, and the
    // first request after the load asks again (the file may be there now).
    {
        RoDFailureScope rodFailures;
        _publicInterface->forceComputeInputDependentDataOnAllTrees();
    }

    // All the nodes, links and input connections are restored and the clip preferences computed: tell the effects
    // that their inputs are connected, before anything is rendered (#1107, see OfxEffectInstance::onInputsRestoredAfterProjectLoad()),
    // upstream nodes first, with the render thread storage set once per tree (AppInstance::notifyInputsRestored()).
    // The knob changed handlers aren't called while the project is loading (KnobHolder::endChanges()), and the knobs
    // age isn't incremented: if a knob that affects the render or the metadata changed in an action, give its node,
    // and the nodes whose links or expressions follow it, a new age (hence a new hash, so that no image cached for
    // the old values is used), and refresh their input related data (clip preferences, metadata) and those of their
    // outputs. Their hashes changed: the render thread storage is set again for the next action. Display-only knobs,
    // which many plug-ins set from their inputs (e.g. the info parameters of WriteFFmpeg), are neither saved nor
    // rendered: they change nothing. If a saved knob changed, the values the project has are not the saved ones: the
    // project is marked as modified, and the nodes are listed in the Script Editor (stdout in background mode).
    std::vector<std::string> changedDuringLoad; // the nodes whose saved values changed, in the order of the changes
    std::vector<std::string> animatedNotSet; // the nodes whose saved animated values a plug-in tried to set
    // first the changes that the plug-ins made in their create instance actions, which come after the saved values
    // too (Project::notifyValuesChangedByCreateInstance(), #2705): their nodes have their new age already
    {
        const AppInstance* app = _publicInterface->getApp().get();
        appendNodeNames(createInstanceChangedNodes, app, &changedDuringLoad);
        appendNodeNames(createInstanceAnimatedNotSetNodes, app, &animatedNotSet);
        createInstanceChangedNodes.clear();
        createInstanceAnimatedNotSetNodes.clear();
    }
    {
        RoDFailureScope rodFailures; // see above
        const AppInstancePtr app = _publicInterface->getApp();
        NodesList nodes;
        _publicInterface->getNodes_recursive(nodes, true);
        // what the plug-ins changed (recorded): the nodes listed, and those whose render or metadata changed given a new
        // age and refreshed
        const auto handle = [&app, &changedDuringLoad, &animatedNotSet](const KnobHolder::ValueChanges & changes) {
            appendNodeNames(changes.persistent, app.get(), &changedDuringLoad);
            appendNodeNames(changes.animatedNotSet, app.get(), &animatedNotSet);
            for (std::set<KnobHolder * >::const_iterator h = changes.significant.begin(); h != changes.significant.end(); ++h) {
                EffectInstance* effect = dynamic_cast<EffectInstance*>(*h);
                NodePtr changed = effect ? effect->getNode() : NodePtr();
                if ( changed && (changed->getApp() == app) ) {
                    changed->incrementKnobsAge();
                    changed->forceRefreshAllInputRelatedData();
                }
            }
        };
        app->notifyInputsRestored(nodes, [&handle](const NodePtr & node) {
            KnobHolder::ValueChanges changes;
            {
                KnobHolder::ValueChangesRecorder recorder(&changes);
                node->onInputsRestoredAfterProjectLoad();
            }
            handle(changes);

            return !changes.significant.empty();
        });
        // the load has finished: the menus restored by index don't need their saved option any more. A menu that loses
        // the missing option that the load appended gets another value, which the plug-in is told of: what the plug-in
        // changes then is handled as above (what the load end restores is not recorded, Node::forgetSavedChoiceOptions())
        KnobHolder::ValueChanges changes;
        {
            KnobHolder::ValueChangesRecorder recorder(&changes);
            for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
                (*it)->forgetSavedChoiceOptions();
            }
        }
        handle(changes);
    }

    QDateTime time = QDateTime::currentDateTime();
    _publicInterface->setAutoSetProjectFormatEnabled(false);
    projectName->setValue( name.toStdString() );
    projectPath->setValue( path.toStdString() );
    {
        // (the stamps are protected by projectLock: see markModified())
        QMutexLocker l(&projectLock);
        hasProjectBeenSavedByUser = true;
        ageSinceLastSave = time;
        lastAutoSave = time;
        if ( !changedDuringLoad.empty() || pyPlugsUpdated ) {
            // modified, as after loading an auto-save (see Project::loadProjectInternal() and
            // Project::isSaveUpToDate())
            ageSinceLastSave = QDateTime();
        }
    }
    if ( !changedDuringLoad.empty() ) {
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Project load: plug-ins changed parameter values in: %1 (the project is marked modified)")
                                                                   .arg( joinNames(changedDuringLoad) ).toStdString() );
    }
    if (pyPlugsUpdated) {
        // Loading never writes the file (a test run, or a user who only looks at an old project, would change it):
        // the project is modified (above), and the user saves it (or not) to keep the updated PyPlugs
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Project load: the project uses the updated PyPlugs (the project is marked modified): save it to keep them.").toStdString() );
    }
    if ( !animatedNotSet.empty() ) {
        // no keyframe is set while a project is loading (Knob<T>::setValue()): the animation is kept
        _publicInterface->getApp()->appendPlainTextToScriptEditor( tr("Project load: plug-ins tried to change animated parameters, which keep their animation, in: %1")
                                                                   .arg( joinNames(animatedNotSet) ).toStdString() );
    }
    if ( !natron25OcioRoleChanges.empty() ) {
        reportNatron25OcioRoleChanges( path.isEmpty() ? name : QDir(path).filePath(name) );
    }
    _publicInterface->getApp()->setProjectWasCreatedWithLowerCaseIDs(false);

    if (obj.getVersion() < PROJECT_SERIALIZATION_REMOVES_TIMELINE_BOUNDS) {
        _publicInterface->recomputeFrameRangeFromReaders();
    }

    // Even if there are links errors, do our best to restore the project, then display an error dialog.
    if ( !linksErrors.empty() ) {
        const char* const delim = "\n";

        std::ostringstream imploded;
        std::copy(linksErrors.begin(), linksErrors.end(),
                  std::ostream_iterator<std::string>(imploded, delim));
        throw std::runtime_error( imploded.str() );
    }

    return status;
} // restoreFromSerialization

// The built-in formats before Natron 2.2, which added HD_720, UHD_4K, 2K_DCP and 4K_DCP among them
// (AppManagerPrivate::loadBuiltinFormats()); the other formats of the menu came after them, as now
constexpr const char* builtinFormatsBefore22[] = {
    "PC_Video", "NTSC", "PAL", "HD", "NTSC_16:9", "PAL_16:9", "1K_Super_35(full-ap)", "1K_Cinemascope",
    "2K_Super_35(full-ap)", "2K_Cinemascope", "4K_Super_35(full-ap)", "4K_Cinemascope",
    "square_256", "square_512", "square_1K", "square_2K",
};
constexpr int nBuiltinFormatsBefore22 = static_cast<int>( std::size(builtinFormatsBefore22) );
constexpr int builtinFormatsAddedIn22 = 4;

int
ProjectPrivate::formatIndexFromBefore22(int savedIndex) const
{
    if (savedIndex < 0) {
        return -1;
    }
    if (savedIndex >= nBuiltinFormatsBefore22) {
        const int index = savedIndex + builtinFormatsAddedIn22;
        QMutexLocker l(&formatMutex);

        return ( index < static_cast<int>( builtinFormats.size() + additionalFormats.size() ) ) ? index : -1;
    }
    int i = 0;
    for (std::list<Format>::const_iterator it = builtinFormats.begin(); it != builtinFormats.end(); ++it, ++i) {
        if (it->getName() == builtinFormatsBefore22[savedIndex]) {
            return i;
        }
    }

    return -1;
}

bool
ProjectPrivate::findFormat(int index,
                           Format* format) const
{
    if ( index >= (int)( builtinFormats.size() + additionalFormats.size() ) ) {
        return false;
    }

    int i = 0;
    if ( index >= (int)builtinFormats.size() ) {
        ///search in the additional formats
        index -= builtinFormats.size();

        for (std::list<Format>::const_iterator it = additionalFormats.begin(); it != additionalFormats.end(); ++it) {
            if (i == index) {
                assert( !it->isNull() );
                *format = *it;

                return true;
            }
            ++i;
        }
    } else {
        ///search in the builtins formats
        for (std::list<Format>::const_iterator it = builtinFormats.begin(); it != builtinFormats.end(); ++it) {
            if (i == index) {
                assert( !it->isNull() );
                *format = *it;

                return true;
            }
            ++i;
        }
    }

    return false;
}

void
ProjectPrivate::autoSetProjectDirectory(const QString& path)
{
    // a root keeps its separator: without it, "/" would leave [Project] empty, as in an unsaved project, and "D:/"
    // would be the current folder of drive D
    const std::string pathCpy = StrUtils::withoutTrailingSeparators( path.toStdString() );
    std::string env;
    try {
        env = envVars->getValue();
    } catch (...) {
        // ignore
    }

    std::list<std::vector<std::string> > table;
    envVars->decodeFromKnobTableFormat(env, &table);

    ///If there was already a OCIO variable, update it, otherwise create it
    bool foundProject = false;
    for (std::list<std::vector<std::string> >::iterator it = table.begin(); it != table.end(); ++it) {
        if ( (*it)[0] == NATRON_PROJECT_ENV_VAR_NAME ) {
            (*it)[1] = pathCpy;
            foundProject = true;
            break;
        }
    }
    if (!foundProject) {
        std::vector<std::string> vec(2);
        vec[0] = NATRON_PROJECT_ENV_VAR_NAME;
        vec[1] = pathCpy;
        table.push_back(vec);
    }


    std::string newEnv = envVars->encodeToKnobTableFormat(table);
    if (env != newEnv) {
        if ( appPTR->getCurrentSettings()->isAutoFixRelativeFilePathEnabled() ) {
            _publicInterface->fixRelativeFilePaths(NATRON_PROJECT_ENV_VAR_NAME, pathCpy, false);
        }
        // the folder of the project file, which the save or the load that sets it knows: not a change of the project
        const KnobHolder::UnchangedValuesScope unchanged( envVars.get() );
        envVars->setValue(newEnv);
    }
}

std::string
ProjectPrivate::runOnProjectSaveCallback(const std::string& filename,
                                         bool autoSave)
{
    bool nameOnly = false;
    std::string onProjectSave = _publicInterface->getOnProjectSaveCB(&nameOnly);

    if ( !onProjectSave.empty() ) {
        std::vector<std::string> args;
        std::string error;
        try {
            NATRON_PYTHON_NAMESPACE::getFunctionArguments(onProjectSave, &error, &args, nameOnly);
        } catch (const std::exception& e) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor( std::string("Failed to get signature of onProjectSave callback: ")
                                                                       + e.what() );

            return filename;
        }

        if ( !error.empty() ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to get signature of onProjectSave callback: " + error);

            return filename;
        } else {
            std::string signatureError;
            signatureError.append("The on project save callback supports the following signature(s):\n");
            signatureError.append("- callback(filename,app,autoSave)");
            if ( (args.size() != 3) || (args[0] != "filename") || (args[1] != "app") || (args[2] != "autoSave") ) {
                _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onProjectSave callback: " + signatureError);

                return filename;
            }
            std::string appID = _publicInterface->getApp()->getAppIDString();
            std::stringstream ss;
            // the file name as a literal: quotes and backslashes in it are part of the name, not code (#2785)
            ss << "ret = " << onProjectSave << "("
               << NATRON_PYTHON_NAMESPACE::pythonStringLiteral( QString::fromUtf8( filename.c_str() ) ).toStdString() << ","
               << appID << ",";
            if (autoSave) {
                ss << "True)\n";
            } else {
                ss << "False)\n";
            }

            onProjectSave = ss.str();
            std::string err;
            std::string output;
            // The callback's result goes into a dictionary of its own, not into __main__, and it is read in the same
            // GIL hold: an auto-save runs this on a worker thread while the main thread runs Python, which may set or
            // delete a ret variable of __main__ (e.g. getGroupInfos() when a PyPlug is created), and Python switches
            // threads between the statements of a script, so that the ret read below could be the other script's, or
            // deleted by it. The app variable is still set in __main__, where the callback, as in Natron 2.5, finds it.
            PythonGILLocker pgl;
            const std::string appAssignment = _publicInterface->getApp()->getAppVariableAssignment();
            if ( !appAssignment.empty() && !NATRON_PYTHON_NAMESPACE::interpretPythonScript(appAssignment, &err, nullptr) ) {
                _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to run onProjectSave callback: " + err);

                return filename;
            }
            PythonObjectRef locals( PyDict_New() );
            if ( !locals.get() ) {
                PyErr_Clear();

                return filename;
            }
            if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript( onProjectSave, &err, &output, nullptr, locals.get() ) ) {
                _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to run onProjectSave callback: " + err);

                return filename;
            }
            if ( !output.empty() ) {
                _publicInterface->getApp()->appendPlainTextToScriptEditor(output);
            }
            PyObject* ret = PyDict_GetItemString( locals.get(), "ret" ); // a borrowed reference; never null, since the script bound it
            // The callback returns the file name to save to. Anything else (None, from a callback without a return
            // statement) was taken as the file name "(not a string)", which PyStringToStdString() gives, and the project
            // was saved to that file in the current directory: it is saved under its own name.
            if ( !ret || ( !PyUnicode_Check(ret) && !PyBytes_Check(ret) ) ) {
                _publicInterface->getApp()->appendPlainTextToScriptEditor( std::string("The onProjectSave callback returned ")
                                                                           + ( ret ? Py_TYPE(ret)->tp_name : "nothing" )
                                                                           + ", not a file name: the project is saved to " + filename );

                return filename;
            }

            return NATRON_PYTHON_NAMESPACE::PyStringToStdString(ret);
        }
    }

    return filename;
} // ProjectPrivate::runOnProjectSaveCallback

void
ProjectPrivate::runOnProjectCloseCallback()
{
    // In interpreter mode (-t), the callback ran from the atexit hook of
    // launchPythonInterpreter(), before Py_Main() finalized Python (#1253).
    if ( !Py_IsInitialized() ) {
        return;
    }
    bool nameOnly = false;
    std::string onProjectClose = _publicInterface->getOnProjectCloseCB(&nameOnly);

    if ( !onProjectClose.empty() ) {
        std::vector<std::string> args;
        std::string error;
        try {
            NATRON_PYTHON_NAMESPACE::getFunctionArguments(onProjectClose, &error, &args, nameOnly);
        } catch (const std::exception& e) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor( std::string("Failed to get signature of onProjectClose callback: ")
                                                                       + e.what() );

            return;
        }

        if ( !error.empty() ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to get signature of onProjectClose callback: " + error);

            return;
        }

        std::string signatureError;
        signatureError.append("The on project close callback supports the following signature(s):\n");
        signatureError.append("- callback(app)");
        if ( (args.size() != 1) || (args[0] != "app") ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onProjectClose callback: " + signatureError);

            return;
        }
        std::string appID = _publicInterface->getApp()->getAppIDString();
        const std::string script = _publicInterface->getApp()->getAppVariableAssignment() + onProjectClose + "(" + appID + ")\n";
        std::string err;
        std::string output;
        if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to run onProjectClose callback: " + err);
        } else {
            if ( !output.empty() ) {
                _publicInterface->getApp()->appendPlainTextToScriptEditor(output);
            }
        }
    }
} // ProjectPrivate::runOnProjectCloseCallback

// "Natron 2.5 Alpha to Color", on in a project that comes from Natron 2.5 (turned on by the load, or saved on by
// 2.6), shows in the Project Settings panel, so that the user can turn it off to compare the renders. Called before the
// afterProjectLoad callback (Project::finishLoad()), whose getIsVisible() then tells it, and after a load that failed
// part-way but keeps the project open (Project::loadProjectImpl()). It stays shown until the project is closed or reset
// (Project::doResetEnd()), also when its value is reset (Knob<T>::resetToDefaultValue()). Still secret by default: a
// new project hides it, Restore Defaults keeps it, and a project saves it only while it is on (#2792).
void
ProjectPrivate::showNatron25AlphaToColorIfOn()
{
    if ( natron25AlphaToColor->getValue() ) {
        natron25AlphaToColor->setSecret(false);
    }
}

void
ProjectPrivate::beginOcioConfigLoad()
{
    // first: a Python project raises no loading flag, and the empty value is not an edit (Project::onKnobValueChanged())
    ocioConfigApplied = false;
    ocioConfig->setValue( std::string() );
    ocioConfigSavedWithProject = true;
    ocioConfigMissingInNatron25Project = false;
    ocioConfigWarnedOfNatron25Roles = false;
    ocioConfigFailure.clear();
    ocioConfigNote.clear();
}

void
ProjectPrivate::endOcioConfigLoad()
{
    ocioConfigApplied = true;
    ocioConfigSavedWithProject = true;
    ocioConfigMissingInNatron25Project = false;
    ocioConfigWarnedOfNatron25Roles = false;
    ocioConfigFailure.clear();
    ocioConfigNote.clear();
}

// Whether the project set the OpenColorIO name of str, a string parameter of node: a name other than the one that the
// plug-in gives a new node, or one that the configuration of the node doesn't have (the plug-in shows it as text, not
// in its menu). The plug-ins of openfx-io:
// - follow the type of the file in the input colorspace of a reader and the output colorspace of a writer, unless the
//   user chose it, which they record (ocioInputSpaceSet, ocioOutputSpaceSet): Natron 2.5.0 saved sRGB for a PNG file,
//   with the declared default scene_linear, which the load restores (Node::loadKnob());
// - make the colorspace of a new node the default of the menu of a name (kOcioNameParams), in the configuration of
//   the node, since openfx-io's commit cbb7bcfb for the readers and writers (before, the default of the menu and of
//   the string came from the configuration of the first description), and show the colorspace of the value in that
//   menu; the OCIOColorSpace, OCIODisplay... plug-ins have declared no default since openfx-io's #720;
// - have an empty menu when the configuration doesn't load: hasModifications() then compares the value with the
//   declared default (the plug-ins hide and disable a colorspace parameter whose value is valid, which
//   hasModificationsForSerialization() would count).
static bool
isOcioNameSetByProject(const Node& node,
                       const KnobIPtr& str)
{
    const char* const menuName = ocioNameMenu( str->getName() );
    const KnobIPtr menu = menuName ? node.getKnobByName(menuName) : KnobIPtr();
    const KnobChoice* const isMenu = dynamic_cast<const KnobChoice*>( menu.get() );
    const bool hasMenu = isMenu && (isMenu->getNumEntries() > 0);
    if ( hasMenu && isOcioNameShownAsText(*str, *menu) ) {
        return true;
    }
    const KnobIPtr userSet = node.getKnobByName( str->getName() + "Set" );
    if ( KnobBool * const isUserSet = dynamic_cast<KnobBool * >( userSet.get() ) ) {
        return isUserSet->getValue();
    }

    return hasMenu ? menu->hasModifications() : str->hasModifications();
}

bool
ProjectPrivate::hasOcioNodes() const
{
    NodesList nodes;

    _publicInterface->getNodes_recursive(nodes, true);
    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        // an OpenColorIO node: an OpenColorIO plug-in, or a reader or writer, has its own OCIO Config File
        if ( !(*it)->getKnobByName(kOcioParamConfigFile) ) {
            continue;
        }
        const KnobsVec& knobs = (*it)->getKnobs();
        for (KnobsVec::const_iterator k = knobs.begin(); k != knobs.end(); ++k) {
            // a colorspace (ocioInputSpace, ocioOutputSpace...), display, view or look that the project set, which
            // another configuration may not have. A node that keeps the defaults takes those of the configuration it
            // gets (isOcioNameSetByProject()). ocioConfigFile is the node's own configuration.
            const std::string& name = (*k)->getName();
            // OCIOLookTransform's lookChoice is a menu, the look of its Single Look mode (a modification is a menu
            // entry that is not the default)
            const bool lookMenu = (name == kOcioParamLookChoice);
            const bool colorParam = ( AppManager::isOCIOParamName(name) && (name != kOcioParamConfigFile) ) ||
                                    (name == kOcioParamDisplay) || (name == kOcioParamView) ||
                                    (name == kOcioParamLookCombination);
            if ( lookMenu ? (*k)->hasModifications() :
                 ( colorParam && dynamic_cast<KnobStringBase * >( k->get() ) && isOcioNameSetByProject(**it, *k) ) ) {
                return true;
            }
        }
    }

    // a colorspace that the project loaded and that the configuration of its node doesn't have, which the plug-in then
    // replaced by its default (Project::noteLoadedOcioColorSpace()); each configuration file is read once, without
    // OpenColorIO: a built-in configuration (ocio://...) or an archive (.ocioz) isn't read, and its names aren't
    // checked
    std::map<std::string, Natron25OcioRoles::ConfigNames> configs;
    for (const LoadedOcioColorSpace& loaded : loadedOcioColorSpaces) {
        const NodePtr node = loaded.node.lock();
        const KnobIPtr configFile = node ? node->getKnobByName(kOcioParamConfigFile) : KnobIPtr();
        KnobStringBase* isString = dynamic_cast<KnobStringBase*>( configFile.get() );
        if (!isString) {
            continue;
        }
        std::string file = isString->getValue(); // as the plug-in reads it ([OCIO]/config.ocio...)
        _publicInterface->canonicalizePath(file);
        std::map<std::string, Natron25OcioRoles::ConfigNames>::const_iterator names = configs.find(file);
        if ( names == configs.end() ) {
            names = configs.emplace( file, Natron25OcioRoles::readConfigNames( QString::fromUtf8( file.c_str() ) ) ).first;
        }
        if ( names->second.read && !names->second.hasColorSpaceOrRole(loaded.value) ) {
            return true;
        }
    }

    return false;
}

// The note of reportOcioConfigOfLoadedProject() if the project has OpenColorIO nodes, empty if there is none to give
QString
ProjectPrivate::ocioConfigNoteOfLoadedProject() const
{
    const SettingsPtr settings = appPTR->getCurrentSettings();
    const QString app = QString::fromUtf8(NATRON_APPLICATION_NAME);
    const QString used = qEnvironmentVariable(NATRON_OCIO_ENV_VAR_NAME);
    const QString usedName = used.isEmpty() ? tr("no configuration") : QString::fromUtf8( settings->ocioConfigName(used).c_str() );
    const QString overrideEnv = settings->getOcioEnvAtStartup();
    const std::string config = ocioConfig->getValue();
    const QString configName = QString::fromUtf8( config.c_str() );
    QString note;
    if (!ocioConfigSavedWithProject) {
        if ( used.isEmpty() || !overrideEnv.isEmpty() ) {
            // no configuration to tell about, or the OCIO environment variable at startup, which Natron 2.5 used too,
            // and under which a project of this version is saved without a configuration
            return QString();
        }
        if (ocioConfigMissingInNatron25Project) {
            if ( settings->isBlenderOcioConfig(used) ) {
                // the configuration of Natron 2.5
                return QString();
            }
            note = tr("This project was saved by %1 2.5 or earlier, without its OpenColorIO configuration: it now uses %2, "
                      "the configuration of new projects, and saves it. %1 2.5 used the blender configuration by default, "
                      "which this version doesn't bundle. If the colorspaces, displays, views or looks of its nodes are not "
                      "found in %2, download and unzip %3, set the OpenColorIO Configuration of the LUT page of the Project "
                      "Settings to the config.ocio file of its blender folder, and save the project; then restart %1 and open "
                      "the project again.").arg( app, usedName, Settings::getBlenderOcioConfigUrl() );
        } else {
            // saved by this version while the OCIO environment variable overrode the configuration with a file outside
            // the project's folder or a built-in one (which the project doesn't save: Project::getOcioConfigToSave()),
            // or a script without its configuration
            note = tr("This project was saved without its OpenColorIO configuration, by a script or while the OCIO "
                      "environment variable overrode it with a configuration outside the folder of the project: it now "
                      "uses %2, the configuration of new projects, and saves it. "
                      "If the colorspaces, displays, views or looks of its nodes are not found in %2, set the OpenColorIO "
                      "Configuration of the LUT page of the Project Settings to the configuration that the project was "
                      "made with (for a project saved under the OCIO environment variable, the one that the variable "
                      "gave), and save the project; then restart %1 and open the project again.").arg(app, usedName);
        }
    } else if ( !overrideEnv.isEmpty() ) {
        // a render process that Natron started for the project it has open: that process gave the note
        const bool inherited = settings->isOcioEnvAtStartupInherited();
        if ( inherited && (appPTR->getAppType() == AppManager::eAppTypeBackgroundAutoRunLaunchedFromGui) ) {
            return QString();
        }
        QString error;
        if ( Settings::isSameOcioConfig(settings->resolveOcioConfig(config, _publicInterface, &error), overrideEnv) ) {
            return QString();
        }
        // in a process that a Natron process started, such as NatronRenderer started by a Python script, the
        // variable is the one of the first process
        const QString remedy = inherited ?
                               tr("Start the first %1 process (the one that started this one) without the variable to use "
           "the configuration of the project.").arg(app) :
                               tr("Start %1 without the variable to use the configuration of the project.").arg(app);
        note = tr("This project was saved with the OpenColorIO configuration %1, but the OCIO environment variable, set "
                  "when %2 started, overrides it: its nodes use %3, where its colorspaces, displays, views or looks may "
                  "not be found. %4").arg(configName, app, overrideEnv, remedy);
    } else if ( !ocioConfigFailure.isEmpty() ) {
        note = tr("This project was saved with the OpenColorIO configuration %1, which its nodes don't use: %2\n"
                  "They use %3, where its colorspaces, displays, views or looks may not be found.")
               .arg(configName, ocioConfigFailure, usedName);
    }
    return note;
} // ProjectPrivate::ocioConfigNoteOfLoadedProject

// The note, when the project has OpenColorIO nodes and they don't use the configuration it was saved with: its
// colorspaces, displays, views and looks may then be missing (the OpenColorIO plug-ins show a name that the
// configuration doesn't have as text, and their render fails). The nodes are checked last: hasOcioNodes() may read
// their configuration files.
void
ProjectPrivate::reportOcioConfigOfLoadedProject()
{
    ocioConfigNote.clear();
    const QString note = ocioConfigNoteOfLoadedProject();
    const bool ocioNodes = !note.isEmpty() && hasOcioNodes();
    loadedOcioColorSpaces.clear();
    if (!ocioNodes) {
        return;
    }
    ocioConfigNote = note;
    // a project of Natron 2.5 saved under blender whose colorspaces the configuration in use lacks got the warning of
    // reportNatron25OcioRoleChanges(), with the same remedy and the colorspaces
    if (!ocioConfigMissingInNatron25Project || !ocioConfigWarnedOfNatron25Roles) {
        Dialogs::warningDialog( "OpenColorIO", note.toStdString() );
    }
} // ProjectPrivate::reportOcioConfigOfLoadedProject

void
ProjectPrivate::runOnProjectLoadCallback()
{
    bool nameOnly = false;
    std::string cb = _publicInterface->getOnProjectLoadCB(&nameOnly);

    if ( !cb.empty() ) {
        std::vector<std::string> args;
        std::string error;
        try {
            NATRON_PYTHON_NAMESPACE::getFunctionArguments(cb, &error, &args, nameOnly);
        } catch (const std::exception& e) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor( std::string("Failed to get signature of onProjectLoaded callback: ")
                                                                       + e.what() );

            return;
        }

        if ( !error.empty() ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to get signature of onProjectLoaded callback: " + error);

            return;
        }

        std::string signatureError;
        signatureError.append("The on  project loaded callback supports the following signature(s):\n");
        signatureError.append("- callback(app)");
        if ( (args.size() != 1) || (args[0] != "app") ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor("Wrong signature of onProjectLoaded callback: " + signatureError);

            return;
        }

        std::string appID = _publicInterface->getApp()->getAppIDString();
        const std::string script = _publicInterface->getApp()->getAppVariableAssignment() + cb + "(" + appID + ")\n";
        std::string err;
        std::string output;
        if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
            _publicInterface->getApp()->appendPlainTextToScriptEditor("Failed to run onProjectLoaded callback: " + err);
        } else {
            if ( !output.empty() ) {
                _publicInterface->getApp()->appendPlainTextToScriptEditor(output);
            }
        }
    }
} // ProjectPrivate::runOnProjectLoadCallback

bool
ProjectPrivate::markModified()
{
    QMutexLocker l(&projectLock);
    ++changesCount;
    if (ageSinceLastSave != lastAutoSave) {
        return false;
    }
    lastAutoSave = ageSinceLastSave.isValid() ? QDateTime() : QDateTime::currentDateTime();

    return true;
}

void
ProjectPrivate::setProjectFilename(const std::string& filename)
{
    projectName->setValue(filename);
}

std::string
ProjectPrivate::getProjectFilename() const
{
    return projectName->getValue();
}

void
ProjectPrivate::setProjectPath(const std::string& path)
{
    projectPath->setValue(path);
}

std::string
ProjectPrivate::getProjectPath() const
{
    return projectPath->getValue();
}

NATRON_NAMESPACE_EXIT
