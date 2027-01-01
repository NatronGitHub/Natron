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

#include <algorithm>
#include <limits>
#include <map>
#include <vector>
#include <stdexcept>

GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QThread>
#include <QVBoxLayout>
#include <QKeyEvent>
#include <QCloseEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QApplication>
#include <QCheckBox>
#include <QRegularExpression>
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/FileSystemModel.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeUpgrade.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OutputSchedulerThread.h" // RenderEngine
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/RotoLayer.h"
#include "Engine/Settings.h"
#include "Engine/ViewIdx.h"
#include "Engine/ViewerInstance.h"

#include "Gui/BackdropGui.h"
#include "Gui/DialogButtonBox.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/GuiTest.h"
#include "Gui/KnobGui.h"
#include "Gui/Label.h"
#include "Gui/LineEdit.h"
#include "Gui/NodeClipBoard.h"
#include "Gui/NodeCreationDialog.h"
#include "Gui/NodeGui.h"
#include "Gui/TabWidget.h"
#include "Gui/ViewerTab.h"

#include "Global/QtCompat.h"

NATRON_NAMESPACE_ENTER


void
NodeGraph::toggleAutoHideInputs(bool setSettings)
{
    if (setSettings) {
        bool autoHide = !appPTR->getCurrentSettings()->areOptionalInputsAutoHidden();
        appPTR->getCurrentSettings()->setOptionalInputsAutoHidden(autoHide);
    }
    for (NodesGuiList::iterator it = _imp->_nodes.begin(); it != _imp->_nodes.end(); ++it) {
        (*it)->refreshEdgesVisility();
    }
    for (NodesGuiList::iterator it = _imp->_nodesTrash.begin(); it != _imp->_nodesTrash.end(); ++it) {
        (*it)->refreshEdgesVisility();
    }
}

void
NodeGraph::toggleHideInputs()
{
    const NodesGuiList& selectedNodes = getSelectedNodes();

    if ( selectedNodes.empty() ) {
        Dialogs::warningDialog( tr("Hide Inputs").toStdString(), tr("You must select a node first").toStdString() );

        return;
    }

    bool hidden = !selectedNodes.front()->getNode()->getHideInputsKnobValue();

    for (NodesGuiList::const_iterator it = selectedNodes.begin(); it != selectedNodes.end(); ++it) {
        (*it)->getNode()->setHideInputsKnobValue(hidden);
        //(*it)->refreshEdgesVisility();
    }
}

NodesGuiList
NodeGraph::getNodesWithinBackdrop(const NodeGuiPtr& bd) const
{
    BackdropGui* isBd = dynamic_cast<BackdropGui*>( bd.get() );

    if (!isBd) {
        return NodesGuiList();
    }

    QRectF bbox = bd->mapToScene( bd->boundingRect() ).boundingRect();
    NodesGuiList ret;
    QMutexLocker l(&_imp->_nodesMutex);

    for (NodesGuiList::const_iterator it = _imp->_nodes.begin(); it != _imp->_nodes.end(); ++it) {
        // the layout box, so that a Dot belongs to the same Backdrops whatever the Dot diameter preference
        QRectF nodeBbox = (*it)->mapToScene( (*it)->layoutRect() ).boundingRect();
        if ( bbox.contains(nodeBbox) ) {
            ret.push_back(*it);
        }
    }

    return ret;
}

void
NodeGraph::refreshNodesKnobsAtTime(bool onlyTimeEvaluationKnobs,
                                   SequenceTime time)
{
    ///Refresh all knobs at the current time
    for (NodesGuiList::iterator it = _imp->_nodes.begin(); it != _imp->_nodes.end(); ++it) {
        (*it)->refreshKnobsAfterTimeChange(onlyTimeEvaluationKnobs, time);
    }
}

void
NodeGraph::refreshAllKnobsGui()
{
    for (NodesGuiList::iterator it = _imp->_nodes.begin(); it != _imp->_nodes.end(); ++it) {
        if ( (*it)->isSettingsPanelVisible() ) {
            const std::list<std::pair<KnobIWPtr, KnobGuiPtr> > & knobs = (*it)->getKnobs();

            for (std::list<std::pair<KnobIWPtr, KnobGuiPtr> >::const_iterator it2 = knobs.begin(); it2 != knobs.end(); ++it2) {
                KnobIPtr knob = it2->first.lock();
                if ( !knob->getIsSecret() ) {
                    for (int i = 0; i < knob->getDimension(); ++i) {
                        if ( knob->isAnimated(i) ) {
                            it2->second->onInternalValueChanged(ViewSpec::all(), i, eValueChangedReasonPluginEdited);
                            it2->second->onAnimationLevelChanged(ViewSpec::all(), i);
                        }
                    }
                }
            }
        }
    }
}

