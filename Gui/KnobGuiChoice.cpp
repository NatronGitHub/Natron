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

#include "KnobGuiChoice.h"

#include <cfloat>
#include <algorithm> // min, max
#include <stdexcept>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QGridLayout>
#include <QHBoxLayout>
#include <QStyle>
#include <QColorDialog>
#include <QToolTip>
#include <QTreeWidget>
#include <QAction>
#include <QTreeWidgetItem>
#include <QMenu>
#include <QHeaderView>
#include <QApplication>
#include <QScrollArea>
GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
// /opt/local/include/QtGui/qmime.h:119:10: warning: private field 'type' is not used [-Wunused-private-field]
#include <QKeyEvent>
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON
#include <QDebug>
#include <QFontComboBox>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/Image.h"
#include "Engine/KnobTypes.h"
#include "Engine/Lut.h"
#include "Engine/Node.h"
#include "Engine/EffectInstance.h"
#include "Engine/Project.h"
#include "Engine/Settings.h"
#include "Engine/TimeLine.h"
#include "Engine/Utils.h" // convertFromPlainText

#include "Gui/Button.h"
#include "Gui/ClickableLabel.h"
#include "Gui/ComboBox.h"
#include "Gui/CurveGui.h"
#include "Gui/DockablePanel.h"
#include "Gui/GroupBoxLabel.h"
#include "Gui/Gui.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/GuiMacros.h"
#include "Gui/KnobUndoCommand.h"
#include "Gui/KnobWidgetDnD.h"
#include "Gui/Label.h"
#include "Gui/NewLayerDialog.h"
#include "Gui/ProjectGui.h"
#include "Gui/ScaleSliderQWidget.h"
#include "Gui/SpinBox.h"
#include "Gui/TabGroup.h"

#include <ofxNatron.h>


NATRON_NAMESPACE_ENTER
using std::make_pair;


//=============================CHOICE_KNOB_GUI===================================
KnobComboBox::KnobComboBox(const KnobGuiPtr& knob,
                           int dimension,
                           QWidget* parent)
    : ComboBox(parent)
    , _dnd( KnobWidgetDnD::create(knob, dimension, this) )
{
}

KnobComboBox::~KnobComboBox()
{
}

void
KnobComboBox::wheelEvent(QWheelEvent *e)
{
    bool mustIgnore = false;

    if ( !_dnd->mouseWheel(e) ) {
        mustIgnore = true;
        ignoreWheelEvent = true;
    }
    ComboBox::wheelEvent(e);
    if (mustIgnore) {
        ignoreWheelEvent = false;
    }
}

void
KnobComboBox::enterEvent(QtCompat::QEnterEvent* e)
{
    _dnd->mouseEnter(e);
    ComboBox::enterEvent(e);
}

void
KnobComboBox::leaveEvent(QEvent* e)
{
    _dnd->mouseLeave(e);
    ComboBox::leaveEvent(e);
}

void
KnobComboBox::keyPressEvent(QKeyEvent* e)
{
    _dnd->keyPress(e);
    ComboBox::keyPressEvent(e);
}

void
KnobComboBox::keyReleaseEvent(QKeyEvent* e)
{
    _dnd->keyRelease(e);
    ComboBox::keyReleaseEvent(e);
}

void
KnobComboBox::mousePressEvent(QMouseEvent* e)
{
    if ( !_dnd->mousePress(e) ) {
        ComboBox::mousePressEvent(e);
    }
}

void
KnobComboBox::mouseMoveEvent(QMouseEvent* e)
{
    if ( !_dnd->mouseMove(e) ) {
        ComboBox::mouseMoveEvent(e);
    }
}

void
KnobComboBox::mouseReleaseEvent(QMouseEvent* e)
{
    _dnd->mouseRelease(e);
    ComboBox::mouseReleaseEvent(e);
}

void
KnobComboBox::dragEnterEvent(QDragEnterEvent* e)
{
    if ( !_dnd->dragEnter(e) ) {
        ComboBox::dragEnterEvent(e);
    }
}

void
KnobComboBox::dragMoveEvent(QDragMoveEvent* e)
{
    if ( !_dnd->dragMove(e) ) {
        ComboBox::dragMoveEvent(e);
    }
}

void
KnobComboBox::dropEvent(QDropEvent* e)
{
    if ( !_dnd->drop(e) ) {
        ComboBox::dropEvent(e);
    }
}

void
KnobComboBox::focusInEvent(QFocusEvent* e)
{
    _dnd->focusIn(e);
    ComboBox::focusInEvent(e);
}

void
KnobComboBox::focusOutEvent(QFocusEvent* e)
{
    _dnd->focusOut(e);
    ComboBox::focusOutEvent(e);
}

