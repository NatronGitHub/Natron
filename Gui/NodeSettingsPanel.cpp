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

#include "NodeSettingsPanel.h"

#include <vector>
#include <list>
#include <string>
#include <exception>
#include <fstream>
#include <stdexcept>

#include <QStyle>

#include "Global/FStreamsSupport.h"

#include "Engine/AppInstance.h" // createNode()
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Knob.h" // KnobHolder
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/Plugin.h"
#include "Engine/RotoLayer.h"
#include "Engine/Utils.h" // convertFromPlainText

#include "Gui/Button.h"
#include "Gui/Gui.h"
#include "Gui/GuiApplicationManager.h" // appPTR
#include "Gui/GuiDefines.h"
#include "Gui/Menu.h"
#include "Gui/MultiInstancePanel.h"
#include "Gui/NodeGraph.h"
#include "Gui/NodeGui.h"
#include "Gui/TrackerPanel.h"
#include "Gui/RotoPanel.h"


using std::make_pair;
NATRON_NAMESPACE_ENTER


NodeSettingsPanel::NodeSettingsPanel(const MultiInstancePanelPtr & multiPanel,
                                     Gui* gui,
                                     const NodeGuiPtr &NodeUi,
                                     QVBoxLayout* container,
                                     QWidget *parent)
    : DockablePanel(gui,
                    multiPanel.get() != NULL ? dynamic_cast<KnobHolder*>( multiPanel.get() ) : NodeUi->getNode()->getEffectInstance().get(),
                    container,
                    DockablePanel::eHeaderModeFullyFeatured,
                    false,
                    NodeUi->getUndoStack(),
                    QString::fromUtf8( NodeUi->getNode()->getLabel().c_str() ),
                    QString::fromUtf8( NodeUi->getNode()->getPluginDescription().c_str() ),
                    parent)
    , _nodeGUI(NodeUi)
    , _selected(false)
    , _settingsButton(0)
    , _multiPanel(multiPanel)
{
    if (multiPanel) {
        multiPanel->initializeKnobsPublic();
    }


    QObject::connect( this, SIGNAL(closeChanged(bool)), NodeUi.get(), SLOT(onSettingsPanelClosedChanged(bool)) );
    const QSize mediumBSize( TO_DPIX(NATRON_MEDIUM_BUTTON_SIZE), TO_DPIY(NATRON_MEDIUM_BUTTON_SIZE) );
    const QSize mediumIconSize( TO_DPIX(NATRON_MEDIUM_BUTTON_ICON_SIZE), TO_DPIY(NATRON_MEDIUM_BUTTON_ICON_SIZE) );
    QPixmap pixSettings;
    appPTR->getIcon(NATRON_PIXMAP_SETTINGS, TO_DPIX(NATRON_MEDIUM_BUTTON_ICON_SIZE), &pixSettings);
    _settingsButton = new Button( QIcon(pixSettings), QString(), getHeaderWidget() );
    _settingsButton->setFixedSize(mediumBSize);
    _settingsButton->setIconSize(mediumIconSize);
    _settingsButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Settings and presets."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _settingsButton->setFocusPolicy(Qt::NoFocus);
    QObject::connect( _settingsButton, SIGNAL(clicked()), this, SLOT(onSettingsButtonClicked()) );
    insertHeaderWidget(1, _settingsButton);
}

NodeSettingsPanel::~NodeSettingsPanel()
{
    NodeGuiPtr node = getNode();

    if (node) {
        node->removeSettingsPanel();
    }
}

void
NodeSettingsPanel::setSelected(bool s)
{
    if (s != _selected) {
        _selected = s;
        style()->unpolish(this);
        style()->polish(this);
    }
}

void
NodeSettingsPanel::setPyPlugUIEnabled(bool enabled)
{
    DockablePanel::setPyPlugUIEnabled(enabled);
    _settingsButton->setEnabled(enabled);
}

void
NodeSettingsPanel::centerOnItem()
{
    getNode()->centerGraphOnIt();
}

RotoPanel*
NodeSettingsPanel::initializeRotoPanel()
{
    if ( getNode()->getNode()->isRotoPaintingNode() ) {
        return new RotoPanel(_nodeGUI.lock(), this);
    } else {
        return NULL;
    }
}

TrackerPanel*
NodeSettingsPanel::initializeTrackerPanel()
{
    if ( getNode()->getNode()->getEffectInstance()->isBuiltinTrackerNode() ) {
        return new TrackerPanel(_nodeGUI.lock(), this);
    } else {
        return NULL;
    }
}