void
NodeGraph::focusInEvent(QFocusEvent* e)
{
    QGraphicsView::focusInEvent(e);

    if ( getGui() ) {
        getGui()->setLastSelectedGraph(this);
    }
}

void
NodeGraph::focusOutEvent(QFocusEvent* e)
{
    if (_imp->_bendPointsVisible) {
        _imp->setNodesBendPointsVisible(false);
    }
    QGraphicsView::focusOutEvent(e);
}

void
NodeGraph::toggleSelectedNodesEnabled()
{
    _imp->toggleSelectedNodesEnabled();
}

bool
NodeGraph::areKnobLinksVisible() const
{
    return _imp->_knobLinksVisible;
}

void
NodeGraph::popFindDialog(const QPoint& p)
{
    QPoint realPos = p;
    FindNodeDialog* dialog = new FindNodeDialog(this, this);

    if ( (realPos.x() == 0) && (realPos.y() == 0) ) {
        QPoint global = GuiTest::cursorPos();
        QSize sizeH = dialog->sizeHint();
        global.rx() -= sizeH.width() / 2;
        global.ry() -= sizeH.height() / 2;
        realPos = global;
    }

    QObject::connect( dialog, SIGNAL(rejected()), this, SLOT(onFindNodeDialogFinished()) );
    QObject::connect( dialog, SIGNAL(accepted()), this, SLOT(onFindNodeDialogFinished()) );
    dialog->move( realPos.x(), realPos.y() );
    if ( !GuiApplicationManager::isGuiTestNoFocus() ) {
        dialog->raise();
    }
    dialog->show();
}

void
NodeGraph::renameNode()
{
    NodeGuiPtr node;

    if (_imp->_selection.size() == 1) {
        node = _imp->_selection.front();
    } else {
        Dialogs::errorDialog( tr("Rename node").toStdString(), tr("You must select exactly 1 node to rename.").toStdString() );

        return;
    }

    assert(node);


    QPointF realPos = node->getPos_mt_safe();
    //qDebug() << "getPos" << realPos.x() << realPos.y();
    realPos = node->mapFromParent(realPos);
    //qDebug() << "fromParent" << realPos.x() << realPos.y();
    realPos = node->mapToScene(realPos);
    // mapFromScene() gives the viewport's coordinates, which the frame of the view offsets from the view's own
    QPoint global = this->mapFromScene(realPos);
    global = viewport()->mapToGlobal(global);
    //qDebug() << "toGlobal" << global.x() << global.y();
    EditNodeNameDialog* dialog = new EditNodeNameDialog(node, this);

    QObject::connect( dialog, SIGNAL(rejected()), this, SLOT(onNodeNameEditDialogFinished()) );
    QObject::connect( dialog, SIGNAL(accepted()), this, SLOT(onNodeNameEditDialogFinished()) );
    // the field centred horizontally on the top left corner of the node, its top half of its height below it
    dialog->popup( QPoint( global.x(), global.y() + dialog->sizeHint().height() ) );
}

void
NodeGraph::onFindNodeDialogFinished()
{
    FindNodeDialog* dialog = qobject_cast<FindNodeDialog*>( sender() );

    if (dialog) {
        dialog->deleteLater();
    }
}

struct FindNodeDialogPrivate
{
    NodeGraph* graph;
    QString currentFilter;
    NodesGuiList nodeResults;
    int currentFindIndex;
    QVBoxLayout* mainLayout;
    Label* label;
    QCheckBox* matchWhole;
    QCheckBox* caseSensitivity;
    Label* resultLabel;
    LineEdit* filter;
    DialogButtonBox* buttons;
    QPushButton* nextButton;


    FindNodeDialogPrivate(NodeGraph* graph)
        : graph(graph)
        , currentFilter()
        , nodeResults()
        , currentFindIndex(-1)
        , mainLayout(0)
        , label(0)
        , matchWhole(0)
        , caseSensitivity(0)
        , resultLabel(0)
        , filter(0)
        , buttons(0)
        , nextButton(0)
    {
    }
};

