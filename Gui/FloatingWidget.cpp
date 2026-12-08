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

#include "FloatingWidget.h"

#include <cassert>
#include <algorithm> // min, max
#include <stdexcept>
#include <vector>

#include <QSize>
#include <QHBoxLayout>
#include <QApplication> // qApp

#include <QScreen>

#include <QScrollArea>
#include <QPointer>

#include "Engine/Project.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/Splitter.h"
#include "Gui/TabWidget.h"

NATRON_NAMESPACE_ENTER

FloatingWidget::FloatingWidget(Gui* gui,
                               QWidget* parent)
    : QWidget(parent, Qt::Tool) // use Qt::Tool instead of Qt::Window to get a minimal titlebar
    , SerializableWindow()
    , _embeddedWidget(0)
    , _scrollArea(0)
    , _layout(0)
    , _gui(gui)
{
    setAttribute(Qt::WA_DeleteOnClose, true);
    if (gui) {
        ProjectPtr project = gui->getApp()->getProject();
        QObject::connect( project.get(), SIGNAL(projectNameChanged(QString,bool)), this, SLOT(onProjectNameChanged(QString,bool)) );
        onProjectNameChanged(project->getProjectPath(), false);
    }
    _layout = new QVBoxLayout(this);
    _layout->setContentsMargins(0, 0, 0, 0);
    _scrollArea = new QScrollArea(this);
    _layout->addWidget(_scrollArea);
    _scrollArea->setWidgetResizable(true);
}

void
FloatingWidget::onProjectNameChanged(const QString& filePath,
                                     bool modified)
{
    // handles window title and appearance formatting
    // http://doc.qt.io/qt-4.8/qwidget.html#windowModified-prop
    setWindowModified(modified);
    // http://doc.qt.io/qt-4.8/qwidget.html#windowFilePath-prop
    setWindowFilePath(filePath);
}

// Appends the panes of w, a TabWidget or a Splitter of them, to panes.
static void
getPanesRecursively(QWidget* w,
                    std::vector<QPointer<TabWidget> >* panes)
{
    TabWidget* isTab = dynamic_cast<TabWidget*>(w);

    if (isTab) {
        panes->push_back(isTab);

        return;
    }
    Splitter* isSplitter = dynamic_cast<Splitter*>(w);
    if (isSplitter) {
        for (int i = 0; i < isSplitter->count(); ++i) {
            getPanesRecursively(isSplitter->widget(i), panes);
        }
    }
}

// Closes every pane of w, a TabWidget or a Splitter of them. Returns true if w had panes and all of them were closed:
// false for a DockablePanel, and while the Gui closes, when TabWidget::closePane() does nothing and the panes stay
// registered, with their tabs (e.g. the Node Graph, which ~Gui() still uses). closePane() clears the name last.
// The panes are listed first: TabWidget::closePane() moves the other side of its split out of the splitter (it
// becomes the embedded widget of the window), so walking the splitters while closing missed the panes after the
// first one, which stayed registered and hidden, with their tabs (#2086).
static bool
closePanes(QWidget* w)
{
    std::vector<QPointer<TabWidget> > panes;

    getPanesRecursively(w, &panes);
    for (std::vector<QPointer<TabWidget> >::const_iterator it = panes.begin(); it != panes.end(); ++it) {
        if (*it) {
            (*it)->closePane();
        }
    }
    for (std::vector<QPointer<TabWidget> >::const_iterator it = panes.begin(); it != panes.end(); ++it) {
        if ( *it && !(*it)->objectName_mt_safe().isEmpty() ) {
            return false;
        }
    }

    return !panes.empty();
}

FloatingWidget::~FloatingWidget()
{
    if (_embeddedWidget) {
        closePanes(_embeddedWidget);
    }
}

void
FloatingWidget::setWidget(QWidget* w)
{
    QSize widgetSize = w->size();

    assert(w);
    if (_embeddedWidget) {
        return;
    }
    _embeddedWidget = w;
    _scrollArea->setWidget(w);
    w->setVisible(true);
    w->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    QScreen* desktop = QGuiApplication::primaryScreen();
    assert(desktop != nullptr);
    QRect geom = desktop->availableGeometry();

    widgetSize.setWidth( std::min( widgetSize.width(), geom.width() ) );
    widgetSize.setHeight( std::min( widgetSize.height(), geom.height() ) );
    resize(widgetSize);
    show();
}

void
FloatingWidget::removeEmbeddedWidget()
{
    if (!_embeddedWidget) {
        return;
    }
    _scrollArea->takeWidget();
    _embeddedWidget = 0;
    // _embeddedWidget->setVisible(false);
    hide();
}

void
FloatingWidget::moveEvent(QMoveEvent* e)
{
    QWidget::moveEvent(e);
    QPoint p = pos();

    setMtSafePosition( p.x(), p.y() );
}

void
FloatingWidget::resizeEvent(QResizeEvent* e)
{
    QWidget::resizeEvent(e);

    setMtSafeWindowSize( width(), height() );
}

void
FloatingWidget::closeEvent(QCloseEvent* e)
{
    Q_EMIT closed();

    const bool emptiedPanes = closePanes(_embeddedWidget);
    // the last closed pane, or the DockablePanel
    QWidget* closed = _embeddedWidget;
    removeEmbeddedWidget();
    if (emptiedPanes && closed) {
        // Delete the closed panes, as TabWidget::closePane() does for a docked pane (with its splitter): the window
        // only took the pane out, and nothing else deleted it (#2104). A PyTabWidget of it then raises RuntimeError.
        closed->deleteLater();
    }
    _gui->unregisterFloatingWindow(this);
    QWidget::closeEvent(e);
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_FloatingWidget.cpp"
