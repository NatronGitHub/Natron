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

#include <memory>
#include <stdexcept>
#include <vector>

GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QMouseEvent>
#include <QCursor>
#include <QApplication>
#include <QMessageBox>
#include <QPushButton>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON

#include "Engine/AppInstance.h" // CreateNodeArgs
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/PixelAspectReformat.h"
#include "Engine/Settings.h"

#include "Gui/BackdropGui.h"
#include "Gui/Edge.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiMacros.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/GuiTest.h"
#include "Gui/NodeGui.h"

#include "Global/QtCompat.h"

#define NATRON_GRAPH_AUTO_SCROLL_OFFSET 20
#define NATRON_AUTO_SCROLL_TIMEOUT_MS 50


NATRON_NAMESPACE_ENTER

namespace {
// What to do with a connection that the user made in the node graph
enum ConnectionAnswerEnum
{
    eConnectionAnswerConnect,
    eConnectionAnswerInsertReformat, // through a Reformat that resamples the input to the PAR of the other inputs
    eConnectionAnswerCancel, // the user cancelled it: the input stays as it was
    eConnectionAnswerRefused // the connection is not possible
};

// The question when the new input of a node that doesn't support inputs with different pixel aspect ratios
// has another PAR than its other inputs, and the Reformat plug-in is available: "Insert a Reformat" (the
// default, also the answer with --no-dialogs), "Connect anyway" or "Cancel".
ConnectionAnswerEnum
askInsertReformat(QWidget* parent,
                  const QString& title,
                  const QString& text)
{
    if ( appPTR->isDialogsDisabled() ) {
        Dialogs::printDismissedDialog( title.toStdString(), text.toStdString() );

        return eConnectionAnswerInsertReformat;
    }
    QMessageBox question(QMessageBox::Question, title, text, QMessageBox::Yes | QMessageBox::No | QMessageBox::Cancel,
                         parent, Qt::Dialog | Qt::MSWindowsFixedSizeDialogHint);
    Gui::setQMessageBoxAppropriateFont(&question);
    GuiTest::setMessageBoxTitle(&question, title);
    question.button(QMessageBox::Yes)->setText( QCoreApplication::translate("NodeGraph", "Insert a Reformat") );
    question.button(QMessageBox::No)->setText( QCoreApplication::translate("NodeGraph", "Connect anyway") );
    question.setDefaultButton(QMessageBox::Yes);
    question.setEscapeButton(QMessageBox::Cancel);
    ignore_result( GuiApplicationManager::execModalDialog(&question) );
    QAbstractButton* clicked = question.clickedButton();
    const QMessageBox::StandardButton answer = clicked ? question.standardButton(clicked) : QMessageBox::Cancel;
    if (answer == QMessageBox::Yes) {
        return eConnectionAnswerInsertReformat;
    } else if (answer == QMessageBox::No) {
        return eConnectionAnswerConnect;
    }

    return eConnectionAnswerCancel;
}

// Whether inputNode may be connected to the input inputNb of outputNode, with the dialogs that explain why
// not, or ask what to do (*targetPAR is then the PAR of the Reformat to insert).
ConnectionAnswerEnum
handleConnectionError(QWidget* parent,
                      const NodeGuiPtr& outputNode,
                      const NodeGuiPtr& inputNode,
                      int inputNb,
                      double* targetPAR)
{
    Node::CanConnectInputReturnValue linkRetCode = outputNode->getNode()->canConnectInput(inputNode->getNode(), inputNb);

    // also when the input is reconnected (canConnectInput() then says eCanConnectInput_inputAlreadyConnected):
    // the PAR of the input that is replaced doesn't count
    double inputPAR;
    if ( ( (linkRetCode == Node::eCanConnectInput_ok) || (linkRetCode == Node::eCanConnectInput_inputAlreadyConnected) ||
           (linkRetCode == Node::eCanConnectInput_differentPars) || (linkRetCode == Node::eCanConnectInput_differentFPS) ) &&
         PixelAspectReformat::getMismatch(*outputNode->getNode(), inputNode->getNode(), inputNb, &inputPAR, targetPAR) ) {
        const QString mismatch = PixelAspectReformat::mismatchMessage(*outputNode->getNode(), *inputNode->getNode(), inputPAR, *targetPAR);
        const std::string title = QCoreApplication::translate("NodeGraph", "Different pixel aspect").toStdString();
        if ( PixelAspectReformat::isAvailable() ) {
            const QString question = mismatch + QLatin1Char('\n') +
                                     QCoreApplication::translate("NodeGraph", "Insert a Reformat node that resamples %1 to a pixel aspect ratio of %2?")
                                     .arg( QString::fromUtf8( inputNode->getNode()->getLabel().c_str() ) )
                                     .arg(*targetPAR);

            return askInsertReformat(parent, QString::fromUtf8( title.c_str() ), question);
        }
        Dialogs::warningDialog( title, ( mismatch + QLatin1Char('\n') +
                                         QCoreApplication::translate("NodeGraph", "This might yield unwanted results.") ).toStdString() );

        return eConnectionAnswerConnect;
    }

    if ( (linkRetCode != Node::eCanConnectInput_ok) && (linkRetCode != Node::eCanConnectInput_inputAlreadyConnected) ) {
        if (linkRetCode == Node::eCanConnectInput_differentFPS) {
            QString error = QCoreApplication::translate("NodeGraph", "%1 and %2 do not have the same frame rate (%3 vs. %4).\n"
                                                        "This might yield unwanted results.\n"
                                                        "Either change the FPS from the Read node parameters or change the settings of the project.")
                            .arg( QString::fromUtf8( outputNode->getNode()->getLabel().c_str() ) )
                            .arg( QString::fromUtf8( inputNode->getNode()->getLabel().c_str() ) )
                            .arg( outputNode->getNode()->getEffectInstance()->getFrameRate() )
                            .arg( inputNode->getNode()->getEffectInstance()->getFrameRate() );
            Dialogs::warningDialog( QCoreApplication::translate("NodeGraph", "Different frame rate").toStdString(),
                                    error.toStdString() );

            return eConnectionAnswerConnect;
        } else if (linkRetCode == Node::eCanConnectInput_groupHasNoOutput) {
            QString error = QCoreApplication::translate("NodeGraph", "You cannot connect %1 to %2, because it is a group which does not have an Output node.")
                            .arg( QString::fromUtf8( outputNode->getNode()->getLabel().c_str() ) )
                            .arg( QString::fromUtf8( inputNode->getNode()->getLabel().c_str() ) );
            Dialogs::errorDialog( QCoreApplication::translate("NodeGraph", "Different frame rate").toStdString(),
                                  error.toStdString() );
        } else if (linkRetCode == Node::eCanConnectInput_multiResNotSupported) {
            QString error = QCoreApplication::translate("NodeGraph", "You cannot connect %1 to %2 because multi-resolution is not supported on %1, "
                                                        "which means that it cannot receive images with a lower left corner different than (0,0) and cannot have "
                                                        "multiple inputs/outputs with different image sizes.\n"
                                                        "To overcome this, use a Resize or Crop node upstream to change the image size. In some cases you might also need to make sure the input image size is the project size.").arg( QString::fromUtf8( outputNode->getNode()->getLabel().c_str() ) )
                            .arg( QString::fromUtf8( inputNode->getNode()->getLabel().c_str() ) );
            Dialogs::errorDialog( QCoreApplication::translate("NodeGraph", "Multi-resolution not supported").toStdString(),
                                  error.toStdString() );;
        }

        return eConnectionAnswerRefused;
    }

    if ( (linkRetCode == Node::eCanConnectInput_ok) && outputNode->getNode()->getEffectInstance()->isReader() &&
         ( inputNode->getNode()->getPluginID() != PLUGINID_OFX_RUNSCRIPT) &&
         !inputNode->getNode()->getEffectInstance()->isWriter() ) {
        Dialogs::warningDialog( QCoreApplication::translate("NodeGraph", "Reader input").toStdString(),
                                QCoreApplication::translate("NodeGraph", "Connecting an input to a Reader node "
                                                            "is only useful when connecting to the output of a Writer "
                                                            "or RunScript node "
                                                            "so that the Reader automatically reads an image "
                                                            "when the render of the Writer or RunScript is done.").toStdString() );
    }

    return eConnectionAnswerConnect;
} // handleConnectionError

// Adds to parent the commands that connect newSrc to the input of edge through a new Reformat node that resamples
// it to targetPAR (the node is created now), and returns them; none if it could not be created.
std::vector<QUndoCommand*>
addInsertReformatCommands(NodeGraph* graph,
                          Edge* edge,
                          const NodeGuiPtr& newSrc,
                          double targetPAR,
                          QUndoCommand* parent)
{
    NodeGuiPtr dst = edge->getDest();
    NodePtr reformat = PixelAspectReformat::create(newSrc->getNode(), dst->getNode(), targetPAR);
    NodeGuiPtr reformatGui = reformat ? std::dynamic_pointer_cast<NodeGui>( reformat->getNodeGui() ) : NodeGuiPtr();
    Edge* reformatInput = reformatGui ? reformatGui->getInputArrow(0) : 0;
    if (!reformatInput) {
        if (reformat) {
            reformat->destroyNode(false, false);
        }
        Dialogs::errorDialog( QCoreApplication::translate("NodeGraph", "Reformat").toStdString(),
                              QCoreApplication::translate("NodeGraph", "The Reformat node could not be created.").toStdString() );

        return std::vector<QUndoCommand*>();
    }

    return std::vector<QUndoCommand*> {
               new AddMultipleNodesCommand(graph, reformatGui, parent),
               new ConnectCommand(graph, reformatInput, NodeGuiPtr(), newSrc, parent),
               new ConnectCommand(graph, edge, edge->getSource(), reformatGui, parent)
    };
}

// Connects newSrc to the input of edge as the user asked: directly, or through a new Reformat node that resamples
// it to targetPAR. The Reformat and the connections are one undo step. Returns false if nothing was connected.
bool
connectEdge(NodeGraph* graph,
            Edge* edge,
            const NodeGuiPtr& newSrc,
            ConnectionAnswerEnum answer,
            double targetPAR)
{
    if ( (answer == eConnectionAnswerCancel) || (answer == eConnectionAnswerRefused) ) {
        return false;
    }
    if (answer == eConnectionAnswerConnect) {
        graph->pushUndoCommand( new ConnectCommand(graph, edge, edge->getSource(), newSrc) );

        return true;
    }
    std::unique_ptr<QUndoCommand> command( new QUndoCommand( QCoreApplication::translate("NodeGraph", "Insert Reformat") ) );
    if ( addInsertReformatCommands(graph, edge, newSrc, targetPAR, command.get()).empty() ) {
        return false;
    }
    graph->pushUndoCommand( command.release() );

    return true;
}

// The commands of a drop of a node onto an arrow, which are done before they are pushed: the node is inserted
// first, so that its output PAR is known (it may come from its new input), then the question is asked. redo() does
// nothing the first time, when the stack pushes it.
class DoneCommand
    : public QUndoCommand
{
public:
    explicit DoneCommand(const QString& text)
        : QUndoCommand(text)
    {
    }

    void redo() OVERRIDE FINAL
    {
        if (_done) {
            _done = false;

            return;
        }
        QUndoCommand::redo();
    }

private:
    bool _done = true;
};

// A node dropped onto another one: merge (just created, without undo command) gets the dropped node on its input
// aIndex, and the other one on bIndex. If the latter has another PAR, the user is asked, as for the other
// connections: insert a Reformat, connect anyway, or cancel (no Merge). The Merge, its connections and the Reformat
// are one undo step.
void
mergeNodes(NodeGraph* graph,
           const NodeGuiPtr& merge,
           int aIndex,
           const NodeGuiPtr& dropped,
           int bIndex,
           const NodeGuiPtr& other)
{
    // declared before the step, so that a discarded step undoes the callbacks' groups while the nodes of the undone
    // command are only deactivated, as the step's own undo does, before the command's destructor deletes them
    std::unique_ptr<DoneCommand> command( new DoneCommand( QCoreApplication::translate("NodeGraph", "Merge") ) );
    // the undo groups of the callbacks of the commands done before the push are part of the step (#3172)
    // (opening it deletes the redo history, also if the drop is then cancelled)
    NodeGraph::UndoStep_RAII step( graph, QCoreApplication::translate("NodeGraph", "Merge") );
    std::vector<QUndoCommand*> done {
        new AddMultipleNodesCommand(graph, merge, command.get()),
        new ConnectCommand(graph, merge->getInputArrow(aIndex), NodeGuiPtr(), dropped, command.get())
    };
    for (QUndoCommand* c : done) {
        c->redo();
    }
    Edge* bEdge = merge->getInputArrow(bIndex);
    double inputPAR, targetPAR;
    ConnectionAnswerEnum answer = eConnectionAnswerConnect;
    if ( PixelAspectReformat::getMismatch(*merge->getNode(), other->getNode(), bIndex, &inputPAR, &targetPAR) ) {
        answer = handleConnectionError(graph, merge, other, bIndex, &targetPAR);
    }
    if ( (answer == eConnectionAnswerCancel) || (answer == eConnectionAnswerRefused) ) {
        command->undo(); // the Merge is destroyed with the undone command
        step.discard(); // and the undo groups of the callbacks are undone

        return;
    }
    if (answer == eConnectionAnswerInsertReformat) {
        done = addInsertReformatCommands(graph, bEdge, other, targetPAR, command.get());
    } else {
        done = { new ConnectCommand(graph, bEdge, NodeGuiPtr(), other, command.get()) };
    }
    for (QUndoCommand* c : done) {
        c->redo();
    }
    graph->pushUndoCommand( command.release() );
}

// Drops node onto edge (an input arrow): node is inserted there, its preferred input connected to the source of
// edge. If that input then has another PAR than the other inputs of node, or the output of node another PAR than
// the other inputs of the node below, the user is asked, as for the other connections: insert a Reformat, connect
// anyway, or cancel the insertion. The insertion and the Reformats are one undo step.
void
insertNodeOnEdge(NodeGraph* graph,
                 Edge* edge,
                 const NodeGuiPtr& node)
{
    const NodeGuiPtr dst = edge->getDest();
    const NodeGuiPtr src = edge->getSource();
    const int inputNb = edge->getInputNumber();
    // the input of node that InsertNodeCommand connects to src, if not connected to it already
    const int nodeInput = node->getNode()->getPreferredInputForConnection();
    bool connectsNodeInput = src && (nodeInput != -1);
    for (const NodeWPtr& input : node->getNode()->getGuiInputs()) {
        if ( src && (input.lock() == src->getNode()) ) {
            connectsNodeInput = false;
        }
    }
    double inputPAR, targetPAR;
    ConnectionAnswerEnum nodeAnswer = eConnectionAnswerConnect;
    double nodeTargetPAR = 1.;
    if ( connectsNodeInput && PixelAspectReformat::getMismatch(*node->getNode(), src->getNode(), nodeInput, &inputPAR, &nodeTargetPAR) ) {
        nodeAnswer = handleConnectionError(graph, node, src, nodeInput, &nodeTargetPAR);
        if ( (nodeAnswer == eConnectionAnswerCancel) || (nodeAnswer == eConnectionAnswerRefused) ) {
            return;
        }
    }

    // declared before the step, so that a discarded step undoes the callbacks' groups while the nodes of the undone
    // command are only deactivated, as the step's own undo does, before the command's destructor deletes them
    std::unique_ptr<DoneCommand> command( new DoneCommand( QCoreApplication::translate("NodeGraph", "Insert node") ) );
    // the undo groups of the callbacks of the commands done before the push are part of the step (#3172)
    // (opening it deletes the redo history, also if the drop is then cancelled)
    NodeGraph::UndoStep_RAII step( graph, QCoreApplication::translate("NodeGraph", "Insert node") );
    ( new InsertNodeCommand(graph, edge, node, command.get()) )->redo();
    if (nodeAnswer == eConnectionAnswerInsertReformat) {
        // in their order, as the stack would do them (a failed creation leaves the insertion alone)
        for ( QUndoCommand* c : addInsertReformatCommands(graph, node->getInputArrow(nodeInput), src, nodeTargetPAR, command.get()) ) {
            c->redo();
        }
    }
    if ( dst && PixelAspectReformat::getMismatch(*dst->getNode(), node->getNode(), inputNb, &inputPAR, &targetPAR) ) {
        const ConnectionAnswerEnum answer = handleConnectionError(graph, dst, node, inputNb, &targetPAR);
        if ( (answer == eConnectionAnswerCancel) || (answer == eConnectionAnswerRefused) ) {
            command->undo(); // also the Reformat of the input of node, which is destroyed with the command
            step.discard(); // and the undo groups of the callbacks are undone

            return;
        }
        if (answer == eConnectionAnswerInsertReformat) {
            for ( QUndoCommand* c : addInsertReformatCommands(graph, edge, node, targetPAR, command.get()) ) {
                c->redo();
            }
        }
    }
    graph->pushUndoCommand( command.release() );
}
} // anon namespace