QColor
NodeSettingsPanel::getCurrentColor() const
{
    return getNode()->getCurrentColor();
}

void
NodeSettingsPanel::initializeExtraGui(QVBoxLayout* layout)
{
    if ( _multiPanel && !_multiPanel->isGuiCreated() ) {
        _multiPanel->createMultiInstanceGui(layout);
    }
}

void
NodeSettingsPanel::onSettingsButtonClicked()
{
    Menu menu(this);
    //menu.setFont(QFont(appFont,appFontSize));
    NodeGuiPtr node = getNode();
    NodePtr master = node->getNode()->getMasterNode();
    QAction* importPresets = new QAction(tr("Import presets"), &menu);
    QObject::connect( importPresets, SIGNAL(triggered()), this, SLOT(onImportPresetsActionTriggered()) );
    QAction* exportAsPresets = new QAction(tr("Export as presets"), &menu);
    QObject::connect( exportAsPresets, SIGNAL(triggered()), this, SLOT(onExportPresetsActionTriggered()) );

    menu.addAction(importPresets);
    menu.addAction(exportAsPresets);
    menu.addSeparator();

    QAction* manageUserParams = new QAction(tr("Manage user parameters..."), &menu);
    QObject::connect( manageUserParams, SIGNAL(triggered()), this, SLOT(onManageUserParametersActionTriggered()) );
    menu.addAction(manageUserParams);

    menu.addSeparator();


    QAction* setKeyOnAll = new QAction(tr("Set key on all parameters"), &menu);
    QObject::connect( setKeyOnAll, SIGNAL(triggered()), this, SLOT(setKeyOnAllParameters()) );
    QAction* removeAnimationOnAll = new QAction(tr("Remove animation on all parameters"), &menu);
    QObject::connect( removeAnimationOnAll, SIGNAL(triggered()), this, SLOT(removeAnimationOnAllParameters()) );
    menu.addAction(setKeyOnAll);
    menu.addAction(removeAnimationOnAll);

    if ( master || !node->getDagGui() || !node->getDagGui()->getGui() || node->getDagGui()->getGui()->isGUIFrozen() ) {
        importPresets->setEnabled(false);
        exportAsPresets->setEnabled(false);
        setKeyOnAll->setEnabled(false);
        removeAnimationOnAll->setEnabled(false);
    }

    menu.exec( _settingsButton->mapToGlobal( _settingsButton->pos() ) );
}

// Import Presets of another major of the plug-in of node (#3162): a new node of plugin, the version of the presets,
// in the group of node, on its right, not connected to its outputs, gets the presets and is selected; each of its
// inputs is connected as the input of node with the same label is. Its creation is the only undo command: Undo in the
// Node Graph removes the node with its presets and its inputs, Redo gives them back. NULL if the node could not be
// created.
static NodePtr
createNodeForPresets(const NodeGuiPtr& node,
                     const Plugin* plugin,
                     const NodeSerialization& presets)
{
    const NodePtr internalNode = node->getNode();
    CreateNodeArgs args( internalNode->getPluginID(), internalNode->getGroup() );

    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, plugin->getMajorVersion(), 0);
    args.setProperty<int>(kCreateNodeArgsPropPluginVersion, plugin->getMinorVersion(), 1);
    const QPointF pos = node->scenePos() + QPointF(node->getSize().width() * 2, 0);
    args.setProperty<double>(kCreateNodeArgsPropNodeInitialPosition, pos.x(), 0);
    args.setProperty<double>(kCreateNodeArgsPropNodeInitialPosition, pos.y(), 1);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, true);
    // an obsolete major is not user creatable (e.g. Tracker 1, out of the menus), but it is what the presets are for
    // (the caller refuses a major for internal use only)
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    const NodePtr created = internalNode->getApp()->createNode(args);
    if (!created) {
        return created;
    }
    // by label: another major may number its inputs otherwise
    for (int i = 0; i < created->getNInputs(); ++i) {
        const std::string label = created->getInputLabel(i);
        for (int j = 0; j < internalNode->getNInputs(); ++j) {
            const NodePtr input = internalNode->getRealGuiInput(j); // as drawn: a Group, not the node inside it
            if ( input && (internalNode->getInputLabel(j) == label) ) {
                created->connectInput(input, i);
                break;
            }
        }
    }
    // without an undo command of their own (LoadNodePresetsCommand): Undo removes them with the node
    created->loadPreset(presets);
    created->getEffectInstance()->incrHashAndEvaluate(true, true);
    created->getApp()->triggerAutoSave();
    const NodeGuiPtr createdGui = std::dynamic_pointer_cast<NodeGui>( created->getNodeGui() );
    if ( createdGui && createdGui->getDagGui() ) {
        createdGui->getDagGui()->selectNode(createdGui, false);
    }

    return created;
}

