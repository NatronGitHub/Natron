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

#include "ProjectGui.h"

#include <fstream>
#include <stdexcept>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QSplitter>
#include <QTimer>
#include <QDebug>
#include <QUndoStack> // QtWidgets (Qt5), QtGui (Qt6)
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)


#include "Engine/Backdrop.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/PyParameter.h" // Param
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/Utils.h" // convertFromPlainText
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#include "Gui/BackdropGui.h"
#include "Gui/Button.h"
#include "Gui/ComboBox.h"
#include "Gui/CurveEditor.h"
#include "Gui/DialogButtonBox.h"
#include "Gui/DockablePanel.h"
#include "Gui/DopeSheetEditor.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/Histogram.h"
#include "Gui/Label.h"
#include "Gui/LineEdit.h"
#include "Gui/MultiInstancePanel.h"
#include "Gui/NodeGraph.h"
#include "Gui/NodeGui.h"
#include "Gui/NodeSettingsPanel.h"
#include "Engine/ProjectGuiSerialization.h"
#include "Gui/PythonPanels.h"
#include "Gui/RegisteredTabs.h"
#include "Gui/ScriptEditor.h"
#include "Gui/SpinBox.h"
#include "Gui/Splitter.h"
#include "Gui/TabWidget.h"
#include "Gui/ViewerGL.h"
#include "Gui/ViewerTab.h"

//Remove when serialization is gone from this file
#include "Engine/RectISerialization.h"
#include "Engine/RectDSerialization.h"

NATRON_NAMESPACE_ENTER

ProjectGui::ProjectGui(Gui* gui)
    : _gui(gui)
    , _project()
    , _panel(NULL)
    , _created(false)
    , _colorPickersEnabled()
{
}

ProjectGui::~ProjectGui()
{
}

// The undo stacks of the Project Settings panel, the Curve Editor and the Dope Sheet outlive the project, whose window
// keeps these panels: the Project Settings' commands would set the closed project's values in the new one, e.g.
// "Natron 2.5 Alpha to Color", hidden there (#2812), and the editors' commands hold the curves and keyframes of the
// closed project's nodes (#2823). The Node Graph clears its own stack with its nodes (NodeGraph::onNodesCleared()).
void
ProjectGui::onProjectReset()
{
    if (_panel) {
        _panel->clearUndoRedoStack();
    }
    if (_gui) {
        PanelWidget* editors[2] = { _gui->getCurveEditor(), _gui->getDopeSheetEditor() };
        for (PanelWidget* editor : editors) {
            QUndoStack* stack = editor ? editor->getUndoStack() : nullptr;
            if (stack) {
                stack->clear();
            }
        }
    }
}

void
ProjectGui::initializeKnobsGui()
{
    assert(_panel);
    _panel->initializeKnobs();
}

void
ProjectGui::create(ProjectPtr projectInternal,
                   QVBoxLayout* container,
                   QWidget* parent)

{
    _project = projectInternal;

    QObject::connect( projectInternal.get(), SIGNAL(mustCreateFormat()), this, SLOT(createNewFormat()) );
    QObject::connect( projectInternal.get(), SIGNAL(knobsInitialized()), this, SLOT(initializeKnobsGui()) );
    QObject::connect( projectInternal.get(), SIGNAL(projectReset()), this, SLOT(onProjectReset()) );

    _panel = new DockablePanel(_gui,
                               projectInternal.get(),
                               container,
                               DockablePanel::eHeaderModeReadOnlyName,
                               false,
                               QUndoStackPtr(),
                               tr("Project Settings"),
                               tr("The settings of the current project."),
                               parent);


    _created = true;
}

bool
ProjectGui::isVisible() const
{
    return _panel->isVisible();
}

void
ProjectGui::setVisible(bool visible)
{
    _panel->setClosed(!visible);
}

void
ProjectGui::createNewFormat()
{
    ProjectPtr project = _project.lock();
    AddFormatDialog dialog( project.get(), _gui->getApp()->getGui() );

    if ( GuiApplicationManager::execModalDialog(&dialog) ) {
        project->setOrAddProjectFormat( dialog.getFormat() );
    }
}