FindNodeDialog::FindNodeDialog(NodeGraph* graph,
                               QWidget* parent)
    : QDialog(parent)
    , _imp( new FindNodeDialogPrivate(graph) )
{
    setWindowFlags(Qt::Popup);

    _imp->mainLayout = new QVBoxLayout(this);
    _imp->mainLayout->setContentsMargins(0, 0, 0, 0);

    _imp->label = new Label(tr("Select all nodes matching:"), this);
    //_imp->label->setFont(QFont(appFont,appFontSize));
    _imp->mainLayout->addWidget(_imp->label);

    _imp->filter = new LineEdit(this);
    _imp->filter->setToolTip( tr("Search pattern. May contain wildcards:\n"
                                 "? Matches any single character.\n"
                                 "* Matches zero or more of any characters.\n"
                                 "[...] Matches any character within the set in square brackets.") );
    QObject::connect( _imp->filter, SIGNAL(editingFinished()), this, SLOT(updateFindResultsWithCurrentFilter()) );
    QObject::connect( _imp->filter, SIGNAL(textEdited(QString)), this, SLOT(updateFindResults(QString)) );

    _imp->mainLayout->addWidget(_imp->filter);

    _imp->matchWhole = new QCheckBox(tr("Match whole pattern"), this);
    _imp->filter->setToolTip( tr("When checked, the given pattern must match the whole node name.") );
    _imp->matchWhole->setChecked(false);
    QObject::connect( _imp->matchWhole, SIGNAL(toggled(bool)), this, SLOT(forceUpdateFindResults()) );
    _imp->mainLayout->addWidget(_imp->matchWhole);

    _imp->caseSensitivity = new QCheckBox(tr("Case sensitive"), this);
    _imp->caseSensitivity->setChecked(false);
    QObject::connect( _imp->caseSensitivity, SIGNAL(toggled(bool)), this, SLOT(forceUpdateFindResults()) );
    _imp->mainLayout->addWidget(_imp->caseSensitivity);


    _imp->resultLabel = new Label(this);
    _imp->mainLayout->addWidget(_imp->resultLabel);
    //_imp->resultLabel->setFont(QFont(appFont,appFontSize));

    _imp->buttons = new DialogButtonBox(QDialogButtonBox::NoButton, Qt::Horizontal, this);
    _imp->nextButton = _imp->buttons->addButton(tr("&Next"), QDialogButtonBox::ActionRole);
    QObject::connect( _imp->buttons, SIGNAL(clicked(QAbstractButton*)), this, SLOT(onButtonClicked(QAbstractButton*)) );

    _imp->mainLayout->addWidget(_imp->buttons);
    _imp->filter->setFocus();

    selectNextResult();
}

FindNodeDialog::~FindNodeDialog()
{
}

void
FindNodeDialog::updateFindResults(const QString& filter)
{
    if (filter == _imp->currentFilter) {
        return;
    }

    _imp->currentFilter = filter;
    _imp->currentFindIndex = 0;
    _imp->nodeResults.clear();

    _imp->graph->deselect();

    if ( _imp->currentFilter.isEmpty() ) {
        _imp->resultLabel->setText( QString() );
        selectNextResult();

        return;
    }
    Qt::CaseSensitivity sensitivity = _imp->caseSensitivity->isChecked() ? Qt::CaseSensitive : Qt::CaseInsensitive;
    const NodesGuiList& activeNodes = _imp->graph->getAllActiveNodes();
    // QtCompat::wildcardToRegularExpression() anchors, which is what
    // exactMatch() did, and lets '*' match '/', unlike Qt's function.
    QRegularExpression exp(QtCompat::wildcardToRegularExpression(
                               _imp->matchWhole->isChecked() ? filter :
                               ( QChar::fromLatin1('*') + filter + QChar::fromLatin1('*') ) ),
                           sensitivity == Qt::CaseInsensitive ?
                           QRegularExpression::CaseInsensitiveOption :
                           QRegularExpression::NoPatternOption);

    if ( exp.isValid() ) {
        for (NodesGuiList::const_iterator it = activeNodes.begin(); it != activeNodes.end(); ++it) {
            if ( (*it)->isVisible() && exp.match( QString::fromUtf8( (*it)->getNode()->getLabel().c_str() ) ).hasMatch() ) {
                _imp->nodeResults.push_back(*it);
            }
        }

        if ( ( _imp->nodeResults.size() ) == 0 ) {
            _imp->resultLabel->setText( QString() );
        }
    }

    selectNextResult();
}

