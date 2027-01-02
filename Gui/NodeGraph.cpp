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

#include "NodeGraph.h"
#include "NodeGraphPrivate.h"

#include <cstdlib>
#include <set>
#include <map>
#include <vector>
#include <locale>
#include <algorithm> // min, max
#include <stdexcept>
#include <typeinfo>

#include "Engine/Backdrop.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Dot.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"

#include "Gui/BackdropGui.h"
#include "Gui/DotGui.h"
#include "Gui/Edge.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/GuiTest.h"
#include "Gui/Menu.h"
#include "Gui/NodeGui.h"
#include "Gui/NodeGraphTextItem.h"

#include "Global/QtCompat.h"

NATRON_NAMESPACE_ENTER
//using std::cout; using std::endl;


void
NodeGraph::makeFullyQualifiedLabel(Node* node,
                                   std::string* ret)
{
    NodeCollectionPtr parent = node->getGroup();
    NodeGroup* isParentGrp = dynamic_cast<NodeGroup*>( parent.get() );
    std::string toPreprend = node->getLabel();

    if (isParentGrp) {
        toPreprend.insert(0, "/");
    }
    ret->insert(0, toPreprend);
    if (isParentGrp) {
        makeFullyQualifiedLabel(isParentGrp->getNode().get(), ret);
    }
}

NodeGraph::NodeGraph(Gui* gui,
                     const NodeCollectionPtr& group,
                     QGraphicsScene* scene,
                     QWidget *parent)
    : QGraphicsView(scene, parent)
    , NodeGraphI()
    , PanelWidget(this, gui)
    , _imp( new NodeGraphPrivate(this, group) )
{
    group->setNodeGraphPointer(this);

    setAttribute(Qt::WA_MacShowFocusRect, 0);

    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( group.get() );
    if (isGrp) {
        std::string newName = isGrp->getNode()->getFullyQualifiedName();
        for (std::size_t i = 0; i < newName.size(); ++i) {
            if (newName[i] == '.') {
                newName[i] = '_';
            }
        }
        setScriptName(newName);
        std::string label;
        makeFullyQualifiedLabel(isGrp->getNode().get(), &label);
        setLabel(label);
        QObject::connect( isGrp->getNode().get(), SIGNAL(labelChanged(QString)), this, SLOT(onGroupNameChanged(QString)) );
        QObject::connect( isGrp->getNode().get(), SIGNAL(scriptNameChanged(QString)), this, SLOT(onGroupScriptNameChanged(QString)) );
    } else {
        setScriptName(kNodeGraphObjectName);
        setLabel( tr("Node Graph").toStdString() );
    }

    QObject::connect( &_imp->autoScrollTimer, SIGNAL(timeout()), this, SLOT(onAutoScrollTimerTriggered()) );
    QObject::connect( appPTR->getCurrentSettings().get(), SIGNAL(settingChanged(KnobI*)), this, SLOT(onSettingChanged(KnobI*)) );


    setMouseTracking(true);
    setCacheMode(CacheBackground);
    setViewportUpdateMode(QGraphicsView::BoundingRectViewportUpdate);
    setRenderHint(QPainter::Antialiasing);
    setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    //setTransformationAnchor(QGraphicsView::AnchorUnderMouse);
    //setResizeAnchor(QGraphicsView::AnchorUnderMouse);
    scale(0.8, 0.8);

    _imp->_root = new NodeGraphTextItem(this, 0, false);
    _imp->_nodeRoot = new NodeGraphTextItem(this, _imp->_root, false);
    scene->addItem(_imp->_root);

    _imp->_navigator = new Navigator(0);
    scene->addItem(_imp->_navigator);
    _imp->_navigator->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    _imp->_navigator->hide();


    _imp->_cacheSizeText = new NodeGraphSimpleTextItem(this, 0, true);
    scene->addItem(_imp->_cacheSizeText);
    _imp->_cacheSizeText->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    _imp->_cacheSizeText->setBrush( QColor(200, 200, 200) );
    _imp->_cacheSizeText->setVisible(false);

    QObject::connect( &_imp->refreshRenderStateTimer, SIGNAL(timeout()), this, SLOT(onRefreshNodesRenderStateTimerTimeout()) );
    _imp->refreshRenderStateTimer.start(NATRON_NODES_RENDER_STATE_REFRESH_INTERVAL_MS);

    QObject::connect( &_imp->_refreshCacheTextTimer, SIGNAL(timeout()), this, SLOT(updateCacheSizeText()) );
    _imp->_refreshCacheTextTimer.start(NATRON_CACHE_SIZE_TEXT_REFRESH_INTERVAL_MS);

    _imp->_undoStack = new QUndoStack(this);
    _imp->_undoStack->setUndoLimit( appPTR->getCurrentSettings()->getMaximumUndoRedoNodeGraph() );
    getGui()->registerNewUndoStack(_imp->_undoStack);

    _imp->_hintInputEdge = new Edge(0, 0, NodeGuiPtr(), _imp->_nodeRoot);
    _imp->_hintInputEdge->setDefaultColor( QColor(0, 255, 0, 100) );
    _imp->_hintInputEdge->hide();

    _imp->_hintOutputEdge = new Edge(0, 0, NodeGuiPtr(), _imp->_nodeRoot);
    _imp->_hintOutputEdge->setDefaultColor( QColor(0, 255, 0, 100) );
    _imp->_hintOutputEdge->hide();

    _imp->_tL = new NodeGraphTextItem(this, 0, false);
    _imp->_tL->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    scene->addItem(_imp->_tL);

    _imp->_tR = new NodeGraphTextItem(this, 0, false);
    _imp->_tR->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    scene->addItem(_imp->_tR);

    _imp->_bR = new NodeGraphTextItem(this, 0, false);
    _imp->_bR->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    scene->addItem(_imp->_bR);

    _imp->_bL = new NodeGraphTextItem(this, 0, false);
    _imp->_bL->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    scene->addItem(_imp->_bL);

    _imp->_tL->setPos( _imp->_tL->mapFromScene( QPointF(NATRON_SCENE_MIN, NATRON_SCENE_MAX) ) );
    _imp->_tR->setPos( _imp->_tR->mapFromScene( QPointF(NATRON_SCENE_MAX, NATRON_SCENE_MAX) ) );
    _imp->_bR->setPos( _imp->_bR->mapFromScene( QPointF(NATRON_SCENE_MAX, NATRON_SCENE_MIN) ) );
    _imp->_bL->setPos( _imp->_bL->mapFromScene( QPointF(NATRON_SCENE_MIN, NATRON_SCENE_MIN) ) );
    centerOn(0, 0);

    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);

    setAcceptDrops(false);

    _imp->_menu = new Menu(this);
}