bool
NodeGraph::connectAutomatically(const NodeGuiPtr& output,
                                int inputNb,
                                const NodeGuiPtr& input,
                                AddMultipleNodesCommand* creationCommand)
{
    double inputPAR, targetPAR;

    if ( !output || !input || !PixelAspectReformat::getMismatch(*output->getNode(), input->getNode(), inputNb, &inputPAR, &targetPAR) ) {
        return false;
    }
    const ConnectionAnswerEnum answer = handleConnectionError(this, output, input, inputNb, &targetPAR);
    if (answer == eConnectionAnswerConnect) {
        ignore_result( output->getNode()->replaceInput(input->getNode(), inputNb) );
    } else if (answer == eConnectionAnswerInsertReformat) {
        NodePtr reformat = PixelAspectReformat::create(input->getNode(), output->getNode(), targetPAR);
        NodeGuiPtr reformatGui = reformat ? std::dynamic_pointer_cast<NodeGui>( reformat->getNodeGui() ) : NodeGuiPtr();
        if ( !reformatGui || !reformat->connectInput(input->getNode(), 0) || !output->getNode()->replaceInput(reformat, inputNb) ) {
            if (reformat) {
                reformat->destroyNode(false, false);
            }
            Dialogs::errorDialog( QCoreApplication::translate("NodeGraph", "Reformat").toStdString(),
                                  QCoreApplication::translate("NodeGraph", "The Reformat node could not be created.").toStdString() );
        } else if (creationCommand) {
            // undone and redone with the created node
            creationCommand->addNode(reformatGui);
        }
        // the Reformat was selected when it was created: the next node created goes below the created node
        selectNode(input, false);
    }

    // Cancel: not connected
    return true;
}