void
FindNodeDialog::selectNextResult()
{
    if ( _imp->currentFindIndex >= (int)( _imp->nodeResults.size() ) ) {
        _imp->currentFindIndex = 0;
    }

    _imp->buttons->setEnabled(_imp->nodeResults.size() > 1);

    if ( _imp->nodeResults.empty() ) {
        return;
    }

    NodesGuiList::iterator it = _imp->nodeResults.begin();
    std::advance(it, _imp->currentFindIndex);

    _imp->graph->selectNode(*it, false);
    _imp->graph->centerOnItem( it->get() );


    QString text = QString::fromUtf8("Selecting result %1 of %2").arg(_imp->currentFindIndex + 1).arg( _imp->nodeResults.size() );
    _imp->resultLabel->setText(text);


    ++_imp->currentFindIndex;
}

void
FindNodeDialog::updateFindResultsWithCurrentFilter()
{
    updateFindResults( _imp->filter->text() );
}

void
FindNodeDialog::forceUpdateFindResults()
{
    _imp->currentFilter.clear();
    updateFindResultsWithCurrentFilter();
}

void
FindNodeDialog::onButtonClicked(QAbstractButton* button)
{
    if (button == (QAbstractButton * )_imp->nextButton) {
        QString filterText = _imp->filter->text();

        if (_imp->currentFilter != filterText) {
            updateFindResults(filterText);
        } else {
            selectNextResult();
        }
    }
}

void
FindNodeDialog::keyPressEvent(QKeyEvent* e)
{
    if ( (e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter) ) {
        selectNextResult();
        _imp->filter->setFocus();
    } else if (e->key() == Qt::Key_Escape) {
        reject();
    } else {
        QDialog::keyPressEvent(e);
    }
}

void
FindNodeDialog::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::ActivationChange) {
        if ( !isActiveWindow() ) {
            reject();

            return;
        }
    }
    QDialog::changeEvent(e);
}

struct EditNodeNameDialogPrivate
{
    LineEdit* field;
    NodeGuiPtr node;
    bool done; // accepted or rejected: its hide deactivates it, which must not accept or reject it again

    EditNodeNameDialogPrivate(const NodeGuiPtr& node)
        : field(0)
        , node(node)
        , done(false)
    {
    }
};

EditNodeNameDialog::EditNodeNameDialog(const NodeGuiPtr& node,
                                       QWidget* parent)
    : QDialog(parent)
    , _imp( new EditNodeNameDialogPrivate(node) )
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);

    mainLayout->setContentsMargins(0, 0, 0, 0);
    // A popup, not a dialog: some window managers place the dialogs themselves and ignore move() (#3140)
    setWindowFlags(Qt::Popup);
    _imp->field = new LineEdit(this);
    _imp->field->setText( QString::fromUtf8( node->getNode()->getLabel().c_str() ) );
    _imp->field->selectAll(); // typing replaces the name
    mainLayout->addWidget(_imp->field);
    _imp->field->setFocus();
}

EditNodeNameDialog::~EditNodeNameDialog()
{
}

void
EditNodeNameDialog::popup(const QPoint& center)
{
    // its size when shown (a window is at least 200 pixels wide), not its size hint
    adjustSize();
    QPoint p( center.x() - width() / 2, center.y() - height() / 2 );
    // A popup is not placed by the window manager, which would have kept it on the screen: near an edge of the
    // screen, it moves inside it, as a menu does
    QScreen* screen = QGuiApplication::screenAt(center);

    if (!screen) {
        // the node is off every screen (scrolled out of the view): the screen of the window the dialog is for
        screen = parentWidget() ? parentWidget()->screen() : QGuiApplication::primaryScreen();
    }
    if (screen) {
        const QRect available = screen->availableGeometry();
        const QSize size = this->size();
        p.setX( std::max( available.left(), std::min(p.x(), available.right() + 1 - size.width()) ) );
        p.setY( std::max( available.top(), std::min(p.y(), available.bottom() + 1 - size.height()) ) );
    }
    move(p);
    if ( !GuiApplicationManager::isGuiTestNoFocus() ) {
        raise();
    }
    show();
}

void
EditNodeNameDialog::done(int r)
{
    _imp->done = true;
    QDialog::done(r);
}

