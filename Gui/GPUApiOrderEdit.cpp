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

#include "GPUApiOrderEdit.h"

#include <algorithm>
#include <optional>
#include <string>
#include <vector>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCheckBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QKeySequence>
#include <QListWidget>
#include <QStringList>
#include <QVBoxLayout>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/AppManager.h"
#include "Engine/GPURender.h"
#include "Engine/Plugin.h"
#include "Engine/Settings.h"

#include "Gui/Button.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/ThemeColors.h"

NATRON_NAMESPACE_ENTER

namespace {
// the GPU API of an entry, none for the CPU or for an entry that isn't known
std::optional<GPUApi>
apiOf(const std::string& entry)
{
    for (GPUApi api : gpuApis()) {
        if ( entry == gpuApiName(api) ) {
            return api;
        }
    }

    return std::nullopt;
}

// the four GPU APIs and the CPU, in the order of list
std::vector<std::string>
entriesOf(const std::string& list)
{
    std::vector<std::string> ret;
    for ( const std::string& e : GPUApiList::entries(list) ) {
        if ( (e == GPUApiList::kCPU) || apiOf(e) ) {
            ret.push_back(e);
        }
    }

    return ret;
}

// why plugin can't render with an entry on this computer, "" if it can, or without a plug-in
QString
whyUnavailable(const std::string& entry,
               const Plugin* plugin,
               bool canRenderOnCPU)
{
    const QString name = QString::fromStdString(entry);
    const std::optional<GPUApi> api = apiOf(entry);
    if (!plugin) {
        return QString();
    }
    if (!api) {
        return canRenderOnCPU ? QString() : GPUApiOrderEdit::tr("The plug-in can't render on the CPU");
    }
    if ( !plugin->declaresGPUApi(*api) ) {
        return GPUApiOrderEdit::tr("The plug-in doesn't support %1 on this computer").arg(name);
    }

    return appPTR->getCurrentSettings()->isGPUApiAvailable(*api) ? QString() : GPUApiOrderEdit::tr("%1 is not available on this computer").arg(name);
}

// whether an entry of a list, whose order is order, is used
bool
isUsed(const GPUApiOrder& order,
       const std::string& entry)
{
    const std::optional<GPUApi> api = apiOf(entry);

    return !api || order.allows(*api);
}
} // anonymous namespace

GPUApiOrderEdit::GPUApiOrderEdit(const QString& inheritLabel,
                                 QWidget* parent)
    : QWidget(parent)
    , _list( new QListWidget(this) )
    , _up( new Button(tr("Up"), this) )
    , _down( new Button(tr("Down"), this) )
{
    QVBoxLayout* mainLayout = new QVBoxLayout(this);
    mainLayout->setContentsMargins(0, 0, 0, 0);
    if ( !inheritLabel.isEmpty() ) {
        _inherit = new QCheckBox(inheritLabel, this);
        _inherit->setObjectName( QString::fromUtf8("GPUApiOrderInherit") );
        mainLayout->addWidget(_inherit);
        // clicked(): only the user's changes
        QObject::connect( _inherit, SIGNAL(clicked(bool)), this, SLOT(onInheritClicked(bool)) );
    }
    QHBoxLayout* listLayout = new QHBoxLayout;
    listLayout->setContentsMargins(0, 0, 0, 0);
    mainLayout->addLayout(listLayout);

    _list->setObjectName( QString::fromUtf8("GPUApiOrderList") );
    _list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _list->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    _list->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    _list->installEventFilter(this);
    listLayout->addWidget(_list);

    QVBoxLayout* buttonsLayout = new QVBoxLayout;
    buttonsLayout->setContentsMargins(0, 0, 0, 0);
    _up->setObjectName( QString::fromUtf8("GPUApiOrderUp") );
    _up->setToolTip( tr("Move the selected entry up (%1 in the list)").arg( QKeySequence(Qt::CTRL | Qt::Key_Up).toString(QKeySequence::NativeText) ) );
    _down->setObjectName( QString::fromUtf8("GPUApiOrderDown") );
    _down->setToolTip( tr("Move the selected entry down (%1 in the list)").arg( QKeySequence(Qt::CTRL | Qt::Key_Down).toString(QKeySequence::NativeText) ) );
    for (Button * b : { _up, _down }) {
        b->setFocusPolicy(Qt::StrongFocus);
        buttonsLayout->addWidget(b);
    }
    buttonsLayout->addStretch();
    listLayout->addLayout(buttonsLayout);
    listLayout->addStretch();
    mainLayout->addStretch();

    QObject::connect( _up, SIGNAL(clicked(bool)), this, SLOT(onUpClicked()) );
    QObject::connect( _down, SIGNAL(clicked(bool)), this, SLOT(onDownClicked()) );
    QObject::connect( _list, SIGNAL(currentRowChanged(int)), this, SLOT(refreshButtons()) );
}

QString
GPUApiOrderEdit::toText(const std::string& list,
                        const Plugin* plugin)
{
    QStringList used, unused;
    const bool cpu = plugin->canRenderOnCPU();
    const GPUApiOrder order = GPUApiList::order(list, cpu);
    for ( const std::string& e : entriesOf(list) ) {
        if ( whyUnavailable(e, plugin, cpu).isEmpty() ) {
            (isUsed(order, e) ? used : unused) << QString::fromStdString(e);
        }
    }
    const QString separator = QString::fromUtf8(", ");
    const QString text = used.isEmpty() ? tr("None on this computer") : used.join(separator);

    return unused.isEmpty() ? text : tr("%1 (not used: %2)").arg( text, unused.join(separator) );
}