NodeGraph::~NodeGraph()
{
    // The node collection (the project or a group) must not keep a pointer to a deleted graph: it is
    // only discarded by notifyGuiClosing() when the graph is in a pane, and ~Gui() deletes the graphs
    // that are not, e.g. the main one once its tab was removed from its pane (#1554).
    NodeCollectionPtr group = getGroup();
    if ( group && ( group->getNodeGraph() == static_cast<NodeGraphI*>(this) ) ) {
        group->discardNodeGraphPointer();
    }
    for (NodesGuiList::iterator it = _imp->_nodes.begin();
         it != _imp->_nodes.end();
         ++it) {
        (*it)->discardGraphPointer();
    }
    for (NodesGuiList::iterator it = _imp->_nodesTrash.begin();
         it != _imp->_nodesTrash.end();
         ++it) {
        (*it)->discardGraphPointer();
    }

    if ( getGui() ) {
        QGraphicsScene* scene = _imp->_hintInputEdge->scene();
        if (scene) {
            scene->removeItem(_imp->_hintInputEdge);
        }
        _imp->_hintInputEdge->setParentItem(NULL);
        delete _imp->_hintInputEdge;

        scene = _imp->_hintOutputEdge->scene();
        if (scene) {
            scene->removeItem(_imp->_hintOutputEdge);
        }
        _imp->_hintOutputEdge->setParentItem(NULL);
        delete _imp->_hintOutputEdge;
    }

    QObject::disconnect( &_imp->_refreshCacheTextTimer, SIGNAL(timeout()), this, SLOT(updateCacheSizeText()) );
    _imp->_nodeCreationShortcutEnabled = false;
}

bool
NodeGraph::isDoingNavigatorRender() const
{
    return _imp->isDoingPreviewRender;
}

const std::list<NodeGuiPtr> &
NodeGraph::getSelectedNodes() const
{
    return _imp->_selection;
}

NodeCollectionPtr
NodeGraph::getGroup() const
{
    return _imp->group.lock();
}

QGraphicsItem*
NodeGraph::getRootItem() const
{
    return _imp->_root;
}