void
EditNodeNameDialog::closeEvent(QCloseEvent* e)
{
    // a popup closes at a click outside of it (in another window too): that commits the typed name, as Return
    // does, instead of the rejection of QDialog::closeEvent(); Escape still cancels (keyPressEvent())
    if (!_imp->done) {
        accept();
    }
    e->accept();
}

void
EditNodeNameDialog::changeEvent(QEvent* e)
{
    if (e->type() == QEvent::ActivationChange) {
        // anything that deactivates the dialog (a click elsewhere, another application, a dialog that opens) commits
        // the typed name, as Return does; not the deactivation by the hide of a dialog already accepted or
        // rejected, which would run its handler again
        if ( !_imp->done && !isActiveWindow() ) {
            accept();

            return;
        }
    }
    QDialog::changeEvent(e);
}

void
EditNodeNameDialog::keyPressEvent(QKeyEvent* e)
{
    if ( (e->key() == Qt::Key_Return) || (e->key() == Qt::Key_Enter) ) {
        accept();
    } else if (e->key() == Qt::Key_Escape) {
        reject();
    } else {
        QDialog::keyPressEvent(e);
    }
}

QString
EditNodeNameDialog::getTypedName() const
{
    return _imp->field->text();
}

NodeGuiPtr
EditNodeNameDialog::getNode() const
{
    return _imp->node;
}

std::unique_ptr<QUndoCommand>
EditNodeNameDialog::createRenameCommand() const
{
    const QString newName = getTypedName();
    const NodePtr node = _imp->node->getNode();

    // the node was deleted while the dialog was open (by a script or a callback, or with the project when Natron quits,
    // which closes the dialog): no rename, no undo step
    if ( !node || !node->isActivated() ) {
        return std::unique_ptr<QUndoCommand>();
    }
    const QString oldName = QString::fromUtf8( node->getLabel().c_str() );

    // nothing typed, or the name erased (anything that deactivates the dialog commits it): no rename, no undo step
    if ( (newName == oldName) || newName.trimmed().isEmpty() ) {
        return std::unique_ptr<QUndoCommand>();
    }
    if ( NATRON_PYTHON_NAMESPACE::isKeyword( newName.toStdString() ) ) {
        Dialogs::errorDialog(node->getLabel(), newName.toStdString() + " is a Python keyword");

        return std::unique_ptr<QUndoCommand>();
    }

    return std::unique_ptr<QUndoCommand>( new RenameNodeUndoRedoCommand(_imp->node, oldName, newName) );
}

void
NodeGraph::onNodeNameEditDialogFinished()
{
    EditNodeNameDialog* dialog = qobject_cast<EditNodeNameDialog*>( sender() );

    if (dialog) {
        QDialog::DialogCode code =  (QDialog::DialogCode)dialog->result();
        if (code == QDialog::Accepted) {
            std::unique_ptr<QUndoCommand> command = dialog->createRenameCommand();
            if (command) {
                pushUndoCommand( command.release() );
            }
        }
        dialog->deleteLater();
    }
}

void
NodeGraph::extractSelectedNode()
{
    if ( !_imp->_selection.empty() ) {
        pushUndoCommand( new ExtractNodeUndoRedoCommand(this, _imp->_selection) );
    }
}

void
NodeGraph::upgradeSelectedNodes()
{
    NodesList nodes;
    bool upgradable = false;
    for (NodesGuiList::const_iterator it = _imp->_selection.begin(); it != _imp->_selection.end(); ++it) {
        if ( const NodePtr node = (*it)->getNode() ) {
            nodes.push_back(node);
            upgradable = upgradable || isNodeUpgradable(node);
        }
    }
    // as the menu item, disabled then: its shortcut does nothing
    if (!upgradable) {
        return;
    }
    clearSelection();
    getGui()->getApp()->upgradeNodes(nodes, this);
}

void
NodeGraph::replaceSelectedNode()
{
    // as the menu item, disabled then: its shortcut does nothing
    if ( (_imp->_selection.size() != 1) || !isNodeReplaceable( _imp->_selection.front()->getNode() ) ) {
        return;
    }
    _imp->_nodeToReplace = _imp->_selection.front()->getNode();
    NodeCreationDialog* dialog = new NodeCreationDialog(_imp->_lastNodeCreatedName, this);
    QObject::connect( dialog, SIGNAL(dialogFinished(bool)), this, SLOT(onReplaceNodeDialogFinished(bool)) );
    dialog->show();
}

