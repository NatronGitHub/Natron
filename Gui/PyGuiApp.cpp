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

#include "PyGuiApp.h"

#include <algorithm> // max
#include <cstdio> // snprintf
#include <stdexcept>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QColorDialog>
#include <QCoreApplication>
#include <QImage>
#include <QThread>
#include <QPainter>
#include <QPixmap>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/Image.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/PyNodeGroup.h"
#include "Engine/AppManager.h"
#include "Engine/PyNode.h"
#include "Engine/PyParameter.h" // ColorTuple
#include "Engine/ScriptObject.h"
#include "Engine/TimeLine.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#include "Gui/Gui.h"
#include "Gui/NodeGraph.h"
#include "Gui/NodeGui.h"
#include "Gui/GuiApplicationManager.h" // appPTR
#include "Gui/PanelWidget.h"
#include "Gui/PythonPanels.h"
#include "Gui/SequenceFileDialog.h"
#include "Gui/TabWidget.h"
#include "Gui/ViewerGL.h" // includes glad before QOpenGLWidget
#include "Gui/ViewerTab.h"

NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

GuiApp::GuiApp(const GuiAppInstancePtr& app)
    : App(app)
    , _app(app)
{
}

GuiApp::~GuiApp()
{
}

Gui*
GuiApp::getGui() const
{
    return getInternalGuiApp()->getGui();
}

PyModalDialog*
GuiApp::createModalDialog()
{
    if ( raiseIfNotMainThread("GuiApp.createModalDialog()") ) {
        return 0;
    }
    PyModalDialog* ret = new PyModalDialog( getInternalGuiApp()->getGui() );

    return ret;
}

PyTabWidget*
GuiApp::getTabWidget(const QString& name) const
{
    const std::list<TabWidget*>& tabs = getInternalGuiApp()->getGui()->getPanes();

    for (std::list<TabWidget*>::const_iterator it = tabs.begin(); it != tabs.end(); ++it) {
        if ( (*it)->objectName_mt_safe() == name ) {
            return new PyTabWidget(*it);
        }
    }

    return 0;
}

PyTabWidget*
GuiApp::getActiveTabWidget() const
{
    TabWidget* tab =  getInternalGuiApp()->getGui()->getLastEnteredTabWidget();

    if (!tab) {
        return 0;
    }

    return new PyTabWidget(tab);
}

void
GuiApp::restoreDefaultLayout()
{
    if ( !raiseIfNotMainThread("GuiApp.restoreDefaultLayout()") ) {
        getInternalGuiApp()->getGui()->restoreDefaultLayout();
    }
}

bool
GuiApp::moveTab(const QString& scriptName,
                PyTabWidget* pane)
{
    if ( raiseIfNotMainThread("GuiApp.moveTab()") ) {
        return false;
    }
    TabWidget* where = pane ? pane->getInternalTabWidget() : 0;

    if (!where) {
        PyErr_SetString(PyExc_RuntimeError, pane ? "The pane was closed" : "No pane given");

        return false;
    }

    PanelWidget* w;
    ScriptObject* o;

    getInternalGuiApp()->getGui()->findExistingTab(scriptName.toStdString(), &w, &o);
    if (!w || !o) {
        return false;
    }

    return TabWidget::moveTab(w, o, where);
}

void
GuiApp::registerPythonPanel(PyPanel* panel,
                            const QString& pythonFunction)
{
    if ( raiseIfNotMainThread("GuiApp.registerPythonPanel()") ) {
        return;
    }
    getInternalGuiApp()->getGui()->registerPyPanel( panel, pythonFunction.toStdString() );
}

void
GuiApp::unregisterPythonPanel(PyPanel* panel)
{
    if ( raiseIfNotMainThread("GuiApp.unregisterPythonPanel()") ) {
        return;
    }
    getInternalGuiApp()->getGui()->unregisterPyPanel(panel);
}

QString
GuiApp::getFilenameDialog(const QStringList& filters,
                          const QString& location) const
{
    if ( raiseIfNotMainThread("GuiApp.getFilenameDialog()") ) {
        return QString();
    }
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the file dialog counts as cancelled
        Dialogs::printDismissedDialog( "getFilenameDialog", tr("File dialog not shown, cancelled.").toStdString() );

        return QString();
    }
    Gui* gui = getInternalGuiApp()->getGui();
    std::vector<std::string> f;

    for (QStringList::const_iterator it = filters.begin(); it != filters.end(); ++it) {
        f.push_back( it->toStdString() );
    }
    SequenceFileDialog dialog(gui,
                              f,
                              false,
                              SequenceFileDialog::eFileDialogModeOpen,
                              location.toStdString(),
                              gui,
                              false);
    if ( dialog.exec() ) {
        QString ret = QString::fromUtf8( dialog.selectedFiles().c_str() );

        return ret;
    }

    return QString();
}

