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

#ifndef Gui_NodeGraph_h
#define Gui_NodeGraph_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <list>
#include <optional>
#include <set>
#include <utility>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QGraphicsView>
#include <QDialog>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Global/GlobalDefines.h"
#include "Global/QtCompat.h"

#include "Engine/NodeGraphI.h"
#include "Engine/EngineFwd.h"

#include "Gui/PanelWidget.h"
#include "Gui/GuiFwd.h"

NATRON_NAMESPACE_ENTER

class AddMultipleNodesCommand;
class NodeGraphPrivate;

class NodeGraph
    : public QGraphicsView, public NodeGraphI, public PanelWidget
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    explicit NodeGraph(Gui* gui,
                       const NodeCollectionPtr& group,
                       QGraphicsScene* scene = 0,
                       QWidget *parent = 0);

    virtual ~NodeGraph();

    static void makeFullyQualifiedLabel(Node* node, std::string* ret);
    NodeCollectionPtr getGroup() const;
    const std::list<NodeGuiPtr> & getSelectedNodes() const;
    NodeGuiPtr createNodeGUI(const NodePtr & node,
                             const CreateNodeArgs& args);

    void selectNode(const NodeGuiPtr & n, bool addToSelection);

    void deselectNode(const NodeGuiPtr& n);

    void setSelection(const NodesGuiList& nodes);

    void clearSelection();

    ///The visible portion of the graph, in scene coordinates.
    QRectF visibleSceneRect() const;

    // While the right-click menu is shown, the scene position where it was opened: a node created from the menu goes
    // there. Empty otherwise.
    std::optional<QPointF> getMenuScenePosition() const;
    QRect visibleWidgetRect() const;

    // The scene position of the global (screen) position global. The scene is mapped in the coordinates of the
    // viewport (as the mouse events are), which the frame of the view offsets from the view's own: map the screen
    // positions with the viewport, through these.
    QPointF mapGlobalToScene(const QPoint& global) const;
    // The scene position of the pointer (GuiTest::cursorPos()).
    QPointF cursorScenePos() const;

    void deselect();

    QImage getFullSceneScreenShot();

    bool areAllNodesVisible();

    /**
     * @brief Repaint the navigator
     **/
    void updateNavigator();

    const NodesGuiList & getAllActiveNodes() const;
    NodesGuiList getAllActiveNodes_mt_safe() const;

    void moveToTrash(NodeGui* node);

    void restoreFromTrash(NodeGui* node);

    QGraphicsItem* getRootItem() const;
    virtual void notifyGuiClosing() OVERRIDE FINAL;
    void discardScenePointer();


    /**
     * @brief Removes the given node from the nodegraph, using the undo/redo stack.
     **/
    void removeNode(const NodeGuiPtr & node);

    void centerOnItem(QGraphicsItem* item);

    void setUndoRedoStackLimit(int limit);

    void deleteNodePermanantly(const NodeGuiPtr& n);

    NodesGuiList getNodesWithinBackdrop(const NodeGuiPtr& node) const;

    void selectAllNodes(bool onlyInVisiblePortion);

    /**
     * @brief Calls setParentItem(NULL) on all items of the scene to avoid Qt to double delete the nodes.
     **/
    void invalidateAllNodesParenting();

    bool areKnobLinksVisible() const;

    void refreshNodesKnobsAtTime(bool onlyTimeEvaluationKnobs, SequenceTime time);

    bool areOptionalInputsAutoHidden() const;

    // the green link that shows where a dragged node would connect, to its input (input) or from its output
    Edge* getHintEdge(bool input) const;

    // Creates copies of nodes in group, connected as the originals. Returns false, and leaves the copies unconnected,
    // if a copy could not be created (createNode() said why).
    bool copyNodesAndCreateInGroup(const NodesGuiList& nodes,
                                   const NodeCollectionPtr& group,
                                   std::list<std::pair<std::string, NodeGuiPtr> >& createdNodes);

    virtual void onNodesCleared() OVERRIDE FINAL;

    void setLastSelectedViewer(ViewerTab* tab);

    ViewerTab* getLastSelectedViewer() const;

    /**
     * @brief Given the node, it tries to move it to the ideal position
     * according to the position of the selected node and its inputs/outputs.
     * This is used when creating a node to position it correctly.
     * It will move the inputs / outputs slightly to fit this node into the nodegraph
     * so they do not overlap.
     **/
    void moveNodesForIdealPosition(const NodeGuiPtr &n,
                                   const NodeGuiPtr& selected,
                                   bool autoConnect);

    /**
     * @brief An automatic connection of input to the input inputNb of output, when a node is created with another
     * one selected. If output doesn't support inputs with different pixel aspect ratios and the PAR of input differs
     * from its other inputs', asks as for a connection made by hand ("Insert a Reformat", "Connect anyway",
     * "Cancel"), makes the connection asked for (replacing the input), and returns true. input is the created node:
     * it stays selected, and the Reformat is added to creationCommand (if not null), the undo command of its
     * creation, so that it is removed and restored with it (one undo step). Returns false otherwise: the caller
     * connects as usual.
     **/
    bool connectAutomatically(const NodeGuiPtr& output,
                              int inputNb,
                              const NodeGuiPtr& input,
                              AddMultipleNodesCommand* creationCommand);

    /**
     * @brief The end of the creation of node: the undo command that createNodeGUI() pushed for it no longer gets
     * the Reformats of its automatic connections (see moveNodesForIdealPosition()). Nothing if node is not the node
     * created last with an undo command.
     **/
    void endNodeCreation(const NodeGuiPtr& node);

    /**
     * @brief The automatic connection of a Group waits until the nodes inside it are created, which gives it its
     * inputs and its output PAR: the node that was selected when it was created is kept until then. Returns false
     * (nothing kept) if node is not the node created last with an undo command.
     **/
    bool setCreationSelection(const NodeGuiPtr& node,
                              const NodeGuiPtr& selected);
    // the node kept by setCreationSelection() for node (null if none)
    NodeGuiPtr getCreationSelection(const NodeGuiPtr& node) const;

    void copyNodes(const NodesGuiList& nodes, NodeClipBoard& clipboard);

    // false if a node of clipboard, or a node inside one (a group's), could not be pasted (createNode() said why)
    bool pasteCliboard(const NodeClipBoard& clipboard, std::list<std::pair<std::string, NodeGuiPtr> >* newNodes);

    void duplicateSelectedNodes(const QPointF& pos);
    // insertAfterSelection: a single pasted node is placed and connected after the selected node, if one is selected,
    // as a created node (Edit > Paste and the graph's Paste menu; not GuiApp.pasteNodes())
    bool pasteNodeClipBoards(const QPointF& pos, bool insertAfterSelection = false);
    // whether text is a copy of nodes (the system clipboard's text after copySelectedNodes())
    static bool isNodeClipBoardText(const QString& text);
    void cloneSelectedNodes(const QPointF& pos);

    QPointF getRootPos() const;

    bool isDoingNavigatorRender() const;