void
NodeGraph::onReplaceNodeDialogFinished(bool accepted)
{
    NodeCreationDialog* dialog = qobject_cast<NodeCreationDialog*>( sender() );
    if (!dialog) {
        return;
    }
    int major = -1;
    const QString pluginID = accepted ? dialog->getNodeName(&major) : QString();
    dialog->close();
    const NodePtr node = _imp->_nodeToReplace.lock();
    _imp->_nodeToReplace.reset();
    if ( !node || pluginID.isEmpty() ) {
        return;
    }
    _imp->_lastNodeCreatedName = pluginID;

    std::unique_ptr<NodeUpgradeUndo> undo = std::make_unique<NodeUpgradeUndo>();
    QString reason;
    const NodePtr newNode = replaceNode(node, pluginID.toStdString(), major, undo.get(), &reason);
    if (!newNode) {
        if ( !reason.isEmpty() ) {
            Dialogs::warningDialog( tr("Replace With").toStdString(),
                                    tr("%1 can't be replaced: %2.").arg(QString::fromUtf8( node->getLabel().c_str() ), reason).toStdString() );
        }

        return;
    }
    UpgradeNodesCommand* command = new UpgradeNodesCommand( this, std::move(undo) );
    command->setText( tr("Replace node") );
    pushUndoCommand(command);
    if ( const NodeGuiPtr gui = std::dynamic_pointer_cast<NodeGui>( newNode->getNodeGui() ) ) {
        selectNode(gui, false);
    }
}

std::string
getWrittenFile(const NodePtr& node)
{
    const EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr();
    if ( !effect || !effect->isWriter() ) {
        return std::string();
    }
    const KnobOutputFilePtr file = std::dynamic_pointer_cast<KnobOutputFile>( node->getKnobByName(kOfxImageEffectFileParamName) );

    return file ? file->getValue() : std::string();
}

// Creates the Read node of file, which writeNode writes
static NodePtr
createReadNodeOfWrittenFile(const NodePtr& writeNode,
                            const std::string& file,
                            CreateNodeArgs& args)
{
    const AppInstancePtr app = writeNode->getApp();
    std::string canonicalFile = file;
    SequenceParsing::SequenceFromPattern sequence;

    app->getProject()->canonicalizePath(canonicalFile);
    FileSystemModel::filesListFromPattern(canonicalFile, &sequence);
    const NodePtr readNode = app->createReader(file, args);
    KnobIntPtr frameRange;
    if (readNode) {
        frameRange = std::dynamic_pointer_cast<KnobInt>( readNode->getKnobByName(kReaderParamNameOriginalFrameRange) );
    }
    if ( !sequence.empty() || !frameRange || (frameRange->getDimension() != 2) ) {
        return readNode;
    }
    // Not rendered yet: the frames that the Write node will write, which a Read node doesn't look for again
    const EffectInstancePtr effect = writeNode->getEffectInstance();
    double first, last;
    effect->getFrameRange_public(effect->getHash(), &first, &last, true);
    if ( ( first <= std::numeric_limits<int>::min() ) || ( last >= std::numeric_limits<int>::max() ) ) {
        // no limit (e.g. the frames of a generator): the render takes those of the project
        app->getProject()->getFrameRange(&first, &last);
    }
    QString fileName = QString::fromUtf8( file.c_str() );
    const std::string extension = QtCompat::removeFileExtension(fileName).toLower().toStdString();
    if ( ReadNode::isVideoReader( appPTR->getReaderPluginIDForFileType(extension) ) ) {
        // the frames of a video file are numbered from 1, and its reader sets its last frame when it opens the file
        last = 1 + ( (int)last - (int)first ) / writeNode->getFrameStepKnobValue();
        first = 1;
        const KnobIntPtr lastFrame = std::dynamic_pointer_cast<KnobInt>( readNode->getKnobByName("lastFrame") );
        if (lastFrame) {
            lastFrame->setValue( (int)last, ViewSpec::all(), 0, eValueChangedReasonNatronInternalEdited, nullptr );
        }
    }
    frameRange->setValues( (int)first, (int)last, ViewSpec::all(), eValueChangedReasonNatronInternalEdited );
    // the reader says in its metadata whether its image depends on the frame, as for a sequence
    readNode->getEffectInstance()->refreshMetadata_public(true);

    return readNode;
}

void
NodeGraph::createReadNodesFromSelectedWriteNodes()
{
    // before the creations, which change the selection
    std::vector<std::pair<NodeGuiPtr, std::string> > writeNodes;
    for (NodesGuiList::const_iterator it = _imp->_selection.begin(); it != _imp->_selection.end(); ++it) {
        const std::string file = getWrittenFile( (*it)->getNode() );
        if ( !file.empty() ) {
            writeNodes.push_back( std::make_pair(*it, file) );
        }
    }
    // as the menu item, disabled then: its shortcut does nothing
    if ( writeNodes.empty() ) {
        return;
    }
    // with the undo groups of the callbacks of the creations
    const UndoStep_RAII step( this, tr("Create Read node(s)") );
    NodesGuiList readNodes;
    for (std::size_t i = 0; i < writeNodes.size(); ++i) {
        const NodeGuiPtr& writeNode = writeNodes[i].first;
        // below the Write node, and below the nodes already there
        const double spacing = writeNode->boundingRect().height();
        QRectF rect = writeNode->mapToScene( writeNode->boundingRect() ).boundingRect();
        do {
            rect.translate(0., 2. * spacing);
        } while ( std::any_of( _imp->_nodes.begin(), _imp->_nodes.end(), [&rect](const NodeGuiPtr& n) {
            return n->isVisible() && !dynamic_cast<BackdropGui*>( n.get() ) &&
                   rect.intersects( n->mapToScene( n->boundingRect() ).boundingRect() );
        } ) );

        CreateNodeArgs args( PLUGINID_NATRON_READ, getGroup() );
        args.setProperty<double>(kCreateNodeArgsPropNodeInitialPosition, rect.x(), 0);
        args.setProperty<double>(kCreateNodeArgsPropNodeInitialPosition, rect.y(), 1);
        args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
        args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
        const NodePtr readNode = createReadNodeOfWrittenFile(writeNode->getNode(), writeNodes[i].second, args);
        const NodeGuiPtr readNodeGui = readNode ? std::dynamic_pointer_cast<NodeGui>( readNode->getNodeGui() ) : NodeGuiPtr();
        if (readNodeGui) {
            readNodes.push_back(readNodeGui);
        }
    }
    if ( !readNodes.empty() ) {
        pushUndoCommand( new AddMultipleNodesCommand(this, readNodes) );
    }
}

void
NodeGraph::createGroupFromSelection()
{
    if ( !_imp->_selection.empty() ) {
        pushUndoCommand( new GroupFromSelectionCommand(this, _imp->_selection) );
    }
}

void
NodeGraph::expandSelectedGroups()
{
    NodesGuiList nodes;

    for (NodesGuiList::iterator it = _imp->_selection.begin(); it != _imp->_selection.end(); ++it) {
        NodeGroup* isGroup = (*it)->getNode()->isEffectGroup();
        if ( isGroup && (isGroup->getPluginID() == PLUGINID_NATRON_GROUP) ) {
            nodes.push_back(*it);
        }
    }
    if ( !nodes.empty() ) {
        pushUndoCommand( new InlineGroupCommand(this, nodes) );
    } else {
        Dialogs::warningDialog( tr("Expand group").toStdString(), tr("You must select a group to expand first").toStdString() );
    }
}

void
NodeGraph::onGroupNameChanged(const QString& /*name*/)
{
    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( getGroup().get() );

    assert(isGrp);
    if (isGrp) {
        std::string label;
        makeFullyQualifiedLabel(isGrp->getNode().get(), &label);
        setLabel(label);
        TabWidget* parent = dynamic_cast<TabWidget*>( parentWidget() );
        if (parent) {
            parent->setTabLabel( this, QString::fromUtf8( label.c_str() ) );
        }
    }
}