QString
GuiApp::getSequenceDialog(const QStringList& filters,
                          const QString& location) const
{
    if ( raiseIfNotMainThread("GuiApp.getSequenceDialog()") ) {
        return QString();
    }
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the file dialog counts as cancelled
        Dialogs::printDismissedDialog( "getSequenceDialog", tr("File dialog not shown, cancelled.").toStdString() );

        return QString();
    }
    Gui* gui = getInternalGuiApp()->getGui();
    std::vector<std::string> f;

    for (QStringList::const_iterator it = filters.begin(); it != filters.end(); ++it) {
        f.push_back( it->toStdString() );
    }
    SequenceFileDialog dialog(gui,
                              f,
                              true,
                              SequenceFileDialog::eFileDialogModeOpen,
                              location.toStdString(),
                              gui,
                              false);
    if ( dialog.exec() ) {
        QString ret = QString::fromUtf8( dialog.selectedFiles().c_str() );

        return ret;
    }

    return QString();
}

QString
GuiApp::getDirectoryDialog(const QString& location) const
{
    if ( raiseIfNotMainThread("GuiApp.getDirectoryDialog()") ) {
        return QString();
    }
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the file dialog counts as cancelled
        Dialogs::printDismissedDialog( "getDirectoryDialog", tr("File dialog not shown, cancelled.").toStdString() );

        return QString();
    }
    Gui* gui = getInternalGuiApp()->getGui();
    std::vector<std::string> f;
    SequenceFileDialog dialog(gui,
                              f,
                              false,
                              SequenceFileDialog::eFileDialogModeDir,
                              location.toStdString(),
                              gui,
                              false);

    if ( dialog.exec() ) {
        QString ret = QString::fromUtf8( dialog.selectedDirectory().c_str() );

        return ret;
    }

    return QString();
}

QString
GuiApp::saveFilenameDialog(const QStringList& filters,
                           const QString& location) const
{
    if ( raiseIfNotMainThread("GuiApp.saveFilenameDialog()") ) {
        return QString();
    }
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the file dialog counts as cancelled
        Dialogs::printDismissedDialog( "saveFilenameDialog", tr("File dialog not shown, cancelled.").toStdString() );

        return QString();
    }
    Gui* gui = getInternalGuiApp()->getGui();
    std::vector<std::string> f;

    for (QStringList::const_iterator it = filters.begin(); it != filters.end(); ++it) {
        // The dialog wants extensions ("txt"); "*.txt" would give "name.*.txt" (#825)
        f.push_back( ( it->startsWith( QString::fromUtf8("*.") ) ? it->mid(2) : *it ).toStdString() );
    }
    SequenceFileDialog dialog(gui,
                              f,
                              false,
                              SequenceFileDialog::eFileDialogModeSave,
                              location.toStdString(),
                              gui,
                              false);
    if ( dialog.exec() ) {
        QString ret = QString::fromUtf8( dialog.filesToSave().c_str() );

        return ret;
    }

    return QString();
}

QString
GuiApp::saveSequenceDialog(const QStringList& filters,
                           const QString& location) const
{
    if ( raiseIfNotMainThread("GuiApp.saveSequenceDialog()") ) {
        return QString();
    }
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the file dialog counts as cancelled
        Dialogs::printDismissedDialog( "saveSequenceDialog", tr("File dialog not shown, cancelled.").toStdString() );

        return QString();
    }
    Gui* gui = getInternalGuiApp()->getGui();
    std::vector<std::string> f;

    for (QStringList::const_iterator it = filters.begin(); it != filters.end(); ++it) {
        // The dialog wants extensions ("txt"); "*.txt" would give "name.*.txt" (#825)
        f.push_back( ( it->startsWith( QString::fromUtf8("*.") ) ? it->mid(2) : *it ).toStdString() );
    }
    SequenceFileDialog dialog(gui,
                              f,
                              true,
                              SequenceFileDialog::eFileDialogModeSave,
                              location.toStdString(),
                              gui,
                              false);
    if ( dialog.exec() ) {
        QString ret = QString::fromUtf8( dialog.filesToSave().c_str() );

        return ret;
    }

    return QString();
}

ColorTuple
GuiApp::getRGBColorDialog() const
{
    if ( raiseIfNotMainThread("GuiApp.getRGBColorDialog()") ) {
        ColorTuple none = {0., 0., 0., 0.};

        return none;
    }
    ColorTuple ret;

    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the colour dialog counts as cancelled
        Dialogs::printDismissedDialog( "getRGBColorDialog", tr("Colour dialog not shown, cancelled.").toStdString() );
        ret.r = ret.g = ret.b = ret.a = 0.;

        return ret;
    }
    QColorDialog dialog;

    if ( GuiApplicationManager::execModalDialog(&dialog) ) {
        QColor color = dialog.currentColor();

        ret.r = color.redF();
        ret.g = color.greenF();
        ret.b = color.blueF();
        ret.a = 1.;
    } else {
        ret.r = ret.g = ret.b = ret.a = 0.;
    }

    return ret;
}

