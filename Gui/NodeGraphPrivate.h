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

#ifndef Gui_NodeGraphPrivate_h
#define Gui_NodeGraphPrivate_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <algorithm> // min, max
#include <cmath>
#include <set>
#include <list>
#include <map>
#include <utility>
#include <string>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QTimer>
#include <QMutex>
#include <QGraphicsItem>
#include <QGraphicsLineItem>
#include <QGraphicsPixmapItem>
#include <QPainter>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QColor>
#include <QPen>
#include <QStyleOptionGraphicsItem>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include <optional>

#include "Gui/NodeGraphUndoRedo.h" // NodeGuiPtr
#include "Gui/GuiFwd.h"


#define NATRON_CACHE_SIZE_TEXT_REFRESH_INTERVAL_MS 1000
#define NATRON_NODES_RENDER_STATE_REFRESH_INTERVAL_MS 300

#define NATRON_NODE_DUPLICATE_X_OFFSET 50

///These are percentages of the size of the NodeGraph in widget coordinates.
#define NATRON_NAVIGATOR_BASE_HEIGHT 0.2
#define NATRON_NAVIGATOR_BASE_WIDTH 0.2

#define NATRON_SCENE_MAX 1e6
#define NATRON_SCENE_MIN 0

NATRON_NAMESPACE_ENTER

// The size of the navigator in a node graph view of the given size: the thumbnail is drawn (NodeGraph::paintEvent()),
// rendered (getFullSceneScreenShot()) and takes the clicks (isNearbyNavigator()) at this one size, rounded up
inline QSize
navigatorSize(const QSize& view)
{
    return QSize( static_cast<int>( std::ceil(view.width() * NATRON_NAVIGATOR_BASE_WIDTH) ),
                  static_cast<int>( std::ceil(view.height() * NATRON_NAVIGATOR_BASE_HEIGHT) ) );
}

// The navigator shows sceneR (the nodes and the visible part of the graph) in a thumbnail of navWidth x navHeight
// pixels, centred, with the aspect ratio of sceneR. Gives the scale from the scene to the thumbnail and the size of
// sceneR in it, or false if there is nothing to show. The scene fits in the thumbnail, and its size is at least one
// pixel each way: a lower bound on the scale made a scene much longer than wide (a chain of thousands of nodes)
// larger than the thumbnail one way and less than a pixel the other, and QPainter can't paint on an empty image
// (each item of the scene printed "QPainter::... Painter not active" warnings, #2516).
inline bool
navigatorGeometry(const QRectF& sceneR,
                  int navWidth,
                  int navHeight,
                  double* scale,
                  QSize* sceneSize)
{
    if ( (navWidth <= 0) || (navHeight <= 0) ) {
        return false;
    }
    *scale = std::min( navWidth / sceneR.width(), navHeight / sceneR.height() );
    if ( !(*scale > 0.) || !std::isfinite(*scale) ) {
        return false;
    }
    sceneSize->setWidth( std::max( 1, std::min( navWidth, (int)std::floor(sceneR.width() * *scale) ) ) );
    sceneSize->setHeight( std::max( 1, std::min( navHeight, (int)std::floor(sceneR.height() * *scale) ) ) );

    return true;
}

enum EventStateEnum
{
    eEventStateNone,
    eEventStateMovingArea,
    eEventStateZoomingArea,
    eEventStateDraggingArrow,
    eEventStateDraggingNavigator,
    eEventStateDraggingNode,
    eEventStateResizingBackdrop,
    eEventStateSelectionRect,
};

class Navigator
    : public QGraphicsPixmapItem
{
    QGraphicsLineItem* _navLeftEdge;
    QGraphicsLineItem* _navBottomEdge;
    QGraphicsLineItem* _navRightEdge;
    QGraphicsLineItem* _navTopEdge;

public:

    Navigator(QGraphicsItem* parent = 0)
        : QGraphicsPixmapItem(parent)
        , _navLeftEdge(NULL)
        , _navBottomEdge(NULL)
        , _navRightEdge(NULL)
        , _navTopEdge(NULL)
    {
        QPen p;

        p.setBrush( QColor(200, 200, 200) );
        p.setWidth(2);

        _navLeftEdge = new QGraphicsLineItem(this);
        _navLeftEdge->setPen(p);

        _navBottomEdge = new QGraphicsLineItem(this);
        _navBottomEdge->setPen(p);

        _navRightEdge = new QGraphicsLineItem(this);
        _navRightEdge->setPen(p);

        _navTopEdge = new QGraphicsLineItem(this);
        _navTopEdge->setPen(p);
    }

    virtual ~Navigator()
    {
    }

    int getLineWidth() const
    {
        return _navLeftEdge->pen().width();
    }

    void refreshPosition(const QPointF & navTopLeftScene,
                         double width,
                         double height)
    {
        setPos(navTopLeftScene);

        _navLeftEdge->setLine(0,
                              height,
                              0,
                              0);

        _navTopEdge->setLine(0,
                             0,
                             width,
                             0);

        _navRightEdge->setLine(width,
                               0,
                               width,
                               height);

        _navBottomEdge->setLine(width,
                                height,
                                0,
                                height);
    }
};