public Q_SLOTS:

    // a preference changed: redraw the links (and Dots) if it is one of theirs
    void onSettingChanged(KnobI* knob);

    void deleteSelection();

    void connectCurrentViewerToSelection(int inputNB, bool isASide);

    void updateCacheSizeText();

    void onRefreshNodesRenderStateTimerTimeout();

    /// the right-click menu, at the global position pos (the viewport's mapToGlobal() of the click, not the view's)
    void showMenu(const QPoint & pos);

    void toggleCacheInfo();

    void togglePreviewsForSelectedNodes();

    void showSelectedNodeSettingsPanel();

    void toggleAutoPreview();

    void toggleSelectedNodesEnabled();

    void forceRefreshAllPreviews();

    void toggleKnobLinksVisible();

    void switchInputs1and2ForSelectedNodes();

    void extractSelectedNode();

    void createGroupFromSelection();

    // add to the selection the nodes of the same plug-ins as the selected nodes
    void selectSimilarNodes();

    // add to the selection all the nodes upstream, or downstream, of the selected nodes
    void selectUpstreamNodes();
    void selectDownstreamNodes();

    // add to the selection all the nodes connected to the selected nodes, the sibling branches too
    void selectConnectedNodes();

    // upgrade the selected nodes to the latest versions of their plug-ins or PyPlugs, as one undo step (#2994)
    void upgradeSelectedNodes();

    // choose a plug-in in the node creation dialog, and replace the selected node with a node of it, with the same
    // connections, as one undo step (#784)
    void replaceSelectedNode();

    // create a Read node of the file of each selected Write node that has one, below it, as one undo step (#545)
    void createReadNodesFromSelectedWriteNodes();

    void expandSelectedGroups();

    ///All these actions also work for backdrops
    /////////////////////////////////////////////
    ///Copy selected nodes to the clipboard, wiping previous clipboard
    void copySelectedNodes();

    void cutSelectedNodes();
    bool pasteNodeClipBoards(bool insertAfterSelection = false);
    void duplicateSelectedNodes();
    void cloneSelectedNodes();
    void decloneSelectedNodes();
    /////////////////////////////////////////////

    void centerOnAllNodes();

    void toggleAutoHideInputs(bool setSettings = true);

    void toggleHideInputs();

    void popCreateNodeDialog();

    void onCreateNodeDialogFinished(bool accepted);

    void onReplaceNodeDialogFinished(bool accepted);

    void popFindDialog( const QPoint& pos = QPoint(0, 0) );

    void renameNode();

    void onFindNodeDialogFinished();

    void refreshAllKnobsGui();

    void onNodeNameEditDialogFinished();

    void toggleAutoTurbo();

    void onGroupNameChanged(const QString& name);
    void onGroupScriptNameChanged(const QString& name);


    void onAutoScrollTimerTriggered();