std::list<Effect*>
GuiApp::getSelectedNodes(Group* group) const
{
    std::list<Effect*> ret;
    NodeGraph* graph = 0;

    if ( raiseIfEffectDeleted( dynamic_cast<const Effect*>(group) ) ) {
        return ret;
    }
    if (group) {
        Effect* isEffect = dynamic_cast<Effect*>(group);
        if (isEffect) {
            NodeGroup* nodeGrp = isEffect->getInternalNode()->isEffectGroup();
            if (nodeGrp) {
                NodeGraphI* graph_i  = nodeGrp->getNodeGraph();
                if (graph_i) {
                    graph = dynamic_cast<NodeGraph*>(graph_i);
                    assert(graph);
                    if (!graph) {
                        throw std::logic_error("");
                    }
                }
            }
        }
    } else {
        graph = getInternalGuiApp()->getGui()->getLastSelectedGraph();
    }
    if (!graph) {
        graph = getInternalGuiApp()->getGui()->getNodeGraph();
    }
    assert(graph);
    if (!graph) {
        throw std::logic_error("");
    }
    const NodesGuiList& nodes = graph->getSelectedNodes();
    for (NodesGuiList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        NodePtr node = (*it)->getNode();
        if ( node->isActivated() && !node->getParentMultiInstance() ) {
            ret.push_back( new Effect(node) );
        }
    }

    return ret;
}

void
GuiApp::selectNode(Effect* effect,
                   bool clearPreviousSelection)
{
    if ( raiseIfNotMainThread("GuiApp.selectNode()") || !effect || raiseIfEffectDeleted(effect) ||
         appPTR->isBackground() ) {
        return;
    }
    NodeCollectionPtr collection = effect->getInternalNode()->getGroup();
    if (!collection) {
        return;
    }

    NodeGuiPtr nodeUi = std::dynamic_pointer_cast<NodeGui>( effect->getInternalNode()->getNodeGui() );
    if (!nodeUi) {
        return;
    }
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( collection.get() );
    NodeGraph* graph = 0;
    if (isGroup) {
        graph = dynamic_cast<NodeGraph*>( isGroup->getNodeGraph() );
    } else {
        graph = getInternalGuiApp()->getGui()->getNodeGraph();
    }
    assert(graph);
    if (!graph) {
        throw std::logic_error("invalid graph");
    }
    graph->selectNode(nodeUi, !clearPreviousSelection);
}

void
GuiApp::setSelection(const std::list<Effect*>& nodes)
{
    if ( raiseIfNotMainThread("GuiApp.setSelection()") ) {
        return;
    }
    for (std::list<Effect*>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( raiseIfEffectDeleted(*it) ) {
            return;
        }
    }
    if ( appPTR->isBackground() ) {
        return;
    }
    NodesGuiList selection;
    NodeCollectionPtr collection;
    bool printWarn = false;
    for (std::list<Effect*>::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        NodeGuiPtr nodeUi = std::dynamic_pointer_cast<NodeGui>( (*it)->getInternalNode()->getNodeGui() );
        if (!nodeUi) {
            continue;
        }
        if (!collection) {
            collection = (*it)->getInternalNode()->getGroup();
        } else {
            if ( (*it)->getInternalNode()->getGroup() != collection ) {
                ///Group mismatch
                printWarn = true;
                continue;
            }
        }
        selection.push_back(nodeUi);
    }
    if (printWarn) {
        getInternalGuiApp()->appendPlainTextToScriptEditor( tr("Python: Invalid selection from setSelection(): Some nodes in the list do not belong to the same group.").toStdString() );
    } else {
        NodeGroup* isGroup = dynamic_cast<NodeGroup*>( collection.get() );
        NodeGraph* graph = 0;
        if (isGroup) {
            graph = dynamic_cast<NodeGraph*>( isGroup->getNodeGraph() );
        } else {
            graph = getInternalGuiApp()->getGui()->getNodeGraph();
        }
        assert(graph);
        if (!graph) {
            throw std::logic_error("invalid graph");
        }
        graph->setSelection(selection);
    }
}

void
GuiApp::selectAllNodes(Group* group)
{
    if ( raiseIfNotMainThread("GuiApp.selectAllNodes()") || raiseIfEffectDeleted( dynamic_cast<const Effect*>(group) ) || appPTR->isBackground() ) {
        return;
    }
    NodeGraph* graph = 0;
    NodeCollectionPtr collection;
    NodeGroup* isGroup = 0;
    if (group) {
        collection = group->getInternalCollection();
        if (collection) {
            isGroup = dynamic_cast<NodeGroup*>( collection.get() );
            if (isGroup) {
                graph = dynamic_cast<NodeGraph*>( isGroup->getNodeGraph() );
            }
        }
    } else {
        graph = getInternalGuiApp()->getGui()->getLastSelectedGraph();
    }
    if (!graph) {
        graph = getInternalGuiApp()->getGui()->getNodeGraph();
    }
    assert(graph);
    if (!graph) {
        throw std::logic_error("invalid graph");
    }
    graph->selectAllNodes(false);
}


void
GuiApp::copySelectedNodes(Group* group)
{
    if ( raiseIfNotMainThread("GuiApp.copySelectedNodes()") || raiseIfEffectDeleted( dynamic_cast<const Effect*>(group) ) || appPTR->isBackground() ) {
        return;
    }
    NodeGraph* graph = 0;
    NodeCollectionPtr collection;
    NodeGroup* isGroup = 0;
    if (group) {
        collection = group->getInternalCollection();
        if (collection) {
            isGroup = dynamic_cast<NodeGroup*>( collection.get() );
            if (isGroup) {
                graph = dynamic_cast<NodeGraph*>( isGroup->getNodeGraph() );
            }
        }
    } else {
        graph = getInternalGuiApp()->getGui()->getLastSelectedGraph();
    }
    if (!graph) {
        graph = getInternalGuiApp()->getGui()->getNodeGraph();
    }
    assert(graph);
    if (!graph) {
        throw std::logic_error("invalid graph");
    }
    graph->copySelectedNodes();
}