/// The file name of a Write node, as typed (with its frame number and view patterns and its project variables), empty if
/// it has none or if node is not a Write node
std::string getWrittenFile(const NodePtr& node);

class NodeGraphPrivate
{
public:
    NodeGraph* _publicInterface;
    NodeCollectionWPtr group;
    QPoint _lastMousePos;
    QPoint _mousePressPos; // where the last press was, in view coordinates
    QPointF _lastSelectionStartPointScene;
    EventStateEnum _evtState;
    NodeGuiPtr _magnifiedNode;
    double _nodeSelectedScaleBeforeMagnif;
    bool _magnifOn;
    Edge* _arrowSelected;
    mutable QMutex _nodesMutex;
    NodesGuiList _nodes;
    NodesGuiList _nodesTrash;

    ///Enables the "Tab" shortcut to popup the node creation dialog.
    ///This is set to true on enterEvent and set back to false on leaveEvent
    bool _nodeCreationShortcutEnabled;
    QString _lastNodeCreatedName;
    QPointF _createNodeDialogScenePos; ///< where the Tab dialog was opened: its node goes there
    NodeWPtr _nodeToReplace; ///< the node that the dialog of replaceSelectedNode() was opened for
    QGraphicsItem* _root; ///< this is the parent of all items in the graph
    QGraphicsItem* _nodeRoot; ///< this is the parent of all nodes
    QGraphicsSimpleTextItem* _cacheSizeText;
    bool cacheSizeHidden;
    QTimer _refreshCacheTextTimer;
    Navigator* _navigator;
    QUndoStack* _undoStack;
    QMenu* _menu;
    std::optional<QPointF> _menuScenePos; ///< where the right-click menu was opened, while it is shown
    QGraphicsItem *_tL, *_tR, *_bR, *_bL;
    bool _refreshOverlays;
    Edge* _highLightedEdge;
    NodeGuiPtr _mergeHintNode;
    // the node created last with an undo command, while it is created (from createNodeGUI() to endNodeCreation()),
    // and that command, which the stack owns: the Reformats that the automatic connections of the node insert are
    // added to it (see connectAutomatically()); for a Group, the node that was selected when it was created (its
    // automatic connection waits for the nodes inside it, see setCreationSelection())
    AddMultipleNodesCommand* _creationCommand;
    NodeGuiWPtr _createdNode;
    NodeGuiWPtr _creationSelection;

    ///This is a hint edge we show when _highLightedEdge is not NULL to display a possible connection.
    Edge* _hintInputEdge;
    Edge* _hintOutputEdge;
    NodeGuiPtr _backdropResized; //< the backdrop being resized
    int _backdropResizeDrag; //< the number of backdrop resize drags so far: the steps of one drag make one undo step
    NodesGuiList _selection;
    // the selection before a left press on a node, which may replace it with the node: a Ctrl+Shift release adds to it
    // or removes from it (NodeGraph::toggleNodeAndUpstream()); empty after the release
    NodesGuiList _selectionBeforePress;

    //To avoid calling unsetCursor too much
    bool cursorSet;
    std::map<NodeGuiPtr, NodesGuiList> _nodesWithinBDAtPenDown;
    QRectF _selectionRect;
    bool _bendPointsVisible;
    bool _knobLinksVisible;
    double _accumDelta;
    bool _detailsVisible;
    QPointF _deltaSinceMousePress; //< mouse delta since last press
    bool _hasMovedOnce;
    ViewerTab* lastSelectedViewer;
    QPixmap unlockIcon;