void
NodeGraph::endNodeCreation(const NodeGuiPtr& node)
{
    if ( node && (_imp->_createdNode.lock() == node) ) {
        _imp->_creationCommand = NULL;
        _imp->_createdNode.reset();
        _imp->_creationSelection.reset();
    }
}

bool
NodeGraph::setCreationSelection(const NodeGuiPtr& node,
                                const NodeGuiPtr& selected)
{
    if ( !node || (_imp->_createdNode.lock() != node) ) {
        return false;
    }
    _imp->_creationSelection = selected;

    return true;
}

NodeGuiPtr
NodeGraph::getCreationSelection(const NodeGuiPtr& node) const
{
    if ( !node || (_imp->_createdNode.lock() != node) ) {
        return NodeGuiPtr();
    }

    return _imp->_creationSelection.lock();
}

void
NodeGraph::mouseReleaseEvent(QMouseEvent* e)
{
    EventStateEnum state = _imp->_evtState;

    _imp->_evtState = eEventStateNone;
    NodesGuiList selectionBeforePress;
    selectionBeforePress.swap(_imp->_selectionBeforePress);

    _imp->autoScrollTimer.stop();

    bool hasMovedOnce = modCASIsControl(e) || _imp->_hasMovedOnce;
    if ( (state == eEventStateDraggingArrow) && hasMovedOnce ) {
        bool foundSrc = false;
        assert(_imp->_arrowSelected);
        NodeGuiPtr nodeHoldingEdge = _imp->_arrowSelected->isOutputEdge() ?
                                     _imp->_arrowSelected->getSource() : _imp->_arrowSelected->getDest();
        assert(nodeHoldingEdge);


        NodeGui* nearbyNode;
        Edge* nearbyEdge;
        NearbyItemEnum nearbyItemCode = hasItemNearbyMouse(e->pos(), &nearbyNode, &nearbyEdge);

        if (nearbyItemCode == eNearbyItemNode) {
            NodeGuiPtr targetNode = nearbyNode->shared_from_this();
            if (targetNode != nodeHoldingEdge) {
                double targetPAR = 1.;
                if ( !_imp->_arrowSelected->isOutputEdge() ) {
                    const int inputNb = _imp->_arrowSelected->getInputNumber();
                    const ConnectionAnswerEnum answer = handleConnectionError(this, nodeHoldingEdge, targetNode, inputNb, &targetPAR);
                    _imp->_arrowSelected->stackBefore( targetNode.get() );
                    // a refused connection disconnects the input (below), a cancelled one leaves it as it was, as
                    // does a reconnection that would close a cycle (onto a node below)
                    ignore_result( connectEdge(this, _imp->_arrowSelected, targetNode, answer, targetPAR) );
                    foundSrc = (answer != eConnectionAnswerRefused) ||
                               ( _imp->_arrowSelected->hasSource() &&
                                 (nodeHoldingEdge->getNode()->canConnectInput(targetNode->getNode(), inputNb) == Node::eCanConnectInput_graphCycles) );
                } else {
                    // Find the input edge of the node we just released the mouse over,
                    // and use that edge to connect to the source of the selected edge.
                    int preferredInput = targetNode->getNode()->getPreferredInputForConnection();
                    if (preferredInput != -1) {
                        const ConnectionAnswerEnum answer = handleConnectionError(this, targetNode, nodeHoldingEdge, preferredInput, &targetPAR);
                        Edge* foundInput = targetNode->getInputArrow(preferredInput);
                        assert(foundInput);
                        foundSrc = connectEdge(this, foundInput, _imp->_arrowSelected->getSource(), answer, targetPAR);
                    }
                }
            }
        }

        // If we disconnected the input edge, use the undo/redo stack.
        // Output edges can never be really connected, they're just there
        // So the user understands some nodes can have output
        if ( !foundSrc && !_imp->_arrowSelected->isOutputEdge() && _imp->_arrowSelected->getSource() ) {
            pushUndoCommand( new ConnectCommand( this, _imp->_arrowSelected, _imp->_arrowSelected->getSource(),
                                                 NodeGuiPtr() ) );
        }


        nodeHoldingEdge->refreshEdges();
        scene()->update();
    } else if (state == eEventStateDraggingNode) {
        if ( !_imp->_hasMovedOnce ) {
            // control-click is the same as double-click, see NodeGraph::mouseDoubleClickEvent; so is a click, with the
            // preference, but not a Shift+click, which changes the selection
            const bool singleClick = !modifierHasShift(e) && appPTR->getCurrentSettings()->isSingleClickOpeningSettingsPanel();
            // control-shift-click adds the node and the nodes upstream of it to the selection, or removes them from it if
            // the node was selected (#97). This is done here and not when the button is pressed, because a
            // control-shift-drag shows the merge hint, for a single selected node: the press replaced the selection
            const bool selectUpstream = modCASIsControlShift(e);
            if ( modCASIsControl(e) || singleClick || selectUpstream ) {
                NodeGui* nearbyNode;
                Edge* nearbyEdge;
                NearbyItemEnum nearbyItemCode = hasItemNearbyMouse(e->pos(), &nearbyNode, &nearbyEdge);

                if (nearbyItemCode == eNearbyItemNode || nearbyItemCode == eNearbyItemBackdropFrame) {
                    if (selectUpstream) {
                        toggleNodeAndUpstream(nearbyNode->shared_from_this(), selectionBeforePress);
                    } else {
                        showNodePanel(false, modCASIsShift(e), nearbyNode);
                    }
                }
            }
        } else if ( !_imp->_selection.empty() ) {
            NodesGuiList nodesToMove;
            for (NodesGuiList::iterator it = _imp->_selection.begin();
                 it != _imp->_selection.end(); ++it) {
                const NodeGuiPtr& node = *it;
                nodesToMove.push_back(node);

                std::map<NodeGuiPtr, NodesGuiList>::iterator foundBd = _imp->_nodesWithinBDAtPenDown.find(*it);
                if ( !modCASIsControl(e) && ( foundBd != _imp->_nodesWithinBDAtPenDown.end() ) ) {
                    for (NodesGuiList::iterator it2 = foundBd->second.begin();
                         it2 != foundBd->second.end(); ++it2) {
                        ///add it only if it's not already in the list
                        bool found = false;
                        for (NodesGuiList::iterator it3 = nodesToMove.begin();
                             it3 != nodesToMove.end(); ++it3) {
                            if (*it3 == *it2) {
                                found = true;
                                break;
                            }
                        }
                        if (!found) {
                            nodesToMove.push_back(*it2);
                        }
                    }
                }
            }
            if ( (_imp->_deltaSinceMousePress.x() != 0) || (_imp->_deltaSinceMousePress.y() != 0) ) {
                pushUndoCommand( new MoveMultipleNodesCommand( nodesToMove, _imp->_deltaSinceMousePress.x(), _imp->_deltaSinceMousePress.y() ) );
            }

            ///now if there was a hint displayed, use it to actually make connections.
            if (_imp->_highLightedEdge) {
                _imp->_highLightedEdge->setUseHighlight(false);

                NodeGuiPtr selectedNode = _imp->_selection.front();

                _imp->_highLightedEdge->setUseHighlight(false);
                if ( _imp->_highLightedEdge->isOutputEdge() ) {
                    int prefInput = selectedNode->getNode()->getPreferredInputForConnection();
                    if (prefInput != -1) {
                        Edge* inputEdge = selectedNode->getInputArrow(prefInput);
                        assert(inputEdge);
                        // the same question as for the other connections
                        const NodeGuiPtr src = _imp->_highLightedEdge->getSource();
                        double targetPAR = 1.;
                        const ConnectionAnswerEnum answer = handleConnectionError(this, selectedNode, src, prefInput, &targetPAR);
                        ignore_result( connectEdge(this, inputEdge, src, answer, targetPAR) );
                    }
                } else {
                    insertNodeOnEdge(this, _imp->_highLightedEdge, selectedNode);
                } // if ( _imp->_highLightedEdge->isOutputEdge() )

                _imp->_highLightedEdge = 0;
                _imp->_hintInputEdge->hide();
                _imp->_hintOutputEdge->hide();
            } else if (_imp->_mergeHintNode) {
                _imp->_mergeHintNode->setMergeHintActive(false);
                NodeGuiPtr selectedNode = _imp->_selection.front();
                selectedNode->setMergeHintActive(false);

                if ( getGui() ) {
                    QRectF selectedNodeBbox = selectedNode->mapToScene( selectedNode->boundingRect() ).boundingRect();
                    QRectF mergeHintNodeBbox = _imp->_mergeHintNode->mapToScene( _imp->_mergeHintNode->boundingRect() ).boundingRect();
                    QPointF mergeHintCenter = mergeHintNodeBbox.center();

                    ///Place the selected node on the right of the hint node
                    QPointF selectedNodePos(mergeHintCenter.x() + mergeHintNodeBbox.width() / 2. + TO_DPIX(NATRON_NODE_DUPLICATE_X_OFFSET),
                                            mergeHintCenter.y() - selectedNodeBbox.height() / 2.);

                    selectedNodePos = selectedNode->mapToParent( selectedNode->mapFromScene(selectedNodePos) );
                    selectedNode->setPosition( selectedNodePos.x(), selectedNodePos.y() );

                    selectedNodeBbox = selectedNode->mapToScene( selectedNode->boundingRect() ).boundingRect();

                    QPointF selectedNodeCenter = selectedNodeBbox.center();
                    CreateNodeArgs args( PLUGINID_OFX_MERGE, getGroup() );
                    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
                    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
                    
                    NodePtr mergeNode = getGui()->getApp()->createNode(args);

                    if (mergeNode) {
                        NodeGuiIPtr nodeUI = mergeNode->getNodeGui();
                        assert(nodeUI);
                        NodeGuiPtr nodeGui = std::dynamic_pointer_cast<NodeGui>(nodeUI);
                        assert(nodeGui);

                        double nodeW, nodeH;
                        nodeGui->getSize(&nodeW, &nodeH);
                        ///Place the new merge node exactly in the middle of the 2, with an Y offset
                        QPointF newNodePos( ( mergeHintCenter.x() + selectedNodeCenter.x() ) / 2. - nodeW / 2.,
                                            std::max( (mergeHintCenter.y() + mergeHintNodeBbox.height() / 2.),
                                                      selectedNodeCenter.y() + selectedNodeBbox.height() / 2. ) + TO_DPIY(NodeGui::DEFAULT_OFFSET_BETWEEN_NODES) );


                        newNodePos = nodeGui->mapToParent( nodeGui->mapFromScene(newNodePos) );
                        nodeGui->setPosition( newNodePos.x(), newNodePos.y() );
                        int aIndex = mergeNode->getInputNumberFromLabel("A");
                        int bIndex = mergeNode->getInputNumberFromLabel("B");
                        assert(aIndex != -1 && bIndex != -1);
                        mergeNodes(this, nodeGui, aIndex, selectedNode, bIndex, _imp->_mergeHintNode);
                    }
                }

                _imp->_mergeHintNode.reset();
            }
        }
    } else if (state == eEventStateSelectionRect) {
        _imp->editSelectionFromSelectionRectangle( modCASIsShift(e) );

    }
    _imp->_nodesWithinBDAtPenDown.clear();

    _imp->cursorSet = false;
    unsetCursor();
    update();
} // mouseReleaseEvent