void
GuiApp::pasteNodes(Group* group)
{
    if ( raiseIfNotMainThread("GuiApp.pasteNodes()") || raiseIfEffectDeleted( dynamic_cast<const Effect*>(group) ) || appPTR->isBackground() ) {
        return;
    }
    NodeGraph* graph = 0;
    NodeCollectionPtr collection;
    NodeGroup* isGroup = 0;
    if (group) {
        collection = group->getInternalCollection();
        if (collection) {
            isGroup = dynamic_cast<NodeGroup*>( collection.get() );
            if (isGroup) {
                graph = dynamic_cast<NodeGraph*>( isGroup->getNodeGraph() );
            }
        }
    } else {
        graph = getInternalGuiApp()->getGui()->getLastSelectedGraph();
    }
    if (!graph) {
        graph = getInternalGuiApp()->getGui()->getNodeGraph();
    }
    assert(graph);
    if (!graph) {
        throw std::logic_error("");
    }
    graph->pasteNodeClipBoards();
}

void
GuiApp::deselectNode(Effect* effect)
{
    if ( raiseIfNotMainThread("GuiApp.deselectNode()") || !effect || raiseIfEffectDeleted(effect) ||
         appPTR->isBackground() ) {
        return;
    }

    NodeCollectionPtr collection = effect->getInternalNode()->getGroup();
    if (!collection) {
        return;
    }

    NodeGuiPtr nodeUi = std::dynamic_pointer_cast<NodeGui>( effect->getInternalNode()->getNodeGui() );
    if (!nodeUi) {
        return;
    }
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( collection.get() );
    NodeGraph* graph = 0;
    if (isGroup) {
        graph = dynamic_cast<NodeGraph*>( isGroup->getNodeGraph() );
    } else {
        graph = getInternalGuiApp()->getGui()->getNodeGraph();
    }
    assert(graph);
    if (!graph) {
        throw std::logic_error("invalid graph");
    }
    graph->deselectNode(nodeUi);
}

void
GuiApp::clearSelection(Group* group)
{
    if ( raiseIfNotMainThread("GuiApp.clearSelection()") || raiseIfEffectDeleted( dynamic_cast<const Effect*>(group) ) || appPTR->isBackground() ) {
        return;
    }

    NodeGraph* graph = 0;
    NodeCollectionPtr collection;
    NodeGroup* isGroup = 0;
    if (group) {
        collection = group->getInternalCollection();
        if (collection) {
            isGroup = dynamic_cast<NodeGroup*>( collection.get() );
            if (isGroup) {
                graph = dynamic_cast<NodeGraph*>( isGroup->getNodeGraph() );
            }
        }
    } else {
        graph = getInternalGuiApp()->getGui()->getLastSelectedGraph();
    }
    if (!graph) {
        graph = getInternalGuiApp()->getGui()->getNodeGraph();
    }
    assert(graph);
    if (!graph) {
        throw std::logic_error("invalid graph");
    }
    graph->clearSelection();
}

PyViewer*
GuiApp::getViewer(const QString& scriptName) const
{
    NodePtr ptr = getInternalGuiApp()->getNodeByFullySpecifiedName( scriptName.toStdString() );

    if ( !ptr || !ptr->isActivated() ) {
        return 0;
    }

    ViewerInstance* viewer = ptr->isEffectViewer();
    if (!viewer) {
        return 0;
    }

    return new PyViewer(ptr);
}

PyViewer*
GuiApp::getActiveViewer() const
{
    ViewerTab* tab = getInternalGuiApp()->getGui()->getActiveViewer();

    if (!tab) {
        return 0;
    }
    ViewerInstance* instance = tab->getInternalNode();
    if (!instance) {
        return 0;
    }
    NodePtr node = instance->getNode();
    if (!node) {
        return 0;
    }

    return new PyViewer(node);
}

PyPanel*
GuiApp::getUserPanel(const QString& scriptName) const
{
    PanelWidget* w = getInternalGuiApp()->getGui()->findExistingTab( scriptName.toStdString() );

    if (!w) {
        return 0;
    }

    return dynamic_cast<PyPanel*>( w->getWidget() );
}

void
GuiApp::renderBlocking(Effect* writeNode,
                       int firstFrame,
                       int lastFrame,
                       int frameStep,
                       double renderScale)
{
    // one task of renderBlocking(tasks), as in App::render()
    renderInternal( true, std::list<Effect*>(1, writeNode), std::list<int>(1, firstFrame), std::list<int>(1, lastFrame),
                    std::list<int>(1, frameStep), std::list<double>(1, renderScale) );
}

void
GuiApp::renderBlocking(const std::list<Effect*>& effects,
                       const std::list<int>& firstFrames,
                       const std::list<int>& lastFrames,
                       const std::list<int>& frameSteps,
                       const std::list<double>& renderScales)
{
    renderInternal(true, effects, firstFrames, lastFrames, frameSteps, renderScales);
}