KnobGuiChoice::KnobGuiChoice(KnobIPtr knob,
                             KnobGuiContainerI *container)
    : KnobGui(knob, container)
    , _comboBoxes()
{
    KnobChoicePtr k = std::dynamic_pointer_cast<KnobChoice>(knob);
    QObject::connect( k.get(), SIGNAL(populated()), this, SLOT(onEntriesPopulated()) );
    QObject::connect( k.get(), SIGNAL(entryAppended()), this, SLOT(onEntryAppended()) );
    QObject::connect( k.get(), SIGNAL(entriesReset()), this, SLOT(onEntriesReset()) );

    _knob = k;
}

KnobGuiChoice::~KnobGuiChoice()
{
}

void
KnobGuiChoice::removeSpecificGui()
{
    for (KnobComboBox * comboBox : _comboBoxes) {
        comboBox->deleteLater();
    }
    _comboBoxes.clear();
}

void
KnobGuiChoice::createWidget(QHBoxLayout* layout)
{
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    for (int i = 0; i < knob->getDimension(); ++i) {
        KnobComboBox* comboBox = new KnobComboBox( shared_from_this(), i, layout->parentWidget() );
        comboBox->setCascading( knob->isCascading() );
        _comboBoxes.push_back(comboBox);
    }
    onEntriesPopulated();

    for (int i = 0; i < (int)_comboBoxes.size(); ++i) {
        KnobComboBox* comboBox = _comboBoxes[i];
        QObject::connect( comboBox, static_cast<void (ComboBox::*)(int)>(&ComboBox::currentIndexChanged), this, [this, i](int item) {
            onCurrentIndexChanged(i, item);
        } );
        QObject::connect( comboBox, SIGNAL(itemNewSelected()), this, SLOT(onItemNewSelected()) );
        ///set the copy/link actions in the right click menu
        enableRightClickMenu(comboBox, i);

        layout->addWidget(comboBox);
    }
}

void
KnobGuiChoice::onCurrentIndexChanged(int dimension,
                                     int i)
{
    setWarningValue( KnobGui::eKnobWarningChoiceMenuOutOfDate, QString() );
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    // the menu item i shows the entry _menuEntries[i] (the "New" item emits itemNewSelected() instead)
    if ( (i < 0) || ( i >= (int)_menuEntries.size() ) ) {
        return;
    }
    // each pick is its own undo step: two picks in a row are two steps, as two values typed in a field
    KnobUndoCommand<int>* command = new KnobUndoCommand<int>(shared_from_this(), knob->getValue(dimension),
                                                             _menuEntries[i], dimension, false, 0);
    command->setMergeable(false);
    pushUndoCommand(command);
}

int
KnobGuiChoice::menuIndexOfEntry(int entryIndex) const
{
    std::vector<int>::const_iterator found = std::find(_menuEntries.begin(), _menuEntries.end(), entryIndex);

    return ( found == _menuEntries.end() ) ? -1 : (int)( found - _menuEntries.begin() );
}

void
KnobGuiChoice::onEntryAppended()
{
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }

    std::vector<ChoiceOption> options = knob->getEntries_mt_safe();
    std::vector<int> order = knob->getDisplayOrder_mt_safe();
    // KnobChoice::appendChoice() displays the new entries last: the menu items stay in place
    if ( ( order.size() != options.size() ) || ( order.size() < _menuEntries.size() ) ||
         !std::equal( _menuEntries.begin(), _menuEntries.end(), order.begin() ) ) {
        onEntriesPopulated();

        return;
    }

    for (std::size_t i = _menuEntries.size(); i < order.size(); ++i) {
        const ChoiceOption& option = options[order[i]];
        for (KnobComboBox * comboBox : _comboBoxes) {
            if ( knob->getHostCanAddOptions() ) {
                comboBox->insertItem(comboBox->count() - 1, QString::fromUtf8(option.label.c_str()), QIcon(), QKeySequence(), QString::fromUtf8(option.tooltip.c_str()));
            } else {
                comboBox->addItem(QString::fromUtf8(option.label.c_str()), QIcon(), QKeySequence(), QString::fromUtf8(option.tooltip.c_str()));
            }
        }
        _menuEntries.push_back(order[i]);
    }

    for (int i = 0; i < (int)_comboBoxes.size(); ++i) {
        updateGUI(i);
    }
}

void
KnobGuiChoice::onEntriesReset()
{
    onEntriesPopulated();
}