AddFormatDialog::AddFormatDialog(Project *project,
                                 Gui* gui)
    : QDialog(gui)
    , _gui(gui)
{
    _mainLayout = new QVBoxLayout(this);
    _mainLayout->setSpacing(0);
    _mainLayout->setContentsMargins(5, 5, 0, 0);
    setLayout(_mainLayout);
    setWindowTitle( tr("New Format") );

    _fromViewerLine = new QWidget(this);
    _fromViewerLineLayout = new QHBoxLayout(_fromViewerLine);
    _fromViewerLine->setLayout(_fromViewerLineLayout);

    _copyFromViewerCombo = new ComboBox(_fromViewerLine);

    project->getViewers(&_viewers);


    for (std::list<ViewerInstance*>::iterator it = _viewers.begin(); it != _viewers.end(); ++it) {
        _copyFromViewerCombo->addItem( QString::fromUtf8( (*it)->getNode()->getLabel().c_str() ) );
    }
    _fromViewerLineLayout->addWidget(_copyFromViewerCombo);

    _copyFromViewerButton = new Button(tr("Copy from"), _fromViewerLine);
    _copyFromViewerButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(
                                           tr("Fill the new format with the currently"
                                              " displayed region of definition of the viewer"
                                              " indicated on the left."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    QObject::connect( _copyFromViewerButton, SIGNAL(clicked()), this, SLOT(onCopyFromViewer()) );
    _mainLayout->addWidget(_fromViewerLine);

    _fromViewerLineLayout->addWidget(_copyFromViewerButton);
    _parametersLine = new QWidget(this);
    _parametersLineLayout = new QHBoxLayout(_parametersLine);
    _mainLayout->addWidget(_parametersLine);

    _widthLabel = new Label(QString::fromUtf8("w:"), _parametersLine);
    _parametersLineLayout->addWidget(_widthLabel);
    _widthSpinBox = new SpinBox(this, SpinBox::eSpinBoxTypeInt);
    _widthSpinBox->setMaximum(99999);
    _widthSpinBox->setMinimum(1);
    _widthSpinBox->setValue(1);
    _parametersLineLayout->addWidget(_widthSpinBox);


    _heightLabel = new Label(QString::fromUtf8("h:"), _parametersLine);
    _parametersLineLayout->addWidget(_heightLabel);
    _heightSpinBox = new SpinBox(this, SpinBox::eSpinBoxTypeInt);
    _heightSpinBox->setMaximum(99999);
    _heightSpinBox->setMinimum(1);
    _heightSpinBox->setValue(1);
    _parametersLineLayout->addWidget(_heightSpinBox);


    _pixelAspectLabel = new Label(tr("pixel aspect:"), _parametersLine);
    _parametersLineLayout->addWidget(_pixelAspectLabel);
    _pixelAspectSpinBox = new SpinBox(this, SpinBox::eSpinBoxTypeDouble);
    _pixelAspectSpinBox->setMinimum(0.01); // the pixel aspect ratio must be positive
    _pixelAspectSpinBox->setValue(1.);
    _parametersLineLayout->addWidget(_pixelAspectSpinBox);


    _formatNameLine = new QWidget(this);
    _formatNameLayout = new QHBoxLayout(_formatNameLine);
    _formatNameLine->setLayout(_formatNameLayout);
    _mainLayout->addWidget(_formatNameLine);


    _nameLabel = new Label(tr("Name:"), _formatNameLine);
    _formatNameLayout->addWidget(_nameLabel);
    _nameLineEdit = new LineEdit(_formatNameLine);
    _formatNameLayout->addWidget(_nameLineEdit);

    _buttonBox = new DialogButtonBox(QDialogButtonBox::StandardButtons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel), Qt::Horizontal, this);
    QObject::connect( _buttonBox, SIGNAL(rejected()), this, SLOT(reject()) );
    QObject::connect( _buttonBox, SIGNAL(accepted()), this, SLOT(accept()) );
    _mainLayout->addWidget(_buttonBox);
}

void
AddFormatDialog::onCopyFromViewer()
{
    QString activeText = _copyFromViewerCombo->itemText( _copyFromViewerCombo->activeIndex() );

    for (std::list<ViewerInstance*>::iterator it = _viewers.begin(); it != _viewers.end(); ++it) {
        if ( (*it)->getNode()->getLabel() == activeText.toStdString() ) {
            ViewerTab* tab = _gui->getViewerTabForInstance(*it);
            RectD f = tab->getViewer()->getRoD(0);
            RectD canonicalFormat = tab->getViewer()->getCanonicalFormat(0);
            double par = tab->getViewer()->getPAR(0);
            const RectI format = canonicalFormat.toPixelEnclosing(0, par);
            _widthSpinBox->setValue( format.width() );
            _heightSpinBox->setValue( format.height() );
            _pixelAspectSpinBox->setValue(par);
        }
    }
}

Format
AddFormatDialog::getFormat() const
{
    int w = (int)_widthSpinBox->value();
    int h = (int)_heightSpinBox->value();
    double pa = _pixelAspectSpinBox->value();
    QString name = _nameLineEdit->text();

    return Format(0, 0, w, h, name.toStdString(), pa);
}

// Version is handled in ProjectGuiSerialization
template<class Archive>
void
ProjectGui::save(Archive & archive) const
{
    ProjectGuiSerialization projectGuiSerializationObj;

    projectGuiSerializationObj.initialize(this);
    archive << boost::serialization::make_nvp("ProjectGui", projectGuiSerializationObj);
}

// explicit template instantiations
template void ProjectGui::save<boost::archive::xml_oarchive>(boost::archive::xml_oarchive & archive) const;
template void ProjectGui::save<PortableBinaryOArchive>(PortableBinaryOArchive & archive) const;

// restores the settings of a Viewer
static void
restoreViewerData(Gui* gui,
                  ViewerInstance* viewer,
                  const ViewerData& data,
                  double leftBound,
                  double rightBound)
{
    ViewerTab* tab = gui->getViewerTabForInstance(viewer);
    if (!tab) {
        return;
    }
    tab->restoreProjection(data.zoomLeft, data.zoomBottom, data.zoomFactor, 1.);
    tab->setChannels(data.channels);
    tab->setColorSpace(data.colorSpace);
    tab->setGain(data.gain);
    tab->setGamma(data.gamma);
    tab->setUserRoIEnabled(data.userRoIenabled);
    tab->setAutoContrastEnabled(data.autoContrastEnabled);
    tab->setUserRoI(data.userRoI);
    tab->setClipToProject(data.isClippedToProject);
    tab->setRenderScaleActivated(data.renderScaleActivated);
    tab->setMipmapLevel(data.mipmapLevel);
    tab->setCompositingOperator( (ViewerCompositingOperatorEnum)data.wipeCompositingOp );
    tab->setZoomOrPannedSinceLastFit(data.zoomOrPanSinceLastFit);
    tab->setTopToolbarVisible(data.topToolbarVisible);
    tab->setLeftToolbarVisible(data.leftToolbarVisible);
    tab->setRightToolbarVisible(data.rightToolbarVisible);
    tab->setPlayerVisible(data.playerVisible);
    tab->setInfobarVisible(data.infobarVisible);
    tab->setTimelineVisible(data.timelineVisible);
    tab->setCheckerboardEnabled(data.checkerboardEnabled);
    tab->setFullFrameProcessing(data.isFullFrameProcessEnabled);
    if ( !data.layerName.empty() ) {
        tab->setCurrentLayers( QString::fromUtf8( data.layerName.c_str() ), QString::fromUtf8( data.alphaLayerName.c_str() ) );
    }

    if (data.isPauseEnabled[0] && data.isPauseEnabled[1]) {
        tab->setViewerPaused(true, true);
    } else if (data.isPauseEnabled[0] && !data.isPauseEnabled[1]) {
        tab->setViewerPaused(true, false);
    }
    if (data.aChoice >= 0) {
        tab->setInputA(data.aChoice);
    }
    if (data.bChoice >= 0) {
        tab->setInputB(data.bChoice);
    }
    if (data.version >= VIEWER_DATA_REMOVES_FRAME_RANGE_LOCK) {
        tab->setFrameRange(data.leftBound, data.rightBound);
        tab->setFrameRangeEdited(leftBound != data.leftBound || rightBound != data.rightBound);
    } else {
        tab->setFrameRange(leftBound, rightBound);
        tab->setFrameRangeEdited(false);
    }
    if (!data.fpsLocked) {
        tab->setDesiredFps(data.fps);
    }
    tab->setFPSLocked(data.fpsLocked);
} // restoreViewerData

static
void
loadNodeGuiSerialization(Gui* gui,
                         const NodeGuiSerialization& serialization)
{
    const std::string & name = serialization.getFullySpecifiedName();
    NodePtr internalNode = gui->getApp()->getProject()->getNodeByFullySpecifiedName(name);

    if (!internalNode) {
        return;
    }

    NodeGuiIPtr nGui_i = internalNode->getNodeGui();
    assert(nGui_i);
    NodeGuiPtr nGui = std::dynamic_pointer_cast<NodeGui>(nGui_i);

    nGui->refreshPosition( serialization.getX(), serialization.getY(), true );

    if ( ( serialization.isPreviewEnabled() && !nGui->getNode()->isPreviewEnabled() ) ||
         ( !serialization.isPreviewEnabled() && nGui->getNode()->isPreviewEnabled() ) ) {
        nGui->togglePreview();
    }

    if ( serialization.colorWasFound() ) {
        BackdropGui* isBd = dynamic_cast<BackdropGui*>( nGui.get() );
        double defR, defG, defB;
        internalNode->getDefaultColor(&defR, &defG, &defB);

        float r, g, b;
        serialization.getColor(&r, &g, &b);
        ///restore color only if different from default.
        if ( (std::abs(r - defR) > 0.05) || (std::abs(g - defG) > 0.05) || (std::abs(b - defB) > 0.05) ) {
            QColor color;
            color.setRgbF(r, g, b);
            nGui->setCurrentColor(color);
        }

        double ovR, ovG, ovB;
        bool hasOverlayColor = serialization.getOverlayColor(&ovR, &ovG, &ovB);
        if (hasOverlayColor) {
            QColor c;
            c.setRgbF(ovR, ovG, ovB);
            nGui->setOverlayColor(c);
        }

        if (isBd) {
            double w, h;
            serialization.getSize(&w, &h);
            isBd->resize(w, h, true);
        }
    }

    if ( serialization.isSelected() ) {
        gui->getNodeGraph()->selectNode(nGui, true);
    }

    const std::list<NodeGuiSerializationPtr> & nodesGuiSerialization = serialization.getChildren();
    for (std::list<NodeGuiSerializationPtr>::const_iterator it = nodesGuiSerialization.begin(); it != nodesGuiSerialization.end(); ++it) {
        loadNodeGuiSerialization(gui, **it);
    }
} // loadNodeGuiSerialization

template<class Archive>
void
ProjectGui::load(bool isAutosave,  Archive & archive)
{
    ProjectGuiSerialization obj;

    archive >> boost::serialization::make_nvp("ProjectGui", obj);
    restore(isAutosave, obj);
}

// explicit template instantiations
template void ProjectGui::load<boost::archive::xml_iarchive>(bool isAutosave, boost::archive::xml_iarchive & archive);
template void ProjectGui::load<PortableBinaryIArchive>(bool isAutosave, PortableBinaryIArchive & archive);

void
ProjectGui::restore(bool isAutosave,
                    const ProjectGuiSerialization& obj)
{
    const std::list<NodeGuiSerialization> & nodesGuiSerialization = obj.getSerializedNodesGui();
    for (std::list<NodeGuiSerialization>::const_iterator it = nodesGuiSerialization.begin(); it != nodesGuiSerialization.end(); ++it) {
        loadNodeGuiSerialization(_gui, *it);
    }


    const NodesGuiList nodesGui = getVisibleNodes();
    for (NodesGuiList::const_iterator it = nodesGui.begin(); it != nodesGui.end(); ++it) {
        (*it)->refreshEdges();
        (*it)->refreshKnobLinks();
    }

    ///now restore the backdrops from old version prior to Natron 1.1
    const std::list<NodeBackdropSerialization> & backdrops = obj.getBackdrops();
    for (std::list<NodeBackdropSerialization>::const_iterator it = backdrops.begin(); it != backdrops.end(); ++it) {
        double x, y;
        it->getPos(x, y);
        int w, h;
        it->getSize(w, h);

        KnobIPtr labelSerialization = it->getLabelSerialization();
        CreateNodeArgs args( PLUGINID_NATRON_BACKDROP, _project.lock() );
        args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        
        NodePtr node = getGui()->getApp()->createNode(args);
        NodeGuiIPtr gui_i = node->getNodeGui();
        assert(gui_i);
        BackdropGui* bd = dynamic_cast<BackdropGui*>( gui_i.get() );
        assert(bd);
        if (bd) {
            bd->setPos(x, y);
            bd->resize(w, h);
            KnobString* iStr = dynamic_cast<KnobString*>( labelSerialization.get() );
            assert(iStr);
            if (iStr) {
                bd->onLabelChanged( QString::fromUtf8( iStr->getValue().c_str() ) );
            }
            float r, g, b;
            it->getColor(r, g, b);
            QColor c;
            c.setRgbF(r, g, b);
            bd->setCurrentColor(c);
            node->setLabel( it->getFullySpecifiedName() );
        }
    }

    // we have to give the tr() context explicitly due to a bug in lupdate
    _gui->getApp()->updateProjectLoadStatus( QObject::tr("Restoring settings panels", "ProjectGui") );

    ///now restore opened settings panels
    const std::list<std::string> & openedPanels = obj.getOpenedPanels();
    const std::list<std::string> & openedPanelsMinimized = obj.getOpenedPanelsMinimized();
    const std::list<std::string> & openedPanelsHideUnmodified = obj.getOpenedPanelsHideUnmodified();
    //reverse the iterator to fill the layout bottom up
    for (std::list<std::string>::const_reverse_iterator it = openedPanels.rbegin(); it != openedPanels.rend(); ++it) {
        bool isMinimized = ( std::find(openedPanelsMinimized.begin(), openedPanelsMinimized.end(), *it) != openedPanelsMinimized.end() );
        bool hideUnmodified = ( std::find(openedPanelsHideUnmodified.begin(), openedPanelsHideUnmodified.end(), *it) != openedPanelsHideUnmodified.end() );
        if (*it == kNatronProjectSettingsPanelSerializationName) {
            _gui->setVisibleProjectSettingsPanel(isMinimized);
        } else {
            NodePtr node = getInternalProject()->getNodeByFullySpecifiedName(*it);
            if (node) {
                NodeGuiIPtr nodeGui_i = node->getNodeGui();
                assert(nodeGui_i);
                NodeGui* nodeGui = dynamic_cast<NodeGui*>( nodeGui_i.get() );
                assert(nodeGui);
                if (nodeGui) {
                    nodeGui->setVisibleSettingsPanel(true, isMinimized, hideUnmodified);
                    // a panel that was already open keeps its own state otherwise
                    NodeSettingsPanel* panel = nodeGui->getSettingPanel();
                    if (panel) {
                        panel->restoreHideUnmodifiedState(hideUnmodified);
                    }
                }
            }
        }
    }


    ///restore user python panels
    const std::list<PythonPanelSerializationPtr>& pythonPanels = obj.getPythonPanels();
    if ( !pythonPanels.empty() ) {
        // we have to give the tr() context explicitly due to a bug in lupdate
        _gui->getApp()->updateProjectLoadStatus( QObject::tr("Restoring user panels", "ProjectGui") );
    }

    if ( !pythonPanels.empty() ) {
        std::string appID = _gui->getApp()->getAppIDString();
        std::string err;
        std::string script = "app = " + appID + '\n';
        bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
        if (!ok) {
            // Report and go on restoring the panels: throwing here made Project::loadProjectInternal()
            // reject a valid project as "Unrecognized or damaged project file" (#1436).
            _gui->getApp()->appendPlainTextToScriptEditor("ProjectGui::load(): " + err);
        }
    }
    // a project of Natron 2.5 or older calls the text as Natron 2.5 did, whatever it is
    const bool functionNameOnly = !getInternalProject()->isLoadingProjectOlderThan26();
    for (std::list<PythonPanelSerializationPtr>::const_iterator it = pythonPanels.begin(); it != pythonPanels.end(); ++it) {
        // the function that creates the panel, read from the project: a name, never code to run
        if ( functionNameOnly && !NATRON_PYTHON_NAMESPACE::isPythonFunctionName( (*it)->pythonFunction ) ) {
            _gui->getApp()->appendPlainTextToScriptEditor( "The Python panel " + (*it)->name + " is not restored: " + (*it)->pythonFunction +
                                                           " is not a function name (such as createMyPanel or myModule.createMyPanel)" );
            continue;
        }
        // and a function defined in Python, as registerPythonPanel() asks: no other callable (a built-in function, a
        // method of the API, such as one that quits Natron or closes the project)
        if (functionNameOnly) {
            const std::string check = "if not __import__('inspect').isfunction(" + (*it)->pythonFunction + "):\n"
                                      "    raise TypeError('not a function defined in Python')\n";
            std::string err;
            if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(check, &err, 0) ) {
                _gui->getApp()->appendPlainTextToScriptEditor( "The Python panel " + (*it)->name + " is not restored: " + (*it)->pythonFunction +
                                                               " is not a function defined in Python\n" + err );
                continue;
            }
        }
        std::string script = (*it)->pythonFunction + "()\n";
        std::string err, output;
        if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
            _gui->getApp()->appendPlainTextToScriptEditor(err);
        } else {
            if ( !output.empty() ) {
                _gui->getApp()->appendPlainTextToScriptEditor(output);
            }
        }
        // the panel that the function registered: by its label, which ProjectGuiSerialization::initialize() saves, or
        // else by its script name (the tabs are registered by script name), so that a panel whose script name is the
        // label of another doesn't get its data
        const RegisteredTabs& registeredTabs = _gui->getRegisteredTabs();
        NATRON_PYTHON_NAMESPACE::PyPanel* panel = 0;
        for (RegisteredTabs::const_iterator found = registeredTabs.begin(); found != registeredTabs.end() && !panel; ++found) {
            NATRON_PYTHON_NAMESPACE::PyPanel* isPanel = dynamic_cast<NATRON_PYTHON_NAMESPACE::PyPanel*>(found->second.first);
            if ( isPanel && (isPanel->getLabel() == (*it)->name) ) {
                panel = isPanel;
            }
        }
        if (!panel) {
            RegisteredTabs::const_iterator found = registeredTabs.find( (*it)->name );
            if ( found != registeredTabs.end() ) {
                panel = dynamic_cast<NATRON_PYTHON_NAMESPACE::PyPanel*>(found->second.first);
            }
        }
        if (panel) {
            panel->restore( QString::fromUtf8( (*it)->userData.c_str() ) );
            for (std::list<KnobSerializationPtr>::iterator it2 = (*it)->knobs.begin(); it2 != (*it)->knobs.end(); ++it2) {
                NATRON_PYTHON_NAMESPACE::Param* param = panel->getParam( QString::fromUtf8( (*it2)->getName().c_str() ) );
                if (param) {
                    param->getInternalKnob()->clone( (*it2)->getKnob() );
                    delete param;
                }
            }
        }
    }

    // we have to give the tr() context explicitly due to a bug in lupdate
    _gui->getApp()->updateProjectLoadStatus( QObject::tr("Restoring layout", "ProjectGui") );

    // the histograms, by their saved names (empty in the files of Natron 2.5 and older: histogram1, histogram2...), in
    // the pane of the Viewers, before the layout, which finds them by those names and moves them to their panes
    const std::list<std::string> & histograms = obj.getHistograms();
    std::list<Histogram*> restoredHistograms;
    for (std::list<std::string>::const_iterator it = histograms.begin(); it != histograms.end(); ++it) {
        Histogram* h = _gui->addNewHistogram(*it);
        _gui->appendTabToDefaultViewerPane(h, h);
        restoredHistograms.push_back(h);
    }

    // For auto-saves, always load the workspace. A project saved in background mode from a file without one (a
    // Python project, see Project::saveProjectInternal()) has none: keep the current one.
    const bool hasWorkspace = obj.getVersion() < PROJECT_GUI_SERIALIZATION_MAJOR_OVERHAUL || !obj.getGuiLayout()._windows.empty();
    bool loadWorkspace = hasWorkspace && ( isAutosave || appPTR->getCurrentSettings()->getLoadProjectWorkspce() );
    if (loadWorkspace) {
        _gui->restoreLayout( true, obj.getVersion() < PROJECT_GUI_SERIALIZATION_MAJOR_OVERHAUL, obj.getGuiLayout() );
        // a histogram that the layout doesn't place (renamed by addNewHistogram(), or missing from the layout) goes back
        // to the pane of the Viewers
        for (std::list<Histogram*>::const_iterator it = restoredHistograms.begin(); it != restoredHistograms.end(); ++it) {
            if ( !(*it)->getParentPane() ) {
                _gui->appendTabToDefaultViewerPane(*it, *it);
            }
        }
    }

    // the Viewers, by the fully qualified names that ProjectGuiSerialization::initialize() saves (the script names of the
    // Viewers at the top level, the only ones that the files of Natron 2.5 and older restore); after the layout, which sizes them (see
    // ViewerTab::restoreProjection())
    const std::map<std::string, ViewerData > & viewersProjections = obj.getViewersProjections();
    double leftBound, rightBound;
    _project.lock()->getFrameRange(&leftBound, &rightBound);
    for (std::map<std::string, ViewerData >::const_iterator it = viewersProjections.begin(); it != viewersProjections.end(); ++it) {
        NodePtr node = getInternalProject()->getNodeByFullySpecifiedName(it->first);
        ViewerInstance* viewer = node ? node->isEffectViewer() : 0;
        if (viewer) {
            restoreViewerData(_gui, viewer, it->second, leftBound, rightBound);
        }
    }

    if (obj.getVersion() < PROJECT_GUI_SERIALIZATION_NODEGRAPH_ZOOM_TO_POINT) {
        _gui->getNodeGraph()->clearSelection();
    }

    _gui->getScriptEditor()->setInputScript( QString::fromUtf8( obj.getInputScript().c_str() ) );
    _gui->centerAllNodeGraphsWithTimer();
} // restore