void
NodeGraph::scrollViewIfNeeded(const QPointF& scenePos)
{
    QPoint widgetPos = mapFromScene(scenePos);
    QRectF visibleRect = visibleWidgetRect();
    int scrollDeltaZone = 50;
    int dx = 0, dy = 0;

    if (widgetPos.x() <= visibleRect.x() + scrollDeltaZone) {
        dx = -NATRON_GRAPH_AUTO_SCROLL_OFFSET;
    } else if (widgetPos.x() >= ( visibleRect.x() + visibleRect.width() ) - scrollDeltaZone) {
        dx = NATRON_GRAPH_AUTO_SCROLL_OFFSET;
    }
    if (widgetPos.y() <= visibleRect.y() + scrollDeltaZone) {
        dy = -NATRON_GRAPH_AUTO_SCROLL_OFFSET;
    } else if (widgetPos.y() >= ( visibleRect.y() + visibleRect.height() ) - scrollDeltaZone) {
        dy = NATRON_GRAPH_AUTO_SCROLL_OFFSET;
    }


    if ( (dx != 0) || (dy != 0) ) {
        moveRootInternal(-dx, -dy);
        // The whole graph has moved by (-dx, -dy), but the mouse has not: move what is being dragged
        // by (dx, dy), so that it stays under the cursor (#135). The node motion goes through
        // moveSelectedNodesBy(), which also records it for the undo command created on mouse release
        // (with userEdit=false, so that the magnet is not applied: the cursor did not move).
        if ( (_imp->_evtState == eEventStateDraggingNode) && !_imp->_selection.empty() ) {
            Qt::KeyboardModifiers mods = qApp->keyboardModifiers();
            QPointF lastMousePosScene = mapToScene(_imp->_lastMousePos);
            moveSelectedNodesBy(mods.testFlag(Qt::ShiftModifier), mods.testFlag(Qt::ControlModifier), lastMousePosScene, lastMousePosScene + QPointF(dx, dy), visibleSceneRect(), false);
        } else if ( (_imp->_evtState == eEventStateDraggingArrow) && _imp->_arrowSelected ) {
            QPointF np = _imp->_arrowSelected->mapFromScene(scenePos);
            if ( _imp->_arrowSelected->isOutputEdge() ) {
                _imp->_arrowSelected->dragDest(np);
            } else {
                _imp->_arrowSelected->dragSource(np);
            }
        }

        _imp->_refreshOverlays = true;
        update();
    } else {
        _imp->autoScrollTimer.stop();
    }
}