void
NodeGraph::notifyGuiClosing()
{
    // the Gui is closing: nothing more to refresh or scroll, and the project is closed next (#2491)
    _imp->refreshRenderStateTimer.stop();
    _imp->_refreshCacheTextTimer.stop();
    _imp->autoScrollTimer.stop();
    NodeCollectionPtr group = getGroup();

    if (group) {
        group->discardNodeGraphPointer();
    }
}

void
NodeGraph::onNodesCleared()
{
    {
        QMutexLocker l(&_imp->_nodesMutex);
        _imp->_nodes.clear();
        _imp->_nodesTrash.clear();
    }

    _imp->_selection.clear();
    _imp->_selectionBeforePress.clear();
    _imp->_magnifiedNode.reset();
    _imp->_undoStack->clear();
}

void
NodeGraph::resizeEvent(QResizeEvent* e)
{
    _imp->_refreshOverlays = true;
    QGraphicsView::resizeEvent(e);
}

void
NodeGraph::paintEvent(QPaintEvent* e)
{
    AppInstancePtr app;

    if ( getGui() ) {
        app = getGui()->getApp();
    }
    if ( app && app->getProject()->isLoadingProjectInternal() ) {
        return;
    }

    NodeCollectionPtr collection = getGroup();
    NodeGroup* isGroup = dynamic_cast<NodeGroup*>( collection.get() );
    bool isGroupEditable = true;
    bool groupEdited = true;
    if (isGroup && isGroup->getNode()->isPyPlug()) {
        isGroupEditable = isGroup->isSubGraphEditable();
        groupEdited = isGroup->getNode()->hasPyPlugBeenEdited();
    }

    bool drawLockedMode = !isGroupEditable || !groupEdited;

    if (_imp->_refreshOverlays) {
        ///The visible portion of the scene, in scene coordinates
        QRectF visibleScene = visibleSceneRect();
        QRect visibleWidget = visibleWidgetRect();

        ///Set the cache size overlay to be in the top left corner of the view
        _imp->_cacheSizeText->setPos( visibleScene.topLeft() );

        const QSize navSize = navigatorSize( size() );
        const int navWidth = navSize.width();
        const int navHeight = navSize.height();
        QPoint btmRightWidget = visibleWidget.bottomRight();
        QPoint navTopLeftWidget = btmRightWidget - QPoint(navWidth, navHeight );
        QPointF navTopLeftScene = mapToScene(navTopLeftWidget);

        _imp->_navigator->refreshPosition(navTopLeftScene, navWidth, navHeight);
        updateNavigator();
        _imp->_refreshOverlays = false;
    }
    QGraphicsView::paintEvent(e);

    if (drawLockedMode) {
        ///Show a semi-opaque foreground indicating the PyPlug has not been edited
        QPainter p( viewport() );
        p.setBrush( QColor(120, 120, 120) );
        p.setOpacity(0.7);
        p.drawRect( rect() );

        if (isGroupEditable) {
            ///Draw the unlock icon
            QPoint pixPos = _imp->getPyPlugUnlockPos();
            int pixW = _imp->unlockIcon.width();
            int pixH = _imp->unlockIcon.height();
            QRect pixRect(pixPos.x(), pixPos.y(), pixW, pixH);
            pixRect.adjust(-2, -2, 2, 2);
            QRect selRect = pixRect;
            selRect.adjust(-3, -3, 3, 3);
            p.setBrush( QColor(243, 137, 0) );
            p.setOpacity(1.);
            p.setPen(Qt::NoPen);
            p.drawRoundedRect(selRect, 5, 5);
            p.setBrush( QColor(100, 100, 100) );
            p.drawRoundedRect(pixRect, 5, 5);
            p.drawPixmap(pixPos.x(), pixPos.y(), pixW, pixH, _imp->unlockIcon, 0, 0, pixW, pixH);
        }
    }

    if ( (_imp->_evtState == eEventStateSelectionRect) && !isDoingNavigatorRender() ) {
        QPainter p( viewport() );
        const QRect r = mapFromScene(_imp->_selectionRect).boundingRect();
        QColor color(16, 84, 200, 20);
        p.setBrush(color);
        p.drawRect(r);
        double w = p.pen().widthF();
        p.fillRect(QRect(r.x() + w, r.y() + w, r.width() - w, r.height() - w), color);
    }
} // NodeGraph::paintEvent

QRectF
NodeGraph::visibleSceneRect() const
{
    return mapToScene( visibleWidgetRect() ).boundingRect();
}