NodesGuiList
ProjectGui::getVisibleNodes() const
{
    return _gui->getVisibleNodes_mt_safe();
}

void
ProjectGui::clearColorPickers()
{
    while ( !_colorPickersEnabled.empty() ) {
        _colorPickersEnabled.front()->setPickingEnabled(false);
    }

    _colorPickersEnabled.clear();
}

void
ProjectGui::registerNewColorPicker(KnobColorPtr knob)
{
    clearColorPickers();
    _colorPickersEnabled.push_back(knob);
}

void
ProjectGui::removeColorPicker(KnobColorPtr knob)
{
    std::vector<KnobColorPtr>::iterator found = std::find(_colorPickersEnabled.begin(), _colorPickersEnabled.end(), knob);

    if ( found != _colorPickersEnabled.end() ) {
        _colorPickersEnabled.erase(found);
    }
}

void
ProjectGui::setPickersColor(double r,
                            double g,
                            double b,
                            double a)
{
    if ( _colorPickersEnabled.empty() ) {
        return;
    }
    KnobColorPtr first = _colorPickersEnabled.front();

    for (U32 i = 0; i < _colorPickersEnabled.size(); ++i) {
        if ( !_colorPickersEnabled[i]->areAllDimensionsEnabled() ) {
            _colorPickersEnabled[i]->activateAllDimensions();
        }
        if (_colorPickersEnabled[i]->getDimension() == 3) {
            _colorPickersEnabled[i]->setValues(r, g, b, ViewSpec::all(), eValueChangedReasonNatronGuiEdited);
        } else {
            _colorPickersEnabled[i]->setValues(r, g, b, a, ViewSpec::all(), eValueChangedReasonNatronGuiEdited);
        }
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_ProjectGui.cpp"