void
NodeSettingsPanel::onImportPresetsActionTriggered()
{
    std::vector<std::string> filters;

    filters.push_back(NATRON_PRESETS_FILE_EXT);
    std::string filename = getGui()->popOpenFileDialog(false, filters, getGui()->getLastLoadProjectDirectory().toStdString(), false);
    if ( filename.empty() ) {
        return;
    }


    FStreamsSupport::ifstream ifile;
    FStreamsSupport::open(&ifile, filename);
    if (!ifile) {
        Dialogs::errorDialog( tr("Presets").toStdString(), tr("Failed to open file: ").toStdString() + filename, false );

        return;
    }

    std::list<NodeSerializationPtr> nodeSerialization;
    try {
        int nNodes;
        boost::archive::xml_iarchive iArchive(ifile);
        iArchive >> boost::serialization::make_nvp("NodesCount", nNodes);
        for (int i = 0; i < nNodes; ++i) {
            NodeSerializationPtr node( new NodeSerialization() );
            iArchive >> boost::serialization::make_nvp("Node", *node);
            nodeSerialization.push_back(node);
        }
    } catch (const std::exception & e) {
        Dialogs::errorDialog( "Presets", e.what() );

        return;
    }
    if ( nodeSerialization.empty() ) {
        // e.g. a hand-edited or truncated file with NodesCount 0 (#1636)
        Dialogs::errorDialog( tr("Presets").toStdString(),
                              tr("%1 is not a valid presets file: it contains no nodes.").arg( QString::fromUtf8( filename.c_str() ) ).toStdString() );

        return;
    }

    NodeGuiPtr node = getNode();
    if ( nodeSerialization.front()->getPluginID() != node->getNode()->getPluginID() ) {
        QString err = tr("You cannot load %1 which are presets for the plug-in %2 on the plug-in %3.")
                      .arg( QString::fromUtf8( filename.c_str() ),
                            QString::fromUtf8( nodeSerialization.front()->getPluginID().c_str() ),
                            QString::fromUtf8( node->getNode()->getPluginID().c_str() ) );
        Dialogs::errorDialog( tr("Presets").toStdString(), err.toStdString() );

        return;
    }
    // Another major of the plug-in may give its parameters another meaning (e.g. the Clamp of Tracker 1 and 2): its
    // presets are not loaded on this node (#2943), but on a new node of their major, if that major is installed (#3162:
    // the Tracker presets of Natron 2.5 are of major 1, which only the Trackers of the projects of Natron 2.5 have). A
    // major of -1 is unknown.
    const int presetsMajor = nodeSerialization.front()->getPluginMajorVersion();
    const int nodeMajor = node->getNode()->getMajorVersion();
    if ( (presetsMajor != -1) && (presetsMajor != nodeMajor) ) {
        const QString file = QString::fromUtf8( filename.c_str() );
        const QString pluginID = QString::fromUtf8( node->getNode()->getPluginID().c_str() );
        const QString version = QString::number(presetsMajor);
        Plugin* plugin = nullptr;
        try {
            plugin = appPTR->getPluginBinary(pluginID, presetsMajor, -1, false, false);
        } catch (const std::exception&) {
            // no version of the plug-in is installed: not reached, since this node is one
        }
        const QString refused = tr("You cannot load %1, which are presets for version %2 of the plug-in %3, on this "
                                   "node, which is version %4 of it: the parameters of another version may mean "
                                   "something else.")
                                .arg( file, version, pluginID, QString::number(nodeMajor) ) + QLatin1Char(' ');
        // a version for internal use only gets no node from a file, which is user data
        if ( !plugin || (plugin->getMajorVersion() != presetsMajor) || plugin->getIsForInternalUseOnly() ) {
            Dialogs::errorDialog( tr("Presets").toStdString(),
                                  ( refused + tr("Version %1 of %2 is not installed.").arg(version, pluginID) ).toStdString() );

            return;
        }
        if (nodeSerialization.size() > 1) {
            // the presets of a multi-instance node, with those of its instances (the trackers of Natron 1), load only
            // with an undo command of their own (LoadNodePresetsCommand), which the undo of a new node would not remove
            Dialogs::errorDialog( tr("Presets").toStdString(),
                                  ( refused + tr("These presets also have the instances of the node, which load only on "
                                                 "an existing node: load them on a node of version %1 of %2, such as "
                                                 "one of a project saved by the Natron that exported them.")
                                    .arg(version, pluginID) ).toStdString() );

            return;
        }
        const NodePtr created = createNodeForPresets(node, plugin, *nodeSerialization.front());
        if (!created) {
            Dialogs::errorDialog( tr("Presets").toStdString(),
                                  ( refused + tr("A node of version %1 of %2 could not be created.").arg(version, pluginID) )
                                  .toStdString() );

            return;
        }
        bool connected = false;
        for (int i = 0; i < created->getNInputs() && !connected; ++i) {
            connected = ( created->getInput(i) != nullptr );
        }
        const QString nodeLabel = QString::fromUtf8( node->getNode()->getLabel().c_str() );
        const QString createdLabel = QString::fromUtf8( created->getLabel().c_str() );
        QString text = tr("%1 are presets for version %2 of the plug-in %3, and the node \"%4\" is version %5 of it, "
                          "whose parameters may mean something else. These presets are loaded on a new node of "
                          "version %2, \"%6\", on the right of \"%4\", and selected.")
                       .arg( file, version, pluginID, nodeLabel, QString::number(nodeMajor), createdLabel );
        text += QLatin1Char(' ');
        if (connected) {
            text += tr("Its inputs are connected as those of \"%1\" with the same names.").arg(nodeLabel) + QLatin1Char(' ');
        }
        text += tr("Undo in the Node Graph removes it.");
        Dialogs::informationDialog( tr("Presets").toStdString(), text.toStdString() );

        return;
    }

    // the presets of a multi-instance node (the trackers of Natron 1) also have those of its instances, which
    // LoadNodePresetsCommand::redo() creates with the node's multi-instance panel: a file edited by hand may give
    // instances to a node that has none
    if ( (nodeSerialization.size() > 1) && !node->getMultiInstancePanel() ) {
        Dialogs::errorDialog( tr("Presets").toStdString(),
                              tr("You cannot load %1 on this node: these presets also have the instances of a "
                                 "multi-instance node, which this node is not.")
                              .arg( QString::fromUtf8( filename.c_str() ) ).toStdString() );

        return;
    }

    node->restoreInternal(node, nodeSerialization);
}