QRect
NodeGraph::visibleWidgetRect() const
{
    return viewport()->rect();
}

QPointF
NodeGraph::mapGlobalToScene(const QPoint& global) const
{
    return mapToScene( viewport()->mapFromGlobal(global) );
}

QPointF
NodeGraph::cursorScenePos() const
{
    return mapGlobalToScene( GuiTest::cursorPos() );
}

NodeGuiPtr
NodeGraph::createNodeGUI(const NodePtr & node,
                         const CreateNodeArgs& args)
{
    NodeGuiPtr node_ui;
    Dot* isDot = dynamic_cast<Dot*>( node->getEffectInstance().get() );
    Backdrop* isBd = dynamic_cast<Backdrop*>( node->getEffectInstance().get() );
    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( node->getEffectInstance().get() );


    if (isDot) {
        node_ui.reset( new DotGui(_imp->_nodeRoot) );
    } else if (isBd) {
        node_ui.reset( new BackdropGui(_imp->_nodeRoot) );
    } else {
        node_ui.reset( new NodeGui(_imp->_nodeRoot) );
    }
    assert(node_ui);
    node_ui->initialize(this, node);

    if (isBd) {
        BackdropGui* bd = dynamic_cast<BackdropGui*>( node_ui.get() );
        assert(bd);
        NodesGuiList selectedNodes = _imp->_selection;
        if ( bd && !selectedNodes.empty() ) {
            ///make the backdrop large enough to contain the selected nodes and position it correctly
            QRectF bbox;
            for (NodesGuiList::iterator it = selectedNodes.begin(); it != selectedNodes.end(); ++it) {
                QRectF nodeBbox = (*it)->mapToScene( (*it)->boundingRect() ).boundingRect();
                bbox = bbox.united(nodeBbox);
            }

            double border50 = mapToScene( QPoint(50, 0) ).x();
            double border0 = mapToScene( QPoint(0, 0) ).x();
            double border = border50 - border0;
            double headerHeight = bd->getFrameNameHeight();
            QPointF scenePos(bbox.x() - border, bbox.y() - border);

            bd->setPos( bd->mapToParent( bd->mapFromScene(scenePos) ) );
            bd->resize(bbox.width() + 2 * border, bbox.height() + 2 * border - headerHeight);
        }
    }


    {
        QMutexLocker l(&_imp->_nodesMutex);
        _imp->_nodes.push_back(node_ui);
    }

    //NodeGroup* parentIsGroup = dynamic_cast<NodeGroup*>(node->getGroup().get());;
    const std::list<NodePtr>& nodesBeingCreated = getGui()->getApp()->getNodesBeingCreated();
    bool isTopLevelNodeBeingCreated = false;
    if ( !nodesBeingCreated.empty() && (nodesBeingCreated.front() == node) ) {
        isTopLevelNodeBeingCreated = true;
    }
    
    NodeSerializationPtr serialization = args.getProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization);

    bool panelOpened = args.getProperty<bool>(kCreateNodeArgsPropSettingsOpened);
    if ( !serialization && panelOpened && isTopLevelNodeBeingCreated ) {
        node_ui->ensurePanelCreated();
    }


    QUndoStackPtr nodeStack = node_ui->getUndoStack();
    if (nodeStack) {
        getGui()->registerNewUndoStack( nodeStack.get() );
    }

    bool addUndoRedo = args.getProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand);
    if (addUndoRedo) {
        // until endNodeCreation(): the nodes created without an undo command meanwhile (the Reformats of its
        // automatic connections, the nodes inside a Group or a PyPlug) keep it
        _imp->_creationCommand = new AddMultipleNodesCommand(this, node_ui);
        _imp->_createdNode = node_ui;
        _imp->_creationSelection.reset();
        pushUndoCommand(_imp->_creationCommand);
    } else if ( !serialization && !isGrp ) {
        selectNode(node_ui, false);
    }

    _imp->_evtState = eEventStateNone;

    return node_ui;
} // NodeGraph::createNodeGUI

QUndoStack*
NodeGraph::getUndoStack() const
{
    return _imp->_undoStack;
}

namespace {
// The node graph whose undo step is open (NodeGraph::UndoStep_RAII), NULL if none (the main thread only)
NodeGraph* gGraphPushing = 0;
} // anonymous namespace

NodeGraph*
NodeGraph::getGraphPushingUndoCommand()
{
    return gGraphPushing;
}

