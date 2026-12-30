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

#include "TabGroup.h"
#include <map>
#include <stdexcept>

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QTabWidget>
#include <QGridLayout>

#include "Engine/KnobTypes.h"


#define NATRON_FORM_LAYOUT_LINES_SPACING 0

NATRON_NAMESPACE_ENTER

struct TabGroupTab
{
    KnobGroupWPtr groupKnob;
    QWidget* tab;
    QGridLayout* layout;
    bool visible;

    TabGroupTab()
        : groupKnob()
        , tab(0)
        , layout(0)
        , visible(false)
    {
    }
};

struct TabGroupPrivate
{
    QTabWidget* tabWidget;
    std::vector<TabGroupTab> tabs;
    bool shownByOwner;

    TabGroupPrivate()
        : tabWidget(0)
        , tabs()
        , shownByOwner(true)
    {
    }

    bool oneTabVisible() const
    {
        for (std::size_t i = 0; i < tabs.size(); ++i) {
            if (tabs[i].visible) {
                return true;
            }
        }

        return false;
    }
};

TabGroup::TabGroup(QWidget* parent)
    : QFrame(parent)
    , _imp( new TabGroupPrivate() )
{
    setFrameShadow(QFrame::Raised);
    setFrameShape(QFrame::NoFrame);
    QHBoxLayout* frameLayout = new QHBoxLayout(this);
    _imp->tabWidget = new QTabWidget(this);
    frameLayout->addWidget(_imp->tabWidget);
}

TabGroup::~TabGroup()
{
}

bool
TabGroup::isEmpty() const
{
    return _imp->tabs.empty();
}

QGridLayout*
TabGroup::addTab(const KnobGroupPtr& group,
                 const QString& label)
{
    TabGroupTab* tabGroup = 0;

    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].groupKnob.lock() == group) {
            tabGroup = &_imp->tabs[i];
        }
    }

    if (!tabGroup) {
        _imp->tabs.resize(_imp->tabs.size() + 1);
        tabGroup = &_imp->tabs.back();
        tabGroup->groupKnob = group;
        bool visible = !group->getIsSecret();
        tabGroup->visible = visible;
        tabGroup->tab = new QWidget(_imp->tabWidget);
        tabGroup->tab->setObjectName(label);
        tabGroup->layout = new QGridLayout(tabGroup->tab);
        tabGroup->layout->setColumnStretch(1, 1);
        tabGroup->layout->setSpacing(NATRON_FORM_LAYOUT_LINES_SPACING); // unfortunately, this leaves extra space when parameters are hidden

        if (visible) {
            _imp->tabWidget->addTab(tabGroup->tab, label);
        }
        //tabGroup->tab->setVisible(visible);

        KnobSignalSlotHandlerPtr handler = group->getSignalSlotHandler();
        QObject::connect( handler.get(), SIGNAL(secretChanged()), this, SLOT(onGroupKnobSecretChanged()) );
    }
    assert(tabGroup->layout);

    return tabGroup->layout;
}

void
TabGroup::removeTab(KnobGroup* group)
{
    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].groupKnob.lock().get() == group) {
            // the index in the tab widget, which has no tab for the secret tabs (refreshTabSecretNess())
            const int index = _imp->tabWidget->indexOf(_imp->tabs[i].tab);
            if (index >= 0) {
                _imp->tabWidget->removeTab(index);
            }
            _imp->tabs[i].tab->deleteLater();
            _imp->tabs.erase(_imp->tabs.begin() + i);
            break;
        }
    }
    setVisible( _imp->shownByOwner && _imp->oneTabVisible() );
}

bool
TabGroup::hasTab(const KnobGroup* group) const
{
    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].groupKnob.lock().get() == group) {
            return true;
        }
    }

    return false;
}

void
TabGroup::refreshTabSecretNess(KnobGroup* groupKnob,
                               bool secret)
{
    bool isVisible = !secret;

    for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].groupKnob.lock().get() == groupKnob) {
            _imp->tabs[i].visible = isVisible;
            // the tab widget has no tab for the secret tabs: its indices are not the ones of tabs
            const int index = _imp->tabWidget->indexOf(_imp->tabs[i].tab);
            if (!isVisible) {
                _imp->tabs[i].tab->hide();
                if (index >= 0) {
                    _imp->tabWidget->removeTab(index);
                }
            } else if (index < 0) {
                // after the tabs before it that are shown
                int shownBefore = 0;
                for (std::size_t j = 0; j < i; ++j) {
                    if (_imp->tabWidget->indexOf(_imp->tabs[j].tab) >= 0) {
                        ++shownBefore;
                    }
                }
                _imp->tabs[i].tab->show();
                _imp->tabWidget->insertTab( shownBefore, _imp->tabs[i].tab, _imp->tabs[i].tab->objectName() );
            }
        }
    }
    setVisible( _imp->shownByOwner && _imp->oneTabVisible() );
}

void
TabGroup::setShownByOwner(bool shown)
{
    _imp->shownByOwner = shown;
    setVisible( shown && _imp->oneTabVisible() );
}

void
TabGroup::refreshTabSecretNess(KnobGroup* groupKnob)
{
    refreshTabSecretNess( groupKnob, groupKnob->getIsSecret() );
}

void
TabGroup::onGroupKnobSecretChanged()
{
    KnobSignalSlotHandler* handler = qobject_cast<KnobSignalSlotHandler*>( sender() );

    if (!handler) {
        return;
    }

    KnobIPtr knob = handler->getKnob();
    if (!knob) {
        return;
    }

    KnobGroup* groupKnob = dynamic_cast<KnobGroup*>( knob.get() );
    if (!groupKnob) {
        return;
    }
    refreshTabSecretNess(groupKnob);
}

NATRON_NAMESPACE_EXIT
NATRON_NAMESPACE_USING

#include "moc_TabGroup.cpp"