// Whether the Viewer node of a PyViewer is active: its functions do nothing while it is deactivated (e.g. deleted and
// kept for undo), and raise RuntimeError("The node was destroyed"), as the Effect's do, once it is freed (Effect.destroy()
// outside an undo group).
static bool
isViewerActive(const NodePtr& node)
{
    if (!node) {
        raiseIfNodeDeleted(nullptr, true);

        return false;
    }

    return node->isActivated();
}

PyViewer::PyViewer(const NodePtr& node)
    : _node(node)
{
    ViewerInstance* viewer = node->isEffectViewer();

    assert(viewer);
    ViewerGL* viewerGL = dynamic_cast<ViewerGL*>( viewer->getUiContext() );
    _viewer = viewerGL ? viewerGL->getViewerTab() : NULL;
    assert(_viewer);
}

PyViewer::~PyViewer()
{
}

// The GUI functions may only run in the main thread: some Python callbacks (e.g. afterFrameRender) run in
// render threads
static bool
isMainThread()
{
    return QThread::currentThread() == QCoreApplication::instance()->thread();
}

// True in the main thread, else raises RuntimeError
static bool
checkMainThread(const char* function)
{
    return !raiseIfNotMainThread(function);
}

void
PyViewer::seek(int frame)
{
    if ( !checkMainThread("PyViewer.seek()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->seek(frame);
}

int
PyViewer::getCurrentFrame()
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return 0;
    }

    return getInternalNode()->getApp()->getTimeLine()->currentFrame();
}