    ///True when the graph is rendered from the getFullSceneScreenShot() function
    bool isDoingPreviewRender;
    QTimer autoScrollTimer;
    QTimer refreshRenderStateTimer;


    NodeGraphPrivate(NodeGraph* p,
                     const NodeCollectionPtr& group);

    QPoint getPyPlugUnlockPos() const;

    void resetAllClipboards();

    QRectF calcNodesBoundingRect();

    void copyNodesInternal(const NodesGuiList& selection, NodeClipBoard & clipboard);
    // allCreated, if not NULL: whether every node of the clipboard was pasted, with every node inside it (#2822)
    // insertAfter: a single pasted node is placed and connected after it, as a node created with insertAfter selected
    void pasteNodesInternal(const NodeClipBoard & clipboard, const QPointF& scenPos,
                            bool useUndoCommand,
                            std::list<std::pair<std::string, NodeGuiPtr> > *newNodes,
                            bool* allCreated = NULL,
                            const NodeGuiPtr& insertAfter = NodeGuiPtr());

    /**
     * @brief Create a new node given the serialization of another one
     * @param offset[in] The offset applied to the new node position relative to the serialized node's position.
     * @param failedChildren[out] If not NULL, gets the serialization of every copied node inside it that could not be
     * created (createNode() said why): the inner nodes of a group, of the groups in it, and so on, and the children of a
     * multi-instance node; not the copied inner nodes of a PyPlug that its script makes, which its own restoration
     * creates (NodeCollectionSerialization::restoreFromSerialization()). The node is made without it, and the command
     * that pastes it decides what to do then, as for a node of its own that could not be created (#2822).
     **/
    NodeGuiPtr pasteNode(const NodeSerializationPtr & internalSerialization,
                         const NodeGuiSerializationPtr & guiSerialization,
                         const QPointF & offset,
                         const NodeCollectionPtr& group,
                         const std::string& parentName,
                         bool clone,
                         std::map<std::string, std::string>* oldNewScriptNamesMapping,
                         std::list<NodeSerializationPtr>* failedChildren = NULL);


    /**
     * @brief Adds to oldNewScriptNamesMapping, for the links, the full names of the nodes inside node, a pasted (cloned,
     * copied) Group or PyPlug made from serialization: a saved link to a node inside the copied Group goes to the copy's.
     * The copied Group is taken to be in the copy's Group, or at the top level.
     **/
    static void addPastedInnerNames(const NodeSerialization& serialization,
                                    const NodePtr& node,
                                    std::map<std::string, std::string>* oldNewScriptNamesMapping);

    /**
     * @brief Once every pasted (cloned, copied) node exists and the expressions and links of node, one of them, are
     * stored (Node::storeKnobsLinks()): restores its links and those of its tracks (a multi-instance node) or, if it
     * is a Group or a PyPlug, those of the nodes inside it, with linkNames (oldNewScriptNamesMapping plus
     * addPastedInnerNames()), then the expressions of those nodes, with the paste's new names
     * (oldNewScriptNamesMapping), whatever the order of the pasted nodes. The nodes are looked for in allNodes, the
     * active nodes of the project. atTopLevel: the nodes are pasted at the top level of the project, so that
     * app.<name> in an expression names one of them.
     **/
    static void restorePastedLinksAndExpressions(const NodeSerialization& serialization,
                                                 const NodePtr& node,
                                                 const NodesList& allNodes,
                                                 const std::map<std::string, std::string>& linkNames,
                                                 const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                                                 bool atTopLevel);

    /**
     * @brief This is called once all nodes of a clipboard have been pasted to try to restore connections between them
     * WARNING: The 2 lists must be ordered the same: each item in serializations corresponds to the same item in the newNodes
     * list. We're not using 2 lists to avoid a copy from the paste function.
     **/
    void restoreConnections(const std::list<NodeSerializationPtr> & serializations,
                            const std::list<std::pair<std::string, NodeGuiPtr> > & newNodes,
                            const std::map<std::string, std::string>& oldNewScriptNamesMap);

    void editSelectionFromSelectionRectangle(bool addToSelection);

    void resetSelection();

    void setNodesBendPointsVisible(bool visible);

    bool rearrangeSelectedNodes();

    void toggleSelectedNodesEnabled();

    void getNodeSet(const NodesGuiList& nodeList, std::set<NodeGuiPtr>& nodeSet);
};

NATRON_NAMESPACE_EXIT

#endif // Gui_NodeGraphPrivate_h