// The step is a macro, so that an undo group that a Python callback makes while it is open, during the first redo()
// of a command, which QUndoStack::push() calls before it appends the command, or while the commands run before their
// push (NodeGraph15.cpp), becomes a child of the same step instead of a separate step before it (#3172).
// GuiAppInstance::pushUndoGroupCommand() pushes the group on the stack of the graph whose step is open, a Group's
// graph included. The group is appended to the macro before the command, so the step's undo() undoes the command
// first and the group after it, and its redo() redoes the group first (QUndoCommand::undo() undoes the children in
// reverse order). Inside the step of the same graph, a step adds nothing: what is pushed is a child of the open macro.
NodeGraph::UndoStep_RAII::UndoStep_RAII(NodeGraph* graph,
                                        const QString& text)
    : _stack( (graph && (gGraphPushing != graph)) ? graph->getUndoStack() : 0 )
    , _previous(gGraphPushing)
    , _macro(0)
    , _discarded(false)
{
    if (!_stack) {
        return;
    }
    _stack->setActive();
    gGraphPushing = graph;
    // beginMacro() deletes the steps after the index (the redo history), as push() does, then appends the macro
    _stack->beginMacro(text);
    _macro = _stack->command(_stack->count() - 1);
}

void
NodeGraph::UndoStep_RAII::discard()
{
    _discarded = true;
}

NodeGraph::UndoStep_RAII::~UndoStep_RAII()
{
    if (!_stack) {
        return;
    }
    _stack->endMacro();
    gGraphPushing = _previous;
    // An obsolete command (one that changed nothing, QUndoCommand::setObsolete()) is deleted by push(), and a
    // cancelled edit pushes nothing, which leave the macro empty: obsolete too, its undo() removes it, so that it adds
    // no step. A discarded step is removed in the same way, once its children are undone (QUndoStack::undo() doesn't
    // undo an obsolete command). The macro is the last step, at index() - 1, also when endMacro() deleted the oldest
    // step for the undo limit, which is lost then. If a command cleared the stack, which deletes the macro, the last
    // step is that command, a subclass of QUndoCommand, which is kept.
    const QUndoCommand* last = (_stack->index() > 0) ? _stack->command(_stack->index() - 1) : 0;
    if ( last && (last == _macro) && ( typeid(*last) == typeid(QUndoCommand) ) && ( _discarded || (last->childCount() == 0) ) ) {
        // the stack gives only const pointers to its commands, which it owns and doesn't share: the macro may change
        QUndoCommand* macro = const_cast<QUndoCommand*>(last);
        if (_discarded) {
            macro->undo(); // the children, in reverse order
        }
        macro->setObsolete(true);
        _stack->undo();
    }
}

void
NodeGraph::pushUndoCommand(QUndoCommand* command)
{
    // A command that merges with the previous one (QUndoCommand::id()) is pushed alone, as a macro doesn't merge
    if ( !getUndoStack() || (command->id() != -1) ) {
        PanelWidget::pushUndoCommand(command);

        return;
    }
    const UndoStep_RAII step( this, command->text() );
    PanelWidget::pushUndoCommand(command);
}

Edge*
NodeGraph::getHintEdge(bool input) const
{
    return input ? _imp->_hintInputEdge : _imp->_hintOutputEdge;
}

void
NodeGraph::onSettingChanged(KnobI* knob)
{
    if ( !appPTR->getCurrentSettings()->isNodeGraphLinkKnob(knob) ) {
        return;
    }
    // the Dots first, then the links, which go from the centre of their nodes
    for (NodesGuiList::iterator it = _imp->_nodes.begin(); it != _imp->_nodes.end(); ++it) {
        DotGui* isDot = dynamic_cast<DotGui*>( it->get() );
        if (isDot) {
            isDot->refreshDiameter();
        }
    }
    for (NodesGuiList::iterator it = _imp->_nodes.begin(); it != _imp->_nodes.end(); ++it) {
        const std::vector<Edge*>& inputs = (*it)->getInputsArrows();
        for (std::size_t i = 0; i < inputs.size(); ++i) {
            if (inputs[i]) {
                inputs[i]->refreshAppearance();
            }
        }
        if ( (*it)->getOutputArrow() ) {
            (*it)->getOutputArrow()->refreshAppearance();
        }
    }
    _imp->_hintInputEdge->refreshAppearance();
    _imp->_hintOutputEdge->refreshAppearance();
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_NodeGraph.cpp"