void
KnobGuiChoice::onEntriesPopulated()
{
    KnobChoicePtr knob = _knob.lock();

    for (KnobComboBox * comboBox : _comboBoxes) {
        comboBox->clear();
    }
    _menuEntries.clear();
    std::vector<ChoiceOption> entries = knob->getEntries_mt_safe();
    std::vector<int> order = knob->getDisplayOrder_mt_safe();
    if ( order.size() != entries.size() ) {
        // the entries changed in between (another thread): show them in their natural order, populated() follows
        order.resize( entries.size() );
        for (std::size_t i = 0; i < order.size(); ++i) {
            order[i] = (int)i;
        }
    }

    // the entries in their display order (kOfxParamPropChoiceOrder)
    for (int index : order) {
        const ChoiceOption& entry = entries[index];
        for (KnobComboBox * comboBox : _comboBoxes) {
            comboBox->addItem( QString::fromUtf8( entry.label.c_str() ), QIcon(), QKeySequence(), QString::fromUtf8( entry.tooltip.c_str() ) );
        }
    } // for all entries
    _menuEntries.swap(order);

    // the "New" menu is only added to the menus to which the host can add options (the output channels, and the
    // plug-in menus with kNatronOfxParamPropChoiceHostCanAddOptions): it creates a plane on the node
    if (knob->getHostCanAddOptions()) {
        for (KnobComboBox * comboBox : _comboBoxes) {
            comboBox->addItemNew();
        }
    }

    for (int i = 0; i < (int)_comboBoxes.size(); ++i) {
        updateGUI(i);
    }
}

void
KnobGuiChoice::onItemNewSelected()
{
    NewLayerDialog dialog( ImagePlaneDesc::getNoneComponents(), getGui() );

    if ( GuiApplicationManager::execModalDialog(&dialog) ) {
        ImagePlaneDesc comps = dialog.getComponents();
        if ( comps == ImagePlaneDesc::getNoneComponents() ) {
            Dialogs::errorDialog( tr("Layer").toStdString(), tr("A layer must contain at least 1 channel and channel names must be "
                                     "Python compliant.").toStdString() );

            return;
        }
        KnobChoicePtr knob = _knob.lock();
        if (!knob) {
            return;
        }
        KnobHolder* holder = knob->getHolder();
        assert(holder);
        EffectInstance* effect = dynamic_cast<EffectInstance*>(holder);
        assert(effect);
        if (effect) {
            assert( effect->getNode() );
            // the new plane is selected in this menu
            if ( !effect->getNode()->addUserComponents(comps, knob) ) {
                Dialogs::errorDialog( tr("Layer").toStdString(), tr("A Layer with the same name already exists").toStdString() );
            }
        }
    }
}

void
KnobGuiChoice::reflectExpressionState(int dimension,
                                      bool hasExpr)
{
    if ( (dimension < 0) || ( dimension >= (int)_comboBoxes.size() ) ) {
        return;
    }
    KnobComboBox* comboBox = _comboBoxes[dimension];
    comboBox->setAnimation(3);
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    bool isEnabled = knob->isEnabled(dimension);
    comboBox->setEnabled_natron(!hasExpr && isEnabled);
}

void
KnobGuiChoice::updateToolTip()
{
    QString tt = toolTip();

    for (KnobComboBox * comboBox : _comboBoxes) {
        comboBox->setToolTip( tt );
    }
}

// The project only saves the choice ID that was selected and not the associated label.
// If the ID cannot be found in the menu upon loading the project, then the ID of the choice
// will be displayed in the menu.
// For a plane selector, if the plane is not present in the menu when loading the project it will display
// the raw ID of the plane which contains stuff that should not be displayed to the user.
static void ensureUnknownChocieIsNotInternalPlaneID(QString& label)
{
    if (label.contains(QLatin1String(kNatronColorPlaneID))) {
        label.replace(QLatin1String(kNatronColorPlaneID), QLatin1String(kNatronColorPlaneLabel)); ;
    } else if (label.contains(QLatin1String(kNatronBackwardMotionVectorsPlaneID))) {
        label.replace(QLatin1String(kNatronBackwardMotionVectorsPlaneID), QLatin1String(kNatronBackwardMotionVectorsPlaneLabel)); ;
    } else if (label.contains(QLatin1String(kNatronForwardMotionVectorsPlaneID))) {
        label.replace(QLatin1String(kNatronForwardMotionVectorsPlaneID), QLatin1String(kNatronForwardMotionVectorsPlaneLabel)); ;
    } else if (label.contains(QLatin1String(kNatronDisparityLeftPlaneID))) {
        label.replace(QLatin1String(kNatronDisparityLeftPlaneID), QLatin1String(kNatronDisparityLeftPlaneLabel)); ;
    } else if (label.contains(QLatin1String(kNatronDisparityRightPlaneID))) {
        label.replace(QLatin1String(kNatronDisparityRightPlaneID), QLatin1String(kNatronDisparityRightPlaneLabel)); ;
    }

}