void
PyViewer::startForward()
{
    if ( !checkMainThread("PyViewer.startForward()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->startPause(true);
}

void
PyViewer::startBackward()
{
    if ( !checkMainThread("PyViewer.startBackward()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->startBackward(true);
}

void
PyViewer::pause()
{
    if ( !checkMainThread("PyViewer.pause()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->abortRendering();
}

void
PyViewer::redraw()
{
    if ( !checkMainThread("PyViewer.redraw()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->redrawGLWidgets();
}

ViewerGL*
PyViewer::getViewerGL() const
{
    if ( !isViewerActive( getInternalNode() ) || !_viewer ) {
        return 0;
    }

    return _viewer->getViewer();
}

void
PyViewer::fit()
{
    if ( checkMainThread("PyViewer.fit()") && getViewerGL() ) {
        _viewer->centerViewer();
    }
}

double
PyViewer::getZoom() const
{
    ViewerGL* gl = getViewerGL();

    return gl ? gl->getZoomFactor() : 1.;
}

void
PyViewer::setZoom(double zoom)
{
    if ( !(zoom > 0.) ) {
        PyErr_SetString(PyExc_ValueError, "the zoom factor must be positive");

        return;
    }
    if ( !checkMainThread("PyViewer.setZoom()") ) {
        return;
    }
    ViewerGL* gl = getViewerGL();
    if (!gl) {
        return;
    }
    gl->setZoomFactorAroundCenter(zoom);
    Q_EMIT gl->zoomChanged( std::max(1, (int)(100. * gl->getZoomFactor() + 0.5)) ); // the zoom menu
    gl->update();
}

Double2DTuple
PyViewer::getCenter() const
{
    Double2DTuple ret = {0., 0.};
    ViewerGL* gl = getViewerGL();

    if (gl) {
        const RectD r = gl->getViewportRect();
        ret.x = (r.x1 + r.x2) / 2.;
        ret.y = (r.y1 + r.y2) / 2.;
    }

    return ret;
}

void
PyViewer::setCenter(double x,
                    double y)
{
    if ( !checkMainThread("PyViewer.setCenter()") ) {
        return;
    }
    ViewerGL* gl = getViewerGL();
    if (gl) {
        gl->setCenter(x, y);
    }
}

Double2DTuple
PyViewer::canvasToWidget(double x,
                         double y) const
{
    Double2DTuple ret = {x, y};
    ViewerGL* gl = getViewerGL();

    if (gl) {
        const QPointF p = gl->toWidgetCoordinates( QPointF(x, y) );
        ret.x = p.x();
        ret.y = p.y();
    }

    return ret;
}

Double2DTuple
PyViewer::widgetToCanvas(double x,
                         double y) const
{
    Double2DTuple ret = {x, y};
    ViewerGL* gl = getViewerGL();

    if (gl) {
        const QPointF p = gl->toZoomCoordinates( QPointF(x, y) );
        ret.x = p.x();
        ret.y = p.y();
    }

    return ret;
}

ColorTuple
PyViewer::getPixel(double x,
                   double y,
                   int input) const
{
    ColorTuple ret = {0., 0., 0., 0.};
    ViewerGL* gl = getViewerGL();

    if ( PyErr_Occurred() ) { // RuntimeError: the node was destroyed
        return ret;
    }
    if ( (input != 0) && (input != 1) ) {
        PyErr_SetString(PyExc_ValueError, "input must be 0 (A) or 1 (B)");

        return ret;
    }
    if ( !checkMainThread("PyViewer.getPixel()") ) {
        return ret;
    }
    float r, g, b, a;
    unsigned int mipmapLevel;
    if ( !gl || !gl->getColorAt(x, y, true /*forceLinear*/, input, &r, &g, &b, &a, &mipmapLevel) ) {
        // PyErr_Format() has no floating-point conversions (Python 3.12+ raises SystemError on %g): format
        // the message first
        char msg[128];
        std::snprintf(msg, sizeof(msg), "the viewer shows no image at (%g, %g)", x, y);
        PyErr_SetString(PyExc_ValueError, msg);

        return ret;
    }
    ret.r = r;
    ret.g = g;
    ret.b = b;
    ret.a = a;

    return ret;
}

bool
PyViewer::getImage(RectD* bounds,
                   std::vector<float>* pixels,
                   int input,
                   const RectD* region) const
{
    ViewerGL* gl = getViewerGL();

    bounds->clear();
    pixels->clear();
    if ( PyErr_Occurred() ) { // RuntimeError: the node was destroyed
        return false;
    }
    if ( (input != 0) && (input != 1) ) {
        PyErr_SetString(PyExc_ValueError, "input must be 0 (A) or 1 (B)");

        return false;
    }
    if ( !checkMainThread("PyViewer.getImage()") ) {
        return false;
    }
    if ( !gl || !gl->getLinearImage(input, region ? *region : RectD(), bounds, pixels) ) {
        PyErr_SetString(PyExc_ValueError, "the viewer shows no image (in that region)");

        return false;
    }

    return true;
}

void
PyViewer::renderCurrentFrame(bool useCache)
{
    if ( !checkMainThread("PyViewer.renderCurrentFrame()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    if (useCache) {
        _viewer->getInternalNode()->renderCurrentFrame(false);
    } else {
        _viewer->refresh();
    }
}

void
PyViewer::setFrameRange(int firstFrame,
                        int lastFrame)
{
    if ( !checkMainThread("PyViewer.setFrameRange()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->setFrameRange(firstFrame, lastFrame);
}

void
PyViewer::getFrameRange(int* firstFrame,
                        int* lastFrame) const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->getTimelineBounds(firstFrame, lastFrame);
}

void
PyViewer::setPlaybackMode(PlaybackModeEnum mode)
{
    if ( !checkMainThread("PyViewer.setPlaybackMode()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->setPlaybackMode(mode);
}

PlaybackModeEnum
PyViewer::getPlaybackMode() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return ePlaybackModeLoop;
    }

    return _viewer->getPlaybackMode();
}

ViewerCompositingOperatorEnum
PyViewer::getCompositingOperator() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return eViewerCompositingOperatorNone;
    }

    return _viewer->getCompositingOperator();
}

void
PyViewer::setCompositingOperator(ViewerCompositingOperatorEnum op)
{
    if ( !checkMainThread("PyViewer.setCompositingOperator()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->setCompositingOperator(op);
}

int
PyViewer::getAInput() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return -1;
    }
    int a, b;
    _viewer->getInternalNode()->getActiveInputs(a, b);

    return a;
}

void
PyViewer::setAInput(int index)
{
    if ( !checkMainThread("PyViewer.setAInput()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    EffectInstancePtr input = _viewer->getInternalNode()->getInput(index);
    if (!input) {
        return;
    }
    _viewer->setInputA(index);
}

int
PyViewer::getBInput() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return -1;
    }
    int a, b;
    _viewer->getInternalNode()->getActiveInputs(a, b);

    return b;
}

void
PyViewer::setBInput(int index)
{
    if ( !checkMainThread("PyViewer.setBInput()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    EffectInstancePtr input = _viewer->getInternalNode()->getInput(index);
    if (!input) {
        return;
    }
    _viewer->setInputB(index);
}

void
PyViewer::setChannels(DisplayChannelsEnum channels)
{
    if ( !checkMainThread("PyViewer.setChannels()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    std::string c = ViewerTab::getChannelsString(channels);
    _viewer->setChannels(c);
}

DisplayChannelsEnum
PyViewer::getChannels() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return eDisplayChannelsRGB;
    }

    return _viewer->getChannels();
}

void
PyViewer::setProxyModeEnabled(bool enabled)
{
    if ( !checkMainThread("PyViewer.setProxyModeEnabled()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->setRenderScaleActivated(enabled);
}

bool
PyViewer::isProxyModeEnabled() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return false;
    }

    return _viewer->getRenderScaleActivated();
}

void
PyViewer::setProxyIndex(int index)
{
    if ( !checkMainThread("PyViewer.setProxyIndex()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->setMipmapLevel(index + 1);
}

int
PyViewer::getProxyIndex() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return 0;
    }

    return _viewer->getMipmapLevel() - 1;
}

void
PyViewer::setCurrentView(int index)
{
    if ( !checkMainThread("PyViewer.setCurrentView()") ) {
        return;
    }
    if (index < 0) {
        return;
    }
    if ( !isViewerActive( getInternalNode() ) ) {
        return;
    }
    _viewer->setCurrentView( ViewIdx(index) );
}

int
PyViewer::getCurrentView() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return 0;
    }

    return _viewer->getCurrentView().value();
}

double
PyViewer::getGain() const
{
    return isViewerActive( getInternalNode() ) ? _viewer->getGain() : 1.;
}

void
PyViewer::setGain(double gain)
{
    // the thread first, then the value, as the other setters
    if ( !checkMainThread("PyViewer.setGain()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    if ( !(gain > 0.) ) {
        PyErr_SetString(PyExc_ValueError, "the gain must be positive");

        return;
    }
    _viewer->setGain(gain);
}

double
PyViewer::getGamma() const
{
    return isViewerActive( getInternalNode() ) ? _viewer->getGamma() : 1.;
}

void
PyViewer::setGamma(double gamma)
{
    // the thread first, then the value, as the other setters
    if ( !checkMainThread("PyViewer.setGamma()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    if ( !(gamma > 0.) ) {
        PyErr_SetString(PyExc_ValueError, "the gamma must be positive");

        return;
    }
    _viewer->setGamma(gamma);
}

bool
PyViewer::isAutoContrastEnabled() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isAutoContrastEnabled();
}

void
PyViewer::setAutoContrastEnabled(bool enabled)
{
    if ( checkMainThread("PyViewer.setAutoContrastEnabled()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setAutoContrastEnabled(enabled);
    }
}

QString
PyViewer::getColorspace() const
{
    if ( !isViewerActive( getInternalNode() ) ) {
        return QString();
    }

    return QString::fromUtf8( _viewer->getColorSpace().c_str() );
}

void
PyViewer::setColorspace(const QString& colorspace)
{
    if ( !checkMainThread("PyViewer.setColorspace()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    const std::string name = colorspace.toStdString();
    _viewer->setColorSpace(name);
    if (_viewer->getColorSpace() != name) {
        PyErr_SetString( PyExc_ValueError, ("unknown viewer colorspace: " + name).c_str() );
    }
}

QString
PyViewer::getLayer() const
{
    return isViewerActive( getInternalNode() ) ? _viewer->getCurrentLayerName() : QString();
}

void
PyViewer::setLayer(const QString& layer)
{
    if ( checkMainThread("PyViewer.setLayer()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setCurrentLayers( layer, _viewer->getCurrentAlphaLayerName() );
    }
}

QString
PyViewer::getAlphaChannel() const
{
    return isViewerActive( getInternalNode() ) ? _viewer->getCurrentAlphaLayerName() : QString();
}

void
PyViewer::setAlphaChannel(const QString& channel)
{
    if ( checkMainThread("PyViewer.setAlphaChannel()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setCurrentLayers(_viewer->getCurrentLayerName(), channel);
    }
}

bool
PyViewer::isCheckerboardEnabled() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isCheckerboardEnabled();
}

void
PyViewer::setCheckerboardEnabled(bool enabled)
{
    if ( checkMainThread("PyViewer.setCheckerboardEnabled()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setCheckerboardEnabled(enabled);
    }
}

bool
PyViewer::isUserRoIEnabled() const
{
    ViewerGL* gl = getViewerGL();

    return gl && gl->isUserRegionOfInterestEnabled();
}

void
PyViewer::setUserRoIEnabled(bool enabled)
{
    if ( checkMainThread("PyViewer.setUserRoIEnabled()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setUserRoIEnabled(enabled);
    }
}

RectD
PyViewer::getUserRoI() const
{
    ViewerGL* gl = getViewerGL();

    return gl ? gl->getUserRegionOfInterest() : RectD();
}

void
PyViewer::setUserRoI(const RectD& roi)
{
    if ( !checkMainThread("PyViewer.setUserRoI()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    if ( (roi.x1 >= roi.x2) || (roi.y1 >= roi.y2) ) {
        PyErr_SetString(PyExc_ValueError, "the region of interest must not be empty");

        return;
    }
    _viewer->setUserRoI(roi);
}

bool
PyViewer::isClipToProjectEnabled() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isClippedToProject();
}

void
PyViewer::setClipToProjectEnabled(bool enabled)
{
    if ( checkMainThread("PyViewer.setClipToProjectEnabled()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setClipToProject(enabled);
    }
}

bool
PyViewer::isFullFrameProcessingEnabled() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isFullFrameProcessingEnabled();
}

void
PyViewer::setFullFrameProcessingEnabled(bool enabled)
{
    if ( checkMainThread("PyViewer.setFullFrameProcessingEnabled()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setFullFrameProcessing(enabled);
    }
}

double
PyViewer::getFps() const
{
    return isViewerActive( getInternalNode() ) ? _viewer->getDesiredFps() : 0.;
}

void
PyViewer::setFps(double fps)
{
    // the thread first, then the value, as the other setters
    if ( !checkMainThread("PyViewer.setFps()") || !isViewerActive( getInternalNode() ) ) {
        return;
    }
    if ( !(fps > 0.) ) {
        PyErr_SetString(PyExc_ValueError, "the frame rate must be positive");

        return;
    }
    _viewer->setDesiredFps(fps);
}

bool
PyViewer::isFpsLocked() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isFPSLocked();
}

void
PyViewer::setFpsLocked(bool locked)
{
    if ( checkMainThread("PyViewer.setFpsLocked()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setFPSLocked(locked);
    }
}

bool
PyViewer::isPaused(int input) const
{
    if ( (input != 0) && (input != 1) ) {
        PyErr_SetString(PyExc_ValueError, "the input must be 0 (A) or 1 (B)");

        return false;
    }

    return isViewerActive( getInternalNode() ) && _viewer->isViewerPaused(input);
}

void
PyViewer::setPaused(bool paused,
                    bool allInputs)
{
    if ( checkMainThread("PyViewer.setPaused()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setViewerPaused(paused, allInputs);
    }
}

bool
PyViewer::isLeftToolbarVisible() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isLeftToolbarVisible();
}

void
PyViewer::setLeftToolbarVisible(bool visible)
{
    if ( checkMainThread("PyViewer.setLeftToolbarVisible()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setLeftToolbarVisible(visible);
    }
}

bool
PyViewer::isRightToolbarVisible() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isRightToolbarVisible();
}

void
PyViewer::setRightToolbarVisible(bool visible)
{
    if ( checkMainThread("PyViewer.setRightToolbarVisible()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setRightToolbarVisible(visible);
    }
}

bool
PyViewer::isTopToolbarVisible() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isTopToolbarVisible();
}

void
PyViewer::setTopToolbarVisible(bool visible)
{
    if ( checkMainThread("PyViewer.setTopToolbarVisible()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setTopToolbarVisible(visible);
    }
}

bool
PyViewer::isPlayerVisible() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isPlayerVisible();
}

void
PyViewer::setPlayerVisible(bool visible)
{
    if ( checkMainThread("PyViewer.setPlayerVisible()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setPlayerVisible(visible);
    }
}

bool
PyViewer::isInfobarVisible() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isInfobarVisible();
}

void
PyViewer::setInfobarVisible(bool visible)
{
    if ( checkMainThread("PyViewer.setInfobarVisible()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setInfobarVisible(visible);
    }
}

bool
PyViewer::isTimelineVisible() const
{
    return isViewerActive( getInternalNode() ) && _viewer->isTimelineVisible();
}

void
PyViewer::setTimelineVisible(bool visible)
{
    if ( checkMainThread("PyViewer.setTimelineVisible()") && isViewerActive( getInternalNode() ) ) {
        _viewer->setTimelineVisible(visible);
    }
}

/**
 * @brief Renders widget into an image with QWidget::grab(), and pastes the framebuffer of
 * the visible QOpenGLWidget's it contains at their position: grab() may leave them black.
 **/
static QImage
grabWidgetWithOpenGL(QWidget* widget)
{
    QImage image = widget->grab().toImage(); // has the device pixel ratio of the widget

    if ( image.isNull() ) {
        return image;
    }
    QList<QOpenGLWidget*> glWidgets = widget->findChildren<QOpenGLWidget*>();
    if ( QOpenGLWidget* isGL = qobject_cast<QOpenGLWidget*>(widget) ) {
        glWidgets.prepend(isGL);
    }
    if ( glWidgets.isEmpty() ) {
        return image;
    }
    QPainter p(&image); // in logical (device-independent) pixels, like widget coordinates
    Q_FOREACH(QOpenGLWidget* gl, glWidgets) {
        if ( !gl->isVisible() || gl->visibleRegion().isEmpty() || (gl->width() <= 0) || (gl->height() <= 0) ) {
            continue;
        }
        // renders the widget (calls paintGL) and reads its framebuffer, in device pixels
        QImage fb = gl->grabFramebuffer();
        if ( fb.isNull() ) {
            continue;
        }
        // The framebuffer is displayed opaque, but grabFramebuffer() returns it as Format_RGB32 with the
        // framebuffer's alpha left in the unused byte (e.g. the viewer draws its image without blending, so
        // there it is the image's alpha; the histogram clears with alpha 0), and drawImage() copies that
        // byte into the screenshot. The conversion sets it to 255 (no Natron GL widget requests an alpha
        // buffer, so the image is always Format_RGB32; Qt 5.15 and Qt 6 read it back the same way).
        fb = fb.convertToFormat(QImage::Format_ARGB32_Premultiplied);
        const QPoint pos = (gl == widget) ? QPoint(0, 0) : gl->mapTo( widget, QPoint(0, 0) );
        // only paint the part of the GL widget that is not hidden by its parents (e.g. a scroll area)
        p.save();
        p.setClipRegion( gl->visibleRegion().translated(pos) );
        p.drawImage( QRect( pos, gl->size() ), fb );
        p.restore();
    }
    p.end();

    return image;
}

bool
GuiApp::saveScreenshot(const QString& filePath,
                       const QString& scriptName) const
{
    if ( !isMainThread() ) {
        return false;
    }
    GuiAppInstancePtr app = getInternalGuiApp();
    Gui* gui = app ? app->getGui() : 0;

    if ( !gui || filePath.isEmpty() ) {
        return false;
    }
    QWidget* widget = 0;
    if ( scriptName.isEmpty() ) {
        widget = gui; // the main window
    } else {
        // a tab: "Viewer1", "nodeGraph", "properties", "curveEditor", "dopeSheetEditor", a Python panel...
        PanelWidget* panel = gui->findExistingTab( scriptName.toStdString() );
        if (panel) {
            widget = panel->getWidget();
        } else {
            // a pane: "pane1", ...
            const std::list<TabWidget*>& panes = gui->getPanes();
            for (std::list<TabWidget*>::const_iterator it = panes.begin(); it != panes.end(); ++it) {
                if ( (*it)->objectName_mt_safe() == scriptName ) {
                    widget = *it;
                    break;
                }
            }
        }
    }
    if ( !widget || !widget->isVisible() ) {
        return false;
    }
    QImage image = grabWidgetWithOpenGL(widget);
    if ( image.isNull() ) {
        return false;
    }

    return image.save(filePath);
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT
