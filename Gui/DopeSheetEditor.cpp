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

#include "DopeSheetEditor.h"

#include <algorithm> // max
#include <stdexcept>

#include <QHBoxLayout>
#include <QTimer>
#include <QPushButton>
#include <QScrollBar>
#include <QSplitter>
#include <QKeyEvent>

#include "Gui/ActionShortcuts.h"
#include "Gui/DopeSheet.h"
#include "Gui/NodeUndoHistory.h"
#include "Gui/DopeSheetHierarchyView.h"
#include "Gui/DopeSheetView.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/GuiDefines.h"
#include "Gui/NodeGui.h"
#include "Gui/GuiMacros.h"
#include "Engine/TimeLine.h"

NATRON_NAMESPACE_ENTER

////////////////////////// DopeSheetEditor //////////////////////////

class DopeSheetEditorPrivate
{
public:
    DopeSheetEditorPrivate(DopeSheetEditor *qq);

    /* attributes */
    DopeSheetEditor *q_ptr;
    QVBoxLayout *mainLayout;
    DopeSheet *model;
    QSplitter *splitter;
    HierarchyView *hierarchyView;
    DopeSheetView *dopeSheetView;
};

DopeSheetEditorPrivate::DopeSheetEditorPrivate(DopeSheetEditor *qq)
    : q_ptr(qq)
    , mainLayout(0)
    , model(0)
    , splitter(0)
    , hierarchyView(0)
    , dopeSheetView(0)
{}

/**
 * @brief DopeSheetEditor::DopeSheetEditor
 *
 * Creates a DopeSheetEditor.
 */
DopeSheetEditor::DopeSheetEditor(Gui *gui,
                                 TimeLinePtr timeline,
                                 QWidget *parent)
    : QWidget(parent),
    PanelWidget(this, gui),
    _imp( new DopeSheetEditorPrivate(this) )
{
    setObjectName( QString::fromUtf8("DopeSheetEditor") );
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    _imp->mainLayout = new QVBoxLayout(this);
    _imp->mainLayout->setContentsMargins(0, 0, 0, 0);
    _imp->mainLayout->setSpacing(0);

    _imp->splitter = new QSplitter(Qt::Horizontal, this);
    _imp->splitter->setHandleWidth(1);

    _imp->model = new DopeSheet(gui, this, timeline);

    _imp->hierarchyView = new HierarchyView(_imp->model, gui, _imp->splitter);
    _imp->hierarchyView->setObjectName( QString::fromUtf8("DopeSheetHierarchy") );

    _imp->splitter->addWidget(_imp->hierarchyView);
    _imp->splitter->setStretchFactor(0, 1);

    _imp->dopeSheetView = new DopeSheetView(_imp->model, _imp->hierarchyView, gui, timeline, _imp->splitter);
    _imp->dopeSheetView->setObjectName( QString::fromUtf8("DopeSheetView") );

    _imp->splitter->addWidget(_imp->dopeSheetView);
    _imp->splitter->setStretchFactor(1, 5);

    _imp->mainLayout->addWidget(_imp->splitter);

    // Main model -> HierarchyView connections
    connect( _imp->model, SIGNAL(nodeAdded(DSNode*)),
             _imp->hierarchyView, SLOT(onNodeAdded(DSNode*)) );

    connect( _imp->model, SIGNAL(nodeAboutToBeRemoved(DSNode*)),
             _imp->hierarchyView, SLOT(onNodeAboutToBeRemoved(DSNode*)) );

    connect( _imp->model, SIGNAL(keyframeSetOrRemoved(DSKnob*)),
             _imp->hierarchyView, SLOT(onKeyframeSetOrRemoved(DSKnob*)) );

    connect( _imp->model->getSelectionModel(), SIGNAL(keyframeSelectionChangedFromModel(bool)),
             _imp->hierarchyView, SLOT(onKeyframeSelectionChanged(bool)) );

    // Main model -> DopeSheetView connections
    connect( _imp->model, SIGNAL(nodeAdded(DSNode*)),
             _imp->dopeSheetView, SLOT(onNodeAdded(DSNode*)) );

    connect( _imp->model, SIGNAL(nodeAboutToBeRemoved(DSNode*)),
             _imp->dopeSheetView, SLOT(onNodeAboutToBeRemoved(DSNode*)) );

    connect( _imp->model, SIGNAL(modelChanged()),
             _imp->dopeSheetView, SLOT(redraw()) );

    connect( _imp->model->getSelectionModel(), SIGNAL(keyframeSelectionChangedFromModel(bool)),
             _imp->dopeSheetView, SLOT(onKeyframeSelectionChanged()) );

    // HierarchyView -> DopeSheetView connections
    connect( _imp->hierarchyView->verticalScrollBar(), SIGNAL(valueChanged(int)),
             _imp->dopeSheetView, SLOT(onHierarchyViewScrollbarMoved(int)) );

    connect( _imp->hierarchyView, SIGNAL(itemExpanded(QTreeWidgetItem*)),
             _imp->dopeSheetView, SLOT(onHierarchyViewItemExpandedOrCollapsed(QTreeWidgetItem*)) );

    connect( _imp->hierarchyView, SIGNAL(itemCollapsed(QTreeWidgetItem*)),
             _imp->dopeSheetView, SLOT(onHierarchyViewItemExpandedOrCollapsed(QTreeWidgetItem*)) );
}

DopeSheetEditor::~DopeSheetEditor()
{}

void
DopeSheetEditor::addNode(NodeGuiPtr nodeGui)
{
    _imp->model->addNode(nodeGui);
}

void
DopeSheetEditor::removeNode(NodeGui *node)
{
    _imp->model->removeNode(node);
}