void
GPUApiOrderEdit::setPlugin(const Plugin* plugin,
                           bool canRenderOnCPU)
{
    _plugin = plugin;
    _canRenderOnCPU = canRenderOnCPU;
    refresh();
}

void
GPUApiOrderEdit::setOrder(const std::string& list,
                          const std::string& inherited)
{
    _order = list;
    _inherited = inherited;
    refresh();
}

const std::string&
GPUApiOrderEdit::shownList() const
{
    return _order.empty() ? _inherited : _order;
}

void
GPUApiOrderEdit::refresh()
{
    const bool inherits = _inherit && _order.empty();
    if (_inherit) {
        _inherit->setChecked(inherits);
    }
    const QListWidgetItem* current = _list->currentItem();
    const QString currentEntry = current ? current->data(Qt::UserRole).toString() : QString();
    _list->clear();
    // halfway between the text and the background of the list (palette(light) in the stylesheet), still legible. Not the
    // colour of a disabled text, which is black in the dark theme
    const QColor text = palette().color(QPalette::Active, QPalette::Text);
    const QColor background = palette().color(QPalette::Active, QPalette::Light);
    const QColor middle( (text.red() + background.red()) / 2, (text.green() + background.green()) / 2, (text.blue() + background.blue()) / 2 );
    const QColor unavailableColor = ThemeColors::readableOn(middle, background, 3.);
    const GPUApiOrder order = GPUApiList::order(shownList(), _canRenderOnCPU);
    for ( const std::string& e : entriesOf( shownList() ) ) {
        const QString entry = QString::fromStdString(e);
        QListWidgetItem* item = new QListWidgetItem(entry, _list);
        item->setData(Qt::UserRole, entry);
        QFont f = _list->font();
        QStringList tips;
        // (not with texts such as "(not used)", which the Node tab has no room for)
        const QString why = whyUnavailable(e, _plugin, _canRenderOnCPU);
        if ( !why.isEmpty() ) {
            f.setItalic(true);
            item->setForeground(unavailableColor);
            tips << why;
        }
        if ( !isUsed(order, e) ) {
            f.setStrikeOut(true);
            tips << ( _canRenderOnCPU ? tr("%1 is below CPU: it is not used").arg(entry) :
                      tr("%1 is not in the list of the script that set it: it is not used").arg(entry) );
        }
        if (e == GPUApiList::kCPU) {
            f.setBold(true);
            if (!_plugin) {
                tips << tr("The GPU APIs below CPU are not used, except by the plug-ins that can't render on the CPU");
            } else if (_canRenderOnCPU) {
                tips << tr("The GPU APIs below CPU are not used");
            }
        }
        item->setFont(f);
        item->setToolTip( tips.join( QLatin1Char('\n') ) );
        if (entry == currentEntry) {
            _list->setCurrentItem(item);
        }
    }
    _list->setFixedHeight( _list->count() * _list->sizeHintForRow(0) + 2 * _list->frameWidth() );
    _list->setEnabled(!inherits);
    refreshButtons();
}

void
GPUApiOrderEdit::refreshButtons()
{
    const int row = _list->currentRow();
    const bool editable = _list->isEnabledTo(this) && (row >= 0);
    _up->setEnabled( editable && (row > 0) );
    _down->setEnabled( editable && (row + 1 < _list->count()) );
}

void
GPUApiOrderEdit::onInheritClicked(bool inherit)
{
    // its own list starts as the one of the level above, completed: it names all the APIs, so that each has a place on
    // another computer, which may have it
    _order = inherit ? std::string() : GPUApiList::join( entriesOf(_inherited) );
    refresh();
    Q_EMIT orderEdited();
}

void
GPUApiOrderEdit::onUpClicked()
{
    moveCurrent(-1);
}

void
GPUApiOrderEdit::onDownClicked()
{
    moveCurrent(1);
}

void
GPUApiOrderEdit::moveCurrent(int delta)
{
    std::vector<std::string> shown = entriesOf( shownList() );
    const int from = _list->currentRow();
    const int to = from + delta;
    if ( (from < 0) || (to < 0) || ( to >= (int)shown.size() ) ) {
        return;
    }
    std::swap(shown[from], shown[to]);
    _order = GPUApiList::join(shown);
    refresh();
    Q_EMIT orderEdited();
}

void
GPUApiOrderEdit::changeEvent(QEvent* event)
{
    QWidget::changeEvent(event);
    if (event->type() == QEvent::PaletteChange) {
        refresh(); // the colour of the entries that are not available
    }
}

bool
GPUApiOrderEdit::eventFilter(QObject* watched,
                             QEvent* event)
{
    if ( (watched == _list) && ( (event->type() == QEvent::ShortcutOverride) || (event->type() == QEvent::KeyPress) ) ) {
        QKeyEvent* e = static_cast<QKeyEvent*>(event);
        // (the arrow keys may have the keypad modifier)
        const bool ctrl = (e->modifiers() & ~Qt::KeypadModifier) == Qt::ControlModifier;
        if ( ctrl && ( (e->key() == Qt::Key_Up) || (e->key() == Qt::Key_Down) ) ) {
            e->accept(); // not a shortcut of the window
            if (event->type() == QEvent::KeyPress) {
                moveCurrent( (e->key() == Qt::Key_Up) ? -1 : 1 );
            }

            return true;
        }
    }

    return QWidget::eventFilter(watched, event);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_GPUApiOrderEdit.cpp"