void
NodeGraph::onGroupScriptNameChanged(const QString& /*name*/)
{
    assert( qApp && qApp->thread() == QThread::currentThread() );

    NodeCollectionPtr group = getGroup();
    if (!group) {
        return;
    }
    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( group.get() );
    if (!isGrp) {
        return;
    }
    std::string newName = isGrp->getNode()->getFullyQualifiedName();
    if ( NATRON_PYTHON_NAMESPACE::isKeyword(newName) ) {
        Dialogs::errorDialog(isGrp->getNode()->getLabel(), newName + " is a Python keyword");

        return;
    }
    for (std::size_t i = 0; i < newName.size(); ++i) {
        if (newName[i] == '.') {
            newName[i] = '_';
        }
    }
    std::string oldName = getScriptName();
    for (std::size_t i = 0; i < oldName.size(); ++i) {
        if (oldName[i] == '.') {
            oldName[i] = '_';
        }
    }
    getGui()->unregisterTab(this);
    setScriptName(newName);
    getGui()->registerTab(this, this);
    TabWidget* parent = dynamic_cast<TabWidget*>( parentWidget() );
    if (parent) {
        parent->onTabScriptNameChanged(this, oldName, newName);
    }
}

bool
NodeGraph::copyNodesAndCreateInGroup(const NodesGuiList& nodes,
                                     const NodeCollectionPtr& group,
                                     std::list<std::pair<std::string, NodeGuiPtr> >& createdNodes)
{
    // Previews are not computed while the node tree is created: compute those of the created nodes
    // when this function returns, including on error. Declared before createNodeTree.
    RefreshPreviewsOfCreatedNodes_RAII refreshPreviews( getGui()->getApp(), group );
    {
        // a copy that fails tells no one (#1100)
        InputsConnectedInNodeTree_RAII inputsConnected( getGui()->getApp().get() );
        CreatingNodeTreeFlag_RAII createNodeTree( getGui()->getApp() );
        NodeClipBoard clipboard;
        _imp->copyNodesInternal(nodes, clipboard);

        std::map<std::string, std::string> oldNewScriptNamesMapping;
        std::list<NodeSerializationPtr> failedChildren;
        std::list<NodeSerializationPtr>::const_iterator itOther = clipboard.nodes.begin();
        for (std::list<NodeGuiSerializationPtr>::const_iterator it = clipboard.nodesUI.begin();
             it != clipboard.nodesUI.end(); ++it, ++itOther) {
            NodeGuiPtr node = _imp->pasteNode( *itOther, *it, QPointF(0, 0), group, std::string(), false, &oldNewScriptNamesMapping, &failedChildren);
            if ( !node || !failedChildren.empty() ) {
                // e.g. its create-instance action failed (#2794), or that of a node inside it, a group (#2822)
                return false;
            }
            oldNewScriptNamesMapping[(*itOther)->getNodeScriptName()] = node->getNode()->getScriptName();
            createdNodes.push_back( std::make_pair( (*itOther)->getNodeScriptName(), node ) );
        }
        inputsConnected.keep(); // told by the refresh below

        ///Now that all nodes have been duplicated, try to restore nodes connections
        _imp->restoreConnections(clipboard.nodes, createdNodes, oldNewScriptNamesMapping);

        //Restore links once all children are created for alias knobs/expressions
        NodesList allNodes;
        getGui()->getApp()->getProject()->getActiveNodesExpandGroups(&allNodes);

        std::list<NodeSerializationPtr>::const_iterator itSerialization = clipboard.nodes.begin();
        const bool atTopLevel = !dynamic_cast<NodeGroup*>( group.get() );
        // the links get the full names of the nodes inside the copied Groups (NodeGraphPrivate::addPastedInnerNames())
        std::map<std::string, std::string> linkNames = oldNewScriptNamesMapping;
        for (std::list<std::pair<std::string, NodeGuiPtr> > ::iterator it = createdNodes.begin(); it != createdNodes.end(); ++it, ++itSerialization) {
            NodeGraphPrivate::addPastedInnerNames( **itSerialization, it->second->getNode(), &linkNames );
        }
        itSerialization = clipboard.nodes.begin();
        for (std::list<std::pair<std::string, NodeGuiPtr> > ::iterator it = createdNodes.begin(); it != createdNodes.end(); ++it, ++itSerialization) {
            it->second->getNode()->storeKnobsLinks(**itSerialization, oldNewScriptNamesMapping);
            // should never fail, but must not throw out of the undo stack (#1612)
            NodeGraphPrivate::restorePastedLinksAndExpressions(**itSerialization, it->second->getNode(), allNodes, linkNames, oldNewScriptNamesMapping, atTopLevel);
        }

    }

    getGui()->getApp()->getProject()->forceComputeInputDependentDataOnAllTrees();

    return true;
}

QPointF
NodeGraph::getRootPos() const
{
    return _imp->_root->pos();
}

NATRON_NAMESPACE_EXIT