void
DopeSheetEditor::forgetUndoHistoryOf(const Node* node)
{
    forgetUndoHistoryOfNode(getUndoStack(), node);
}

void
DopeSheetEditor::centerOn(double xMin,
                          double xMax)
{
    _imp->dopeSheetView->centerOn(xMin, xMax);
}

void
DopeSheetEditor::refreshSelectionBboxAndRedrawView()
{
    _imp->dopeSheetView->refreshSelectionBboxAndRedraw();
}

int
DopeSheetEditor::getTimelineCurrentTime() const
{
    return getGui()->getApp()->getTimeLine()->currentFrame();
}

DopeSheetView*
DopeSheetEditor::getDopesheetView() const
{
    return _imp->dopeSheetView;
}

HierarchyView*
DopeSheetEditor::getHierarchyView() const
{
    return _imp->hierarchyView;
}

void
DopeSheetEditor::setTreeWidgetWidth(int width)
{
    // QSplitter::setSizes() shares the splitter in proportion to the sizes it gets: they must add up to its width.
    // A splitter never shown (the editor in a tab not shown yet) has no width: the width is given when it is shown
    // (showEvent()). A size of 0 would collapse the view, which then stays collapsed.
    const QList<int> current = _imp->splitter->sizes();
    int total = 0;
    for (int i = 0; i < current.size(); ++i) {
        total += current[i];
    }
    if (total <= 0) {
        return;
    }
    _imp->hierarchyView->setCanResizeOtherWidget(false);
    QList<int> sizes;
    sizes << width << std::max(1, total - width);
    _imp->splitter->setSizes(sizes);
    _imp->hierarchyView->setCanResizeOtherWidget(true);
}

int
DopeSheetEditor::getTreeWidgetWidth() const
{
    const QList<int> sizes = _imp->splitter->sizes();

    return sizes.empty() ? 0 : sizes.front();
}

void
DopeSheetEditor::keyPressEvent(QKeyEvent* e)
{
    Qt::Key key = (Qt::Key)e->key();
    Qt::KeyboardModifiers modifiers = e->modifiers();
    bool accept = true;

    if ( isKeybind(kShortcutGroupNodegraph, kShortcutIDActionGraphRenameNode, modifiers, key) ) {
        _imp->model->renameSelectedNode();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionDopeSheetEditorDeleteKeys, modifiers, key) ) {
        _imp->dopeSheetView->deleteSelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionDopeSheetEditorFrameSelection, modifiers, key) ) {
        _imp->dopeSheetView->centerOnSelection();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionDopeSheetEditorSelectAllKeyframes, modifiers, key) ) {
        _imp->dopeSheetView->onSelectedAllTriggered();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionCurveEditorConstant, modifiers, key) ) {
        _imp->dopeSheetView->constantInterpSelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionCurveEditorLinear, modifiers, key) ) {
        _imp->dopeSheetView->linearInterpSelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionCurveEditorSmooth, modifiers, key) ) {
        _imp->dopeSheetView->smoothInterpSelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionCurveEditorCatmullrom, modifiers, key) ) {
        _imp->dopeSheetView->catmullRomInterpSelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionCurveEditorCubic, modifiers, key) ) {
        _imp->dopeSheetView->cubicInterpSelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionCurveEditorHorizontal, modifiers, key) ) {
        _imp->dopeSheetView->horizontalInterpSelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionCurveEditorBreak, modifiers, key) ) {
        _imp->dopeSheetView->breakInterpSelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionDopeSheetEditorCopySelectedKeyframes, modifiers, key) ) {
        _imp->dopeSheetView->copySelectedKeyframes();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionDopeSheetEditorPasteKeyframes, modifiers, key) ) {
        _imp->dopeSheetView->pasteKeyframesRelative();
    } else if ( isKeybind(kShortcutGroupDopeSheetEditor, kShortcutIDActionDopeSheetEditorPasteKeyframesAbsolute, modifiers, key) ) {
        _imp->dopeSheetView->pasteKeyframesAbsolute();
    } else {
        accept = false;
    }
    if (accept) {
        takeClickFocus();
        e->accept();
    } else {
        handleUnCaughtKeyPressEvent(e);
        QWidget::keyPressEvent(e);
    }
}

void
DopeSheetEditor::showEvent(QShowEvent* e)
{
    QWidget::showEvent(e);
    // the layout of the tree, shown, must not give the other one its width first (the tree gives it no width until
    // then)
    _imp->hierarchyView->setCanResizeOtherWidget(false);
    // with the sync on, the tree takes the width of the Curve Editor's, which it could not take while never shown; once
    // the splitter has laid out its widgets (when the event loop runs again)
    QTimer::singleShot(0, this, [this]() {
        Gui* gui = getGui();
        if ( gui && gui->isTripleSyncEnabled() ) {
            gui->syncTreeWidgetWidths(true);
        }
        _imp->hierarchyView->setCanResizeOtherWidget(true);
    });
}

void
DopeSheetEditor::keyReleaseEvent(QKeyEvent* e)
{
    handleUnCaughtKeyUpEvent(e);
    QWidget::keyReleaseEvent(e);
}

void
DopeSheetEditor::enterEvent(QtCompat::QEnterEvent *e)
{
    enterEventBase();
    QWidget::enterEvent(e);
}

void
DopeSheetEditor::leaveEvent(QEvent *e)
{
    leaveEventBase();
    QWidget::leaveEvent(e);
}

void
DopeSheetEditor::onInputEventCalled()
{
    takeClickFocus();
}

QUndoStack*
DopeSheetEditor::getUndoStack() const
{
    return _imp->model ? _imp->model->getUndoStack() : 0;
}

NATRON_NAMESPACE_EXIT