void
KnobGuiChoice::updateGUI(int dimension)
{
    ///we don't use setCurrentIndex because the signal emitted by combobox will call onCurrentIndexChanged and
    ///change the internal value of the knob again...
    ///The slot connected to onCurrentIndexChanged is reserved to catch user interaction with the combobox.
    ///This function is called in response to an internal change.
    KnobChoicePtr knob = _knob.lock();
    if ( _comboBoxes.empty() ) {
        return;
    }
    if (dimension < 0) {
        // all the dimensions
        for (int i = 0; i < (int)_comboBoxes.size(); ++i) {
            updateGUI(i);
        }

        return;
    }
    if (dimension > 0) {
        // the other menus of a view pair (the active entry is the one of the first dimension): an index that is
        // not an option shows the first one, as the plug-in reads it (KnobChoice::eOptionRestorationIndex)
        if ( dimension < (int)_comboBoxes.size() ) {
            _comboBoxes[dimension]->setCurrentIndex_no_emit( menuIndexOfEntry( knob->optionIndexOrFirst( knob->getValue(dimension) ) ) );
        }

        return;
    }
    KnobComboBox* comboBox = _comboBoxes[0];
    ChoiceOption activeEntry = knob->getActiveEntry();

    QString activeEntryLabel;
    if (!activeEntry.label.empty()) {
        activeEntryLabel = QString::fromUtf8(activeEntry.label.c_str());
    } else {
        activeEntryLabel = QString::fromUtf8(activeEntry.id.c_str());
    }
    if ( !activeEntry.id.empty() ) {
        bool activeIndexPresent = knob->isActiveEntryPresentInEntries();
        if (!activeIndexPresent) {
            QString error = tr("The value %1 no longer exist in the menu.").arg(activeEntryLabel);
            setWarningValue( KnobGui::eKnobWarningChoiceMenuOutOfDate, NATRON_NAMESPACE::convertFromPlainText(error, NATRON_NAMESPACE::WhiteSpaceNormal) );
        } else {
            setWarningValue( KnobGui::eKnobWarningChoiceMenuOutOfDate, QString() );
        }
    }
    if ( comboBox->isCascading() || activeEntry.id.empty() ) {
        comboBox->setCurrentIndex_no_emit( menuIndexOfEntry( knob->getValue() ) );
    } else {
        ensureUnknownChocieIsNotInternalPlaneID(activeEntryLabel);
        comboBox->setCurrentText_no_emit( activeEntryLabel );
    }
}

void
KnobGuiChoice::reflectAnimationLevel(int dimension,
                                     AnimationLevelEnum level)
{
    if ( (dimension < 0) || ( dimension >= (int)_comboBoxes.size() ) ) {
        return;
    }
    KnobComboBox* comboBox = _comboBoxes[dimension];
    int value;

    switch (level) {
    case eAnimationLevelNone:
        value = 0;
        break;
    case eAnimationLevelInterpolatedValue:
        value = 1;
        break;
    case eAnimationLevelOnKeyframe:
        value = 2;
        break;
    default:
        value = 0;
        break;
    }
    if ( value != comboBox->getAnimation() ) {
        comboBox->setAnimation(value);
    }
}

void
KnobGuiChoice::_hide()
{
    for (KnobComboBox * comboBox : _comboBoxes) {
        comboBox->hide();
    }
}

void
KnobGuiChoice::_show()
{
    for (KnobComboBox * comboBox : _comboBoxes) {
        comboBox->show();
    }
}

void
KnobGuiChoice::setEnabled()
{
    KnobChoicePtr knob = _knob.lock();

    for (int i = 0; i < (int)_comboBoxes.size(); ++i) {
        bool b = knob->isEnabled(i) && knob->getExpression(i).empty();
        _comboBoxes[i]->setEnabled_natron(b);
        // a linked dimension: readable, in italic (a disabled one keeps the disabled look)
        _comboBoxes[i]->setLinked( knob->isSlave(i) );
    }
}

void
KnobGuiChoice::setReadOnly(bool readOnly,
                           int dimension)
{
    KnobChoicePtr knob = _knob.lock();

    for (int i = 0; i < (int)_comboBoxes.size(); ++i) {
        if ( (dimension == -1) || (dimension == i) ) {
            // not editable under an expression
            _comboBoxes[i]->setEnabled_natron( !readOnly && knob && knob->getExpression(i).empty() );
        }
    }
}

void
KnobGuiChoice::setDirty(bool dirty)
{
    for (KnobComboBox * comboBox : _comboBoxes) {
        comboBox->setDirty(dirty);
    }
}

KnobIPtr
KnobGuiChoice::getKnob() const
{
    return _knob.lock();
}

void
KnobGuiChoice::reflectModificationsState()
{
    KnobChoicePtr knob = _knob.lock();
    if (!knob) {
        return;
    }
    for (int i = 0; i < (int)_comboBoxes.size(); ++i) {
        _comboBoxes[i]->setAltered( !knob->hasModifications(i) );
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_KnobGuiChoice.cpp"