public:

    // public, for Gui::removeGroupGui()
    virtual QUndoStack* getUndoStack() const OVERRIDE FINAL WARN_UNUSED_RETURN;

    // Pushes command on the stack of the node graph as one step (UndoStep_RAII), with what is pushed while
    // QUndoStack::push() runs its first redo()
    virtual void pushUndoCommand(QUndoCommand* command) OVERRIDE FINAL;

    // The node graph whose undo step is open (UndoStep_RAII), NULL if none: an undo group that a Python callback makes
    // then is part of that step (GuiAppInstance::pushUndoGroupCommand())
    static NodeGraph* getGraphPushingUndoCommand();

    // One undo step of the graph while it lives, a macro of the graph's stack (see the definition): what is pushed then,
    // such as the commands of an edit done before their push (NodeGraph15.cpp) and the undo groups of the Python
    // callbacks, is that step. An empty step is removed, and so is a discarded one. Opening a step deletes the redo
    // history, as a push does, even if the step is then removed.
    class UndoStep_RAII
    {
        QUndoStack* const _stack;
        NodeGraph* const _previous;
        // the macro, only compared with the stack's commands (a command that clears the stack deletes it)
        const QUndoCommand* _macro;
        bool _discarded;

    public:
        UndoStep_RAII(NodeGraph* graph, const QString& text);
        ~UndoStep_RAII();

        // The edit is cancelled, and undone: what was pushed in the step (the undo groups of the callbacks that the
        // edit ran) is undone at its end, and the step removed. Only the outermost step of a graph has a macro: in a
        // nested one, discard() does nothing, and the outer step keeps what was pushed
        void discard();

        UndoStep_RAII(const UndoStep_RAII&) = delete;
        UndoStep_RAII& operator=(const UndoStep_RAII&) = delete;
    };

