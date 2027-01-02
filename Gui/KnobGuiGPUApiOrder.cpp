/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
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

#include "KnobGuiGPUApiOrder.h"

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QHBoxLayout>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/Settings.h"

#include "Gui/GPUApiOrderEdit.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/KnobUndoCommand.h"

NATRON_NAMESPACE_ENTER

KnobGuiGPUApiOrder::KnobGuiGPUApiOrder(KnobIPtr knob,
                                       KnobGuiContainerI *container)
    : KnobGui(knob, container)
{
    _knob = std::dynamic_pointer_cast<KnobString>(knob);
}

KnobGuiGPUApiOrder::~KnobGuiGPUApiOrder()
{
}

NodePtr
KnobGuiGPUApiOrder::getNode() const
{
    KnobStringPtr knob = _knob.lock();
    EffectInstance* effect = knob ? dynamic_cast<EffectInstance*>( knob->getHolder() ) : nullptr;

    return effect ? effect->getNode() : NodePtr();
}

void
KnobGuiGPUApiOrder::createWidget(QHBoxLayout* layout)
{
    const NodePtr node = getNode();
    // on two lines: the Node tab may be narrow
    _edit = new GPUApiOrderEdit( node ? tr("Same as in\nthe Preferences") : QString(), layout->parentWidget() );
    updateToolTip();
    layout->addWidget(_edit);
    QObject::connect( _edit, SIGNAL(orderEdited()), this, SLOT(onOrderEdited()) );
    if (node) {
        QObject::connect( appPTR->getCurrentSettings().get(), SIGNAL(settingChanged(KnobI*)), this, SLOT(onSettingChanged(KnobI*)) );
    }
}

void
KnobGuiGPUApiOrder::removeSpecificGui()
{
    if (_edit) {
        _edit->deleteLater();
        _edit = nullptr;
    }
}

void
KnobGuiGPUApiOrder::onOrderEdited()
{
    KnobStringPtr knob = _knob.lock();
    if (knob) {
        KnobUndoCommand<std::string>* command = new KnobUndoCommand<std::string>( shared_from_this(), knob->getValue(), _edit->getOrder() );
        command->setMergeable(false); // each click is an undo step
        pushUndoCommand(command);
    }
}

void
KnobGuiGPUApiOrder::onSettingChanged(KnobI* setting)
{
    const std::string& name = setting->getName();
    if ( (name == kGPUApiOrderKnobName) || (name == kPluginGPUApiOrderKnobName) ) {
        updateGUI(0);
    }
}

void
KnobGuiGPUApiOrder::updateGUI(int /*dimension*/)
{
    KnobStringPtr knob = _knob.lock();
    if (!knob || !_edit) {
        return;
    }
    const NodePtr node = getNode();
    const EffectInstancePtr effect = node ? node->getEffectInstance() : EffectInstancePtr();
    _edit->setPlugin( node ? node->getPlugin() : nullptr, !effect || effect->canRenderOnCPU() );
    _edit->setOrder( knob->getValue(), node ? node->getGPUApiOrderList(nullptr, true) : std::string() );
}

void
KnobGuiGPUApiOrder::_hide()
{
    if (_edit) {
        _edit->hide();
    }
}

void
KnobGuiGPUApiOrder::_show()
{
    if (_edit) {
        _edit->show();
    }
}

void
KnobGuiGPUApiOrder::setEnabled()
{
    KnobStringPtr knob = _knob.lock();
    if (knob && _edit) {
        // the value of an expression isn't edited here
        _edit->setEnabled( knob->isEnabled(0) && knob->getExpression(0).empty() );
    }
}

void
KnobGuiGPUApiOrder::reflectExpressionState(int /*dimension*/,
                                           bool /*hasExpr*/)
{
    setEnabled();
}

void
KnobGuiGPUApiOrder::updateToolTip()
{
    if ( _edit && hasToolTip() ) {
        _edit->setToolTip( toolTip() );
    }
}

void
KnobGuiGPUApiOrder::setReadOnly(bool readOnly,
                                int /*dimension*/)
{
    if (!readOnly) {
        setEnabled(); // not under an expression
    } else if (_edit) {
        _edit->setEnabled(false);
    }
}

KnobIPtr
KnobGuiGPUApiOrder::getKnob() const
{
    return _knob.lock();
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_KnobGuiGPUApiOrder.cpp"