static bool
endsWith(const std::string &str,
         const std::string &suffix)
{
    return ( ( str.size() >= suffix.size() ) &&
             (str.compare(str.size() - suffix.size(), suffix.size(), suffix) == 0) );
}

void
NodeSettingsPanel::onExportPresetsActionTriggered()
{
    std::vector<std::string> filters;

    filters.push_back(NATRON_PRESETS_FILE_EXT);
    std::string filename = getGui()->popSaveFileDialog(false, filters, getGui()->getLastSaveProjectDirectory().toStdString(), false);
    if ( filename.empty() ) {
        return;
    }

    if ( !endsWith(filename, "." NATRON_PRESETS_FILE_EXT) ) {
        filename.append("." NATRON_PRESETS_FILE_EXT);
    }


    FStreamsSupport::ofstream ofile;
    FStreamsSupport::open(&ofile, filename);
    if (!ofile) {
        Dialogs::errorDialog( tr("Presets").toStdString(),
                              tr("Failed to open file %1.").arg( QString::fromUtf8( filename.c_str() ) ).toStdString(), false );

        return;
    }

    NodeGuiPtr node = getNode();
    std::list<NodeSerializationPtr> nodeSerialization;
    node->serializeInternal(nodeSerialization);
    try {
        int nNodes = nodeSerialization.size();
        boost::archive::xml_oarchive oArchive(ofile);
        oArchive << boost::serialization::make_nvp("NodesCount", nNodes);
        for (std::list<NodeSerializationPtr>::iterator it = nodeSerialization.begin();
             it != nodeSerialization.end(); ++it) {
            oArchive << boost::serialization::make_nvp("Node", **it);
        }
    }  catch (const std::exception & e) {
        Dialogs::errorDialog( "Presets", e.what() );

        return;
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_NodeSettingsPanel.cpp"