private:

    NodeGraph(const NodeGraph&) = delete;

    NodeGraph& operator=(const NodeGraph&) = delete;

    void showNodePanel(bool casIsCtrl, bool casIsShift, NodeGui* nearbyNode);

    enum TreeDirectionEnum
    {
        eTreeDirectionUpstream,
        eTreeDirectionDownstream,
        eTreeDirectionBoth // at each node, so that the sibling branches are reached too
    };

    // nodes, then the nodes that the links reach from them in the given direction, masks included, each of them once.
    // The walk stays in this graph, and skips the deleted and the hidden nodes
    NodesGuiList getConnectedNodes(const NodesGuiList& nodes, TreeDirectionEnum direction) const;

    // add to the selection the nodes that getConnectedNodes() finds from it; the last selected node stays the last
    void extendSelection(TreeDirectionEnum direction);

    // Ctrl+Shift+click: add node and all the nodes upstream of it to selectionBefore, the selection before the click,
    // or, if node was in it, remove them from it
    void toggleNodeAndUpstream(const NodeGuiPtr& node, const NodesGuiList& selectionBefore);

    void checkForHints(bool shiftdown, bool controlDown, const NodeGuiPtr& selectedNode, const QRectF& visibleSceneR);

    void moveSelectedNodesBy(bool shiftdown, bool controlDown, const QPointF& lastMousePosScene, const QPointF& newPos, const QRectF& visibleSceneR, bool userEdit);

    void scrollViewIfNeeded(const QPointF& scenePos);

    void checkAndStartAutoScrollTimer(const QPointF& scenePos);

    bool isNearbyNavigator(const QPoint& widgetPos, QPointF& scenePos) const;

    virtual void enterEvent(QtCompat::QEnterEvent* e) OVERRIDE FINAL;
    virtual void leaveEvent(QEvent* e) OVERRIDE FINAL;
    virtual void keyPressEvent(QKeyEvent* e) OVERRIDE FINAL;
    virtual void keyReleaseEvent(QKeyEvent* e) OVERRIDE FINAL;
    virtual bool event(QEvent* e) OVERRIDE FINAL;
    virtual void mousePressEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void mouseReleaseEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void mouseMoveEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void mouseDoubleClickEvent(QMouseEvent* e) OVERRIDE FINAL;
    virtual void resizeEvent(QResizeEvent* e) OVERRIDE FINAL;
    virtual void paintEvent(QPaintEvent* e) OVERRIDE FINAL;
    virtual void wheelEvent(QWheelEvent* e) OVERRIDE FINAL;
    virtual void focusInEvent(QFocusEvent* e) OVERRIDE FINAL;
    virtual void focusOutEvent(QFocusEvent* e) OVERRIDE FINAL;

private:

    enum NearbyItemEnum
    {
        eNearbyItemNone = 0,
        eNearbyItemNode,
        eNearbyItemBackdropResizeHandle,
        eNearbyItemBackdropFrame,
        eNearbyItemNodeEdge,
        eNearbyItemEdgeBendPoint,
    };

    void getNodesWithinViewportRect(const QRect& rect, std::set<NodeGui*>* nodes) const;

    NearbyItemEnum hasItemNearbyMouse(const QPoint& mousePosViewport,
                                      NodeGui** node,
                                      Edge** edge);

    void moveRootInternal(double dx, double dy);

    void wheelEventInternal(bool ctrlDown, double delta);

    std::unique_ptr<NodeGraphPrivate> _imp;
};


struct FindNodeDialogPrivate;
class FindNodeDialog
    : public QDialog
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    FindNodeDialog(NodeGraph* graph,
                   QWidget* parent);

    virtual ~FindNodeDialog();

public Q_SLOTS:

    void onButtonClicked(QAbstractButton* button);

    void updateFindResults(const QString& filter);

    void updateFindResultsWithCurrentFilter();
    void forceUpdateFindResults();

private:


    void selectNextResult();

    virtual void changeEvent(QEvent* e) OVERRIDE FINAL;
    virtual void keyPressEvent(QKeyEvent* e) OVERRIDE FINAL;
    std::unique_ptr<FindNodeDialogPrivate> _imp;
};

struct EditNodeNameDialogPrivate;
class EditNodeNameDialog
    : public QDialog
{
    GCC_DIAG_SUGGEST_OVERRIDE_OFF
    Q_OBJECT
    GCC_DIAG_SUGGEST_OVERRIDE_ON

public:

    EditNodeNameDialog(const NodeGuiPtr& node,
                       QWidget* parent);

    virtual ~EditNodeNameDialog();

    QString getTypedName() const;

    NodeGuiPtr getNode() const;

    /**
     * @brief The undo command of the rename typed in the accepted dialog, to push, or none for no rename: the name
     * unchanged or empty, or a Python keyword (after an error dialog).
     **/
    std::unique_ptr<QUndoCommand> createRenameCommand() const;

    /**
     * @brief Shows the dialog centred on the global position center, moved inside the screen near an edge of it.
     **/
    void popup(const QPoint& center);

    virtual void done(int r) OVERRIDE FINAL;

private:

    virtual void changeEvent(QEvent* e) OVERRIDE FINAL;
    virtual void closeEvent(QCloseEvent* e) OVERRIDE FINAL;
    virtual void keyPressEvent(QKeyEvent* e) OVERRIDE FINAL;
    std::unique_ptr<EditNodeNameDialogPrivate> _imp;
};

NATRON_NAMESPACE_EXIT

#endif // Gui_NodeGraph_h