void
NodeGraph::moveRootInternal(double dx,
                            double dy)
{
    _imp->_lastSelectionStartPointScene.rx() += dx;
    _imp->_lastSelectionStartPointScene.ry() += dy;

    _imp->_root->moveBy(dx, dy);
}

void
NodeGraph::checkAndStartAutoScrollTimer(const QPointF& scenePos)
{
    if ( _imp->autoScrollTimer.isActive() ) {
        return;
    }
    QPoint widgetPos = mapFromScene(scenePos);
    QRectF visibleRect = visibleWidgetRect();
    int scrollDeltaZone = 50;
    bool startScrolling = false;
    if (widgetPos.x() <= visibleRect.x() + scrollDeltaZone) {
        startScrolling = true;
    } else if (widgetPos.x() >= ( visibleRect.x() + visibleRect.width() ) - scrollDeltaZone) {
        startScrolling = true;
    }
    if (widgetPos.y() <= visibleRect.y() + scrollDeltaZone) {
        startScrolling = true;
    } else if (widgetPos.y() >= ( visibleRect.y() + visibleRect.height() ) - scrollDeltaZone) {
        startScrolling = true;
    }

    if (startScrolling) {
        _imp->autoScrollTimer.start(NATRON_AUTO_SCROLL_TIMEOUT_MS);
    }
}

void
NodeGraph::onAutoScrollTimerTriggered()
{
    bool isAutoScrollEnabled = appPTR->getCurrentSettings()->isAutoScrollEnabled();

    if (isAutoScrollEnabled) {
        QPointF cursorPos = cursorScenePos();
        scrollViewIfNeeded(cursorPos);
    }
}

NATRON_NAMESPACE_EXIT
