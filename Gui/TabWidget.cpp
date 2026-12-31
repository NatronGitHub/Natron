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

#include "TabWidget.h"

#include <algorithm> // find
#include <stdexcept>
#include <sstream> // stringstream

CLANG_DIAG_OFF(deprecated)
#include <QThread>
#include <QLayout>
#include <QMenu>
#include <QApplication>
#include <QImage>
#include <QPixmap>
#include <QIcon>
#include <QMimeData>
#include <QDrag>
#include <QStyle>
#include <QDebug>
GCC_DIAG_UNUSED_PRIVATE_FIELD_OFF
// /opt/local/include/QtGui/qmime.h:119:10: warning: private field 'type' is not used [-Wunused-private-field]
#include <QDragEnterEvent>
GCC_DIAG_UNUSED_PRIVATE_FIELD_ON
#include <QDragLeaveEvent>
#include <QPaintEvent>
#include <QScrollArea>
#include <QSplitter>
CLANG_DIAG_ON(deprecated)

#include "Engine/AppManager.h" // pythonSetAttr
#include "Engine/CreateNodeArgs.h"
#include "Engine/Node.h"
#include "Engine/Project.h"
#include "Engine/ScriptObject.h"
#include "Engine/Utils.h" // convertFromPlainText
#include "Engine/ViewerInstance.h"

#include "Gui/ActionShortcuts.h"
#include "Gui/Button.h"
#include "Gui/CurveEditor.h"
#include "Gui/DopeSheetEditor.h"
#include "Gui/FloatingWidget.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/GuiDefines.h"
#include "Gui/GuiMacros.h"
#include "Gui/Histogram.h"
#include "Gui/Menu.h"
#include "Gui/NodeGraph.h"
#include "Gui/PropertiesBinWrapper.h"
#include "Gui/PythonPanels.h"
#include "Gui/RegisteredTabs.h"
#include "Gui/ProgressPanel.h"
#include "Gui/AIChatPanel.h"
#include "Gui/ScriptEditor.h"
#include "Gui/Splitter.h"
#include "Gui/ViewerTab.h"

#define LEFT_HAND_CORNER_BUTTON_TT "Manage the layouts for this pane"

#define TAB_DRAG_WIDGET_PERCENT_FOR_SPLITTING 0.13

NATRON_NAMESPACE_ENTER

class TransparentDropRect
    : public QWidget
{
    TabWidget::DropRectType _type;
    TabWidget* _widget;

public:


    TransparentDropRect(TabWidget* pane,
                        QWidget* parent = 0)
        : QWidget(parent)
        , _type(TabWidget::eDropRectNone)
        , _widget(pane)
    {
        setWindowFlags(Qt::Tool | Qt::FramelessWindowHint);
        setAttribute(Qt::WA_TranslucentBackground);
        setAttribute(Qt::WA_ShowWithoutActivating);
        setStyleSheet( QString::fromUtf8("background:transparent;") );
        setEnabled(false);
        setFocusPolicy(Qt::NoFocus);
        setObjectName( QString::fromUtf8("__tab_widget_transparent_window__") );
    }

    virtual ~TransparentDropRect() {}

    TabWidget::DropRectType getDropType() const
    {
        return _type;
    }

    void setDropType(TabWidget::DropRectType type)
    {
        _type = type;
        if (type != TabWidget::eDropRectNone) {
            update();
        }
    }

    TabWidget* getPane() const
    {
        return _widget;
    }

private:

    virtual bool event(QEvent* e) OVERRIDE FINAL
    {
        QInputEvent* isInput = dynamic_cast<QInputEvent*>(e);

        if (isInput) {
            e->ignore();

            return false;
        } else {
            return QWidget::event(e);
        }
    }

    virtual void paintEvent(QPaintEvent* e) OVERRIDE FINAL
    {
        QRect r;

        switch (_type) {
        case TabWidget::eDropRectAll:
            r = rect();
            break;
        case TabWidget::eDropRectLeftSplit: {
            QRect tmp = rect();
            r = tmp;
            r.setWidth(tmp.width() / 2.);
            break;
        }
        case TabWidget::eDropRectRightSplit: {
            QRect tmp = rect();
            r = QRect( tmp.left() + tmp.width() / 2., tmp.top(), tmp.width() / 2., tmp.height() );
            break;
        }
        case TabWidget::eDropRectTopSplit: {
            QRect tmp = rect();
            r = QRect(tmp.left(), tmp.top(), tmp.width(), tmp.height() / 2.);
            break;
        }
        case TabWidget::eDropRectBottomSplit: {
            QRect tmp = rect();
            r = QRect(tmp.left(), tmp.top() + tmp.height() / 2., tmp.width(), tmp.height() / 2.);
            break;
        }
        case TabWidget::eDropRectNone: {
            QWidget::paintEvent(e);

            return;
        }
        }

        QPainter p(this);
        QPen pen;
        pen.setWidth(2);
        QVector<qreal> pattern;
        pattern << 3 << 3;
        pen.setDashPattern(pattern);
        pen.setBrush( QColor(243, 149, 0, 255) );
        p.setPen(pen);
        r.adjust(1, 1, -2, -2);
        p.drawRect(r);

        QWidget::paintEvent(e);
    }
};

struct TabWidgetPrivate
{
    TabWidget* _publicInterface;
    Gui* gui;
    QVBoxLayout* mainLayout;
    std::vector<std::pair<PanelWidget*, ScriptObject*> > tabs; // the actual tabs
    QWidget* header;
    QHBoxLayout* headerLayout;
    bool modifyingTabBar;
    TabBar* tabBar; // the header containing clickable pages
    Button* leftCornerButton;
    Button* floatButton;
    Button* closeButton;
    PanelWidget* currentWidget;
    bool drawDropRect;
    bool fullScreen;
    bool isAnchor;
    bool tabBarVisible;

    ///Used to draw drop rects
    TransparentDropRect* transparentFloatingWidget;

    ///Protects  currentWidget, fullScreen, isViewerAnchor
    mutable QMutex tabWidgetStateMutex;

    TabWidgetPrivate(TabWidget* publicInterface,
                     Gui* gui)
        : _publicInterface(publicInterface)
        , gui(gui)
        , mainLayout(0)
        , tabs()
        , header(0)
        , headerLayout(0)
        , modifyingTabBar(false)
        , tabBar(0)
        , leftCornerButton(0)
        , floatButton(0)
        , closeButton(0)
        , currentWidget(0)
        , drawDropRect(false)
        , fullScreen(false)
        , isAnchor(false)
        , tabBarVisible(true)
        , transparentFloatingWidget(0)
        , tabWidgetStateMutex()
    {
    }

    void declareTabToPython(PanelWidget* widget, const std::string& tabName);
    void removeTabToPython(PanelWidget* widget, const std::string& tabName);
};

TabWidget::TabWidget(Gui* gui,
                     QWidget* parent)
    : QFrame(parent)
    , _imp( new TabWidgetPrivate(this, gui) )
{
    setMouseTracking(true);
    setFrameShape(QFrame::NoFrame);

    _imp->transparentFloatingWidget = new TransparentDropRect(this, 0);

    _imp->mainLayout = new QVBoxLayout(this);
    _imp->mainLayout->setContentsMargins(0, 5, 0, 0);
    _imp->mainLayout->setSpacing(0);

    _imp->header = new TabWidgetHeader(this);
    QObject::connect( _imp->header, SIGNAL(mouseLeftTabBar()), this, SLOT(onTabBarMouseLeft()) );
    _imp->headerLayout = new QHBoxLayout(_imp->header);
    _imp->headerLayout->setContentsMargins(0, 0, 0, 0);
    _imp->headerLayout->setSpacing(0);
    _imp->header->setLayout(_imp->headerLayout);


    QPixmap pixC, pixM, pixL;
    appPTR->getIcon(NATRON_PIXMAP_CLOSE_WIDGET, &pixC);
    appPTR->getIcon(NATRON_PIXMAP_MAXIMIZE_WIDGET, &pixM);
    appPTR->getIcon(NATRON_PIXMAP_TAB_WIDGET_LAYOUT_BUTTON, &pixL);

    const QSize smallButtonSize( TO_DPIX(NATRON_SMALL_BUTTON_SIZE), TO_DPIY(NATRON_SMALL_BUTTON_SIZE) );
    const QSize smallButtonIconSize( TO_DPIX(NATRON_SMALL_BUTTON_ICON_SIZE), TO_DPIY(NATRON_SMALL_BUTTON_ICON_SIZE) );

    _imp->leftCornerButton = new Button(QIcon(pixL), QString(), _imp->header);
    _imp->leftCornerButton->setFixedSize(smallButtonSize);
    _imp->leftCornerButton->setIconSize(smallButtonIconSize);
    _imp->leftCornerButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr(LEFT_HAND_CORNER_BUTTON_TT), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _imp->leftCornerButton->setFocusPolicy(Qt::NoFocus);
    _imp->headerLayout->addWidget(_imp->leftCornerButton);
    _imp->headerLayout->addSpacing(10);

    _imp->tabBar = new TabBar(this, _imp->header);
    _imp->tabBar->setShape(QTabBar::RoundedNorth);
    _imp->tabBar->setDrawBase(false);
    QObject::connect( _imp->tabBar, SIGNAL(currentChanged(int)), this, SLOT(makeCurrentTab(int)) );
    QObject::connect( _imp->tabBar, SIGNAL(mouseLeftTabBar()), this, SLOT(onTabBarMouseLeft()) );
    _imp->headerLayout->addWidget(_imp->tabBar);
    _imp->headerLayout->addStretch();
    _imp->floatButton = new Button(QIcon(pixM), QString(), _imp->header);
    _imp->floatButton->setFixedSize(smallButtonSize);
    _imp->floatButton->setIconSize(smallButtonIconSize);
    _imp->floatButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Float pane"), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _imp->floatButton->setEnabled(true);
    _imp->floatButton->setFocusPolicy(Qt::NoFocus);
    QObject::connect( _imp->floatButton, SIGNAL(clicked()), this, SLOT(floatCurrentWidget()) );
    _imp->headerLayout->addWidget(_imp->floatButton);

    _imp->closeButton = new Button(QIcon(pixC), QString(), _imp->header);
    _imp->closeButton->setFixedSize(smallButtonSize);
    _imp->closeButton->setIconSize(smallButtonIconSize);
    _imp->closeButton->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("Close pane"), NATRON_NAMESPACE::WhiteSpaceNormal) );
    _imp->closeButton->setFocusPolicy(Qt::NoFocus);
    QObject::connect( _imp->closeButton, SIGNAL(clicked()), this, SLOT(closePane()) );
    _imp->headerLayout->addWidget(_imp->closeButton);


    /*adding menu to the left corner button*/
    _imp->leftCornerButton->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect( _imp->leftCornerButton, SIGNAL(clicked()), this, SLOT(createMenu()) );


    _imp->mainLayout->addWidget(_imp->header);
    _imp->mainLayout->addStretch();
}

TabWidget::~TabWidget()
{
    delete _imp->transparentFloatingWidget;
}

Gui*
TabWidget::getGui() const
{
    return _imp->gui;
}

int
TabWidget::count() const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    return _imp->tabs.size();
}

PanelWidget*
TabWidget::tabAt(int index) const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    if ( (index < 0) || ( index >= (int)_imp->tabs.size() ) ) {
        return 0;
    }

    return _imp->tabs[index].first;
}

void
TabWidget::tabAt(int index,
                 PanelWidget** w,
                 ScriptObject** obj) const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    if ( (index < 0) || ( index >= (int)_imp->tabs.size() ) ) {
        *w = 0;
        *obj = 0;

        return;
    }
    *w = _imp->tabs[index].first;
    *obj = _imp->tabs[index].second;
}

void
TabWidget::notifyGuiAboutRemoval()
{
    _imp->gui->unregisterPane(this);
}

void
TabWidget::setClosable(bool closable)
{
    _imp->closeButton->setEnabled(closable);
    _imp->floatButton->setEnabled(closable);
}

void
TabWidget::createMenu()
{
    MenuWithToolTips menu(_imp->gui);
    //QFont f(appFont,appFontSize);
    //menu.setFont(f) ;
    QPixmap pixV, pixM, pixH, pixC, pixA;
    // made at their size scaled to the screen: the menu's icon size grows with the DPI, and QIcon never enlarges a
    // smaller pixmap (#770)
    const int iconSize = TO_DPIX(NATRON_MEDIUM_BUTTON_ICON_SIZE);

    appPTR->getIcon(NATRON_PIXMAP_TAB_WIDGET_SPLIT_VERTICALLY, iconSize, &pixV);
    appPTR->getIcon(NATRON_PIXMAP_TAB_WIDGET_SPLIT_HORIZONTALLY, iconSize, &pixH);
    appPTR->getIcon(NATRON_PIXMAP_MAXIMIZE_WIDGET, iconSize, &pixM);
    appPTR->getIcon(NATRON_PIXMAP_CLOSE_WIDGET, iconSize, &pixC);
    appPTR->getIcon(NATRON_PIXMAP_TAB_WIDGET_LAYOUT_BUTTON_ANCHOR, iconSize, &pixA);
    QAction* splitVerticallyAction = new QAction(QIcon(pixV), tr("Split vertical"), &menu);
    QObject::connect( splitVerticallyAction, SIGNAL(triggered()), this, SLOT(onSplitVertically()) );
    menu.addAction(splitVerticallyAction);
    QAction* splitHorizontallyAction = new QAction(QIcon(pixH), tr("Split horizontal"), &menu);
    QObject::connect( splitHorizontallyAction, SIGNAL(triggered()), this, SLOT(onSplitHorizontally()) );
    menu.addAction(splitHorizontallyAction);
    menu.addSeparator();
    QAction* floatAction = new QAction(QIcon(pixM), tr("Float pane"), &menu);
    QObject::connect( floatAction, SIGNAL(triggered()), this, SLOT(floatCurrentWidget()) );
    menu.addAction(floatAction);


    if ( (_imp->tabBar->count() == 0) ) {
        floatAction->setEnabled(false);
    }

    QAction* closeAction = new QAction(QIcon(pixC), tr("Close pane"), &menu);
    closeAction->setEnabled( _imp->closeButton->isEnabled() );
    QObject::connect( closeAction, SIGNAL(triggered()), this, SLOT(closePane()) );
    menu.addAction(closeAction);

    QAction* hideToolbar;
    if ( _imp->gui->isLeftToolBarDisplayedOnMouseHoverOnly() ) {
        hideToolbar = new QAction(tr("Show left toolbar"), &menu);
    } else {
        hideToolbar = new QAction(tr("Hide left toolbar"), &menu);
    }
    QObject::connect( hideToolbar, SIGNAL(triggered()), this, SLOT(onHideLeftToolBarActionTriggered()) );
    menu.addAction(hideToolbar);

    QAction* hideTabbar;
    if (_imp->tabBarVisible) {
        hideTabbar = new QAction(tr("Hide tabs header"), &menu);
    } else {
        hideTabbar = new QAction(tr("Show tabs header"), &menu);
    }
    QObject::connect( hideTabbar, SIGNAL(triggered()), this, SLOT(onShowHideTabBarActionTriggered()) );
    menu.addAction(hideTabbar);
    menu.addSeparator();
    menu.addAction( tr("New viewer"), this, SLOT(addNewViewer()) );
    menu.addAction( tr("New histogram"), this, SLOT(newHistogramHere()) );
    menu.addAction( tr("Node graph here"), this, SLOT(moveNodeGraphHere()) );
    menu.addAction( tr("Curve Editor here"), this, SLOT(moveCurveEditorHere()) );
    menu.addAction( tr("Dope Sheet Editor here"), this, SLOT(moveDopeSheetEditorHere()) );
    menu.addAction( tr("Properties bin here"), this, SLOT(movePropertiesBinHere()) );
    menu.addAction( tr("Script editor here"), this, SLOT(moveScriptEditorHere()) );
    menu.addAction( tr("Progress Panel here"), this, SLOT(moveProgressPanelHere()) );
    menu.addAction( tr("AI Assistant here"), this, SLOT(moveAIChatPanelHere()) );


    std::map<NATRON_PYTHON_NAMESPACE::PyPanel*, std::string> userPanels = _imp->gui->getPythonPanels();
    if ( !userPanels.empty() ) {
        Menu* userPanelsMenu = new Menu(tr("User panels"), &menu);
        //userPanelsMenu->setFont(f);
        menu.addAction( userPanelsMenu->menuAction() );


        for (std::map<NATRON_PYTHON_NAMESPACE::PyPanel*, std::string>::iterator it = userPanels.begin(); it != userPanels.end(); ++it) {
            QAction* pAction = new QAction(tr("%1 here").arg( it->first->getPanelLabel() ), userPanelsMenu);
            QObject::connect( pAction, SIGNAL(triggered()), this, SLOT(onUserPanelActionTriggered()) );
            pAction->setData( QString::fromUtf8( it->first->getScriptName().c_str() ) );
            userPanelsMenu->addAction(pAction);
        }
    }
    menu.addSeparator();

    QAction* isAnchorAction = new QAction(QIcon(pixA), tr("Set this as anchor"), &menu);
    isAnchorAction->setToolTip( NATRON_NAMESPACE::convertFromPlainText(tr("The anchor pane is where viewers will be created by default."), NATRON_NAMESPACE::WhiteSpaceNormal) );
    isAnchorAction->setCheckable(true);
    bool isVA = isAnchor();
    isAnchorAction->setChecked(isVA);
    isAnchorAction->setEnabled(!isVA);
    QObject::connect( isAnchorAction, SIGNAL(triggered()), this, SLOT(onSetAsAnchorActionTriggered()) );
    menu.addAction(isAnchorAction);

    menu.exec( _imp->leftCornerButton->mapToGlobal( QPoint(0, 0) ) );
} // TabWidget::createMenu

void
TabWidget::onUserPanelActionTriggered()
{
    QAction* s = qobject_cast<QAction*>( sender() );

    if (!s) {
        return;
    }

    const RegisteredTabs& tabs = _imp->gui->getRegisteredTabs();
    RegisteredTabs::const_iterator found = tabs.find( s->data().toString().toStdString() );
    if ( found != tabs.end() ) {
        moveTab(found->second.first, found->second.second, this);
    }
}

void
TabWidget::onHideLeftToolBarActionTriggered()
{
    _imp->gui->setLeftToolBarDisplayedOnMouseHoverOnly( !_imp->gui->isLeftToolBarDisplayedOnMouseHoverOnly() );
}

void
TabWidget::moveToNextTab()
{
    int nextTab = -1;
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);

        for (U32 i = 0; i < _imp->tabs.size(); ++i) {
            if (_imp->tabs[i].first == _imp->currentWidget) {
                if (i == _imp->tabs.size() - 1) {
                    nextTab = 0;
                } else {
                    nextTab = i + 1;
                }
            }
        }
    }

    if (nextTab != -1) {
        makeCurrentTab(nextTab);
    }
}

void
TabWidget::moveToPreviousTab()
{
    int prevTab = -1;
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);

        for (U32 i = 0; i < _imp->tabs.size(); ++i) {
            if (_imp->tabs[i].first == _imp->currentWidget) {
                if (i == 0) {
                    prevTab = _imp->tabs.size() - 1;
                } else {
                    prevTab = i - 1;
                }
            }
        }
    }

    if (prevTab != -1) {
        makeCurrentTab(prevTab);
    }
}

// Closes the floating window of this pane, once its last tab is gone: when none of the panes of the window has a tab
// left, so that a split window keeps its other panes and their tabs.
void
TabWidget::tryCloseFloatingPane()
{
    // queued: the Gui may be closing (discardGuiPointer())
    if (!_imp->gui) {
        return;
    }
    // only an open pane: not one being closed (FloatingWidget::closeEvent() closes its panes), nor one that
    // Gui::wipeLayout() took out of the layout
    const std::list<TabWidget*> panes = _imp->gui->getPanes_mt_safe();

    if ( std::find(panes.begin(), panes.end(), this) == panes.end() ) {
        return;
    }
    FloatingWidget* fw = 0;
    for (QWidget* parent = parentWidget(); parent && !fw; parent = parent->parentWidget()) {
        fw = dynamic_cast<FloatingWidget*>(parent);
    }
    if (!fw) {
        return;
    }
    for (std::list<TabWidget*>::const_iterator it = panes.begin(); it != panes.end(); ++it) {
        if ( ( (*it)->count() > 0 ) && fw->isAncestorOf(*it) ) {
            return;
        }
    }
    fw->close();
}

static void
getOtherSplitWidget(Splitter* parentSplitter,
                    QWidget* thisWidget,
                    QWidget* & other)
{
    for (int i = 0; i < parentSplitter->count(); ++i) {
        QWidget* w = parentSplitter->widget(i);
        if (w == thisWidget) {
            continue;
        }
        other = w;
        break;
    }
}

/**
 * @brief Deletes container and move the other split (the one that is not this) to the parent of container.
 * If the parent container is a splitter then we will insert it instead of the container.
 * Otherwise if the parent is a floating window we will insert it as embedded widget of the window.
 **/
void
TabWidget::closeSplitterAndMoveOtherSplitToParent(Splitter* container)
{
    QWidget* otherSplit = 0;

    /*identifying the other split*/
    getOtherSplitWidget(container, this, otherSplit);

    Splitter* parentSplitter = dynamic_cast<Splitter*>( container->parentWidget() );
    QWidget* parent = container->parentWidget();
    FloatingWidget* parentWindow = 0;
    while (parent) {
        parentWindow = dynamic_cast<FloatingWidget*>(parent);
        if (parentWindow) {
            break;
        }
        parent = parent->parentWidget();
    }

    assert(parentSplitter || parentWindow);

    if (parentSplitter) {
        QList<int> mainContainerSizes = parentSplitter->sizes();

        /*Removing the splitter container from its parent*/
        int containerIndexInParentSplitter = parentSplitter->indexOf(container);
        parentSplitter->removeChild_mt_safe(container);

        /*moving the other split to the mainContainer*/
        if (otherSplit) {
            parentSplitter->insertChild_mt_safe(containerIndexInParentSplitter, otherSplit);
            otherSplit->setVisible(true);
        }

        /*restore the main container sizes*/
        parentSplitter->setSizes_mt_safe(mainContainerSizes);
    } else {
        if (otherSplit) {
            assert(parentWindow);
            parentWindow->removeEmbeddedWidget();
            parentWindow->setWidget(otherSplit);
        }
    }

    /*Remove the container from everywhere*/
    _imp->gui->unregisterSplitter(container);
    // container->setParent(NULL);
    container->deleteLater();
}

void
TabWidget::closePane()
{
    if (!_imp->gui) {
        return;
    }
    restoreIfMaximized();

    QWidget* parent = parentWidget();
    while (parent) {
        FloatingWidget* isFloating = dynamic_cast<FloatingWidget*>(parent);
        if ( isFloating && (isFloating->getEmbeddedWidget() == this) ) {
            isFloating->close();
            break;
        }
        parent = parent->parentWidget();
    }


    /*Removing it from the _panes vector*/

    _imp->gui->unregisterPane(this);


    ///This is the TabWidget to which we will move all our splits.
    TabWidget* tabToTransferTo = 0;

    ///Move living tabs to the viewer anchor TabWidget, this is better than destroying them.
    const std::list<TabWidget*> & panes = _imp->gui->getPanes();
    for (std::list<TabWidget*>::const_iterator it = panes.begin(); it != panes.end(); ++it) {
        if ( (*it != this) && (*it)->isAnchor() ) {
            tabToTransferTo = *it;
            break;
        }
    }


    if (tabToTransferTo) {
        ///move this tab's splits
        while (count() > 0) {
            PanelWidget* w;
            ScriptObject* o;
            tabAt(0, &w, &o);
            if (w && o) {
                moveTab(w, o, tabToTransferTo);
            }
        }
    } else {
        while (count() > 0) {
            PanelWidget* w = tabAt(0);
            if (w) {
                removeTab( w, true );
            }
        }
    }

    ///Hide this
    setVisible(false);

    Splitter* container = dynamic_cast<Splitter*>( parentWidget() );
    if (container) {
        closeSplitterAndMoveOtherSplitToParent(container);
    }

    // Give up the name and remove the app.<name> variable: a closed pane stays alive until its deferred
    // deletion (with its splitter, or by FloatingWidget::closeEvent()), and Gui::getAvailablePaneName()
    // gives the name to the next pane. Last: moving the tabs above needs the name.
    setObjectName_mt_safe( QString() );
} // closePane

void
TabWidget::floatPane(QPoint* position)
{
    QWidget* parent = parentWidget();

    while (parent) {
        FloatingWidget* isParentFloating = dynamic_cast<FloatingWidget*>(parent);
        if (isParentFloating) {
            return;
        }
        parent = parent->parentWidget();
    }

    restoreIfMaximized();

    FloatingWidget* floatingW = new FloatingWidget(_imp->gui, _imp->gui);
    Splitter* parentSplitter = dynamic_cast<Splitter*>( parentWidget() );
    //setParent(0);
    if (parentSplitter) {
        closeSplitterAndMoveOtherSplitToParent(parentSplitter);
    }


    floatingW->setWidget(this);

    if (position) {
        floatingW->move(*position);
    }
    _imp->gui->registerFloatingWindow(floatingW);
    _imp->gui->checkNumberOfNonFloatingPanes();
}

void
TabWidget::addNewViewer()
{
    _imp->gui->setNextViewerAnchor(this);

    NodeGraph* lastFocusedGraph = _imp->gui->getLastSelectedGraph();
    NodeGraph* graph = lastFocusedGraph ? lastFocusedGraph : _imp->gui->getNodeGraph();
    assert(graph);
    if (!graph) {
        throw std::logic_error("");
    }
    CreateNodeArgs args(PLUGINID_NATRON_VIEWER, graph->getGroup() );
    _imp->gui->getApp()->createNode(args);
}

void
TabWidget::moveNodeGraphHere()
{
    NodeGraph* graph = _imp->gui->getNodeGraph();

    moveTab(graph, graph, this);
}

void
TabWidget::moveCurveEditorHere()
{
    CurveEditor* editor = _imp->gui->getCurveEditor();

    moveTab(editor, editor, this);
}

void
TabWidget::moveDopeSheetEditorHere()
{
    DopeSheetEditor *editor = _imp->gui->getDopeSheetEditor();

    moveTab(editor, editor, this);
}

void
TabWidget::newHistogramHere()
{
    Histogram* h = _imp->gui->addNewHistogram();

    appendTab(h, h);

    _imp->gui->getApp()->triggerAutoSave();
}

/*Get the header name of the tab at index "index".*/
QString
TabWidget::getTabLabel(int index) const
{
    QMutexLocker k(&_imp->tabWidgetStateMutex);

    if ( (index < 0) || ( index >= _imp->tabBar->count() ) ) {
        return QString();
    }

    return QString::fromUtf8( _imp->tabs[index].second->getLabel().c_str() );
}

QString
TabWidget::getTabLabel(PanelWidget* tab) const
{
    QMutexLocker k(&_imp->tabWidgetStateMutex);

    for (U32 i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].first == tab) {
            return QString::fromUtf8( _imp->tabs[i].second->getLabel().c_str() );
        }
    }

    return QString();
}

void
TabWidget::setTabLabel(PanelWidget* tab,
                       const QString & name)
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    for (U32 i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].first == tab) {
            _imp->tabBar->setTabText(i, name);
        }
    }
}

void
TabWidget::floatCurrentWidget()
{
    if ( _imp->tabs.empty() ) {
        return;
    }
    if ( !_imp->closeButton->isEnabled() ) {
        ///Make a new tab widget and float it instead
        TabWidget* newPane = new TabWidget(_imp->gui, _imp->gui);
        _imp->gui->registerPane(newPane);
        newPane->setObjectName_mt_safe( _imp->gui->getAvailablePaneName() );

        PanelWidget* w;
        ScriptObject* o;
        currentWidget(&w, &o);
        if (w && o) {
            moveTab(w, o, newPane);
        }
        newPane->floatPane();
    } else {
        ///Float this tab
        floatPane();
    }
}

void
TabWidget::closeCurrentWidget()
{
    PanelWidget* w = currentWidget();

    if (!w) {
        return;
    }
    removeTab(w, true);
}

void
TabWidget::closeTab(int index)
{
    PanelWidget *w = tabAt(index);

    if (!w) {
        return;
    }
    removeTab(w, true);

    _imp->gui->getApp()->triggerAutoSave();
}

void
TabWidget::movePropertiesBinHere()
{
    moveTab(_imp->gui->getPropertiesBin(), _imp->gui->getPropertiesBin(), this);
}

void
TabWidget::moveScriptEditorHere()
{
    moveTab(_imp->gui->getScriptEditor(), _imp->gui->getScriptEditor(), this);
}

void
TabWidget::moveAIChatPanelHere()
{
    moveTab(_imp->gui->getAIChatPanel(), _imp->gui->getAIChatPanel(), this);
}

void
TabWidget::moveProgressPanelHere()
{
    moveTab(_imp->gui->getProgressPanel(), _imp->gui->getProgressPanel(), this);
}

TabWidget*
TabWidget::splitInternal(bool autoSave,
                         Qt::Orientation orientation,
                         bool newPaneFirst)
{
    QWidget* parent = parentWidget();
    FloatingWidget* parentIsFloating = 0;

    while (parent) {
        parentIsFloating = dynamic_cast<FloatingWidget*>(parent);
        if (parentIsFloating) {
            break;
        }
        parent = parent->parentWidget();
    }

    Splitter* parentIsSplitter = dynamic_cast<Splitter*>( parentWidget() );

    assert(parentIsSplitter || parentIsFloating);

    // The two panes share the size of this one, and the new splitter is resized to it before it is shown:
    // QWidget::setVisible() gives a widget that was never resized, in a parent without a layout (a QSplitter),
    // its size hint, 10000x10000 with the Curve Editor in it (#2591).
    const QSize paneSize = size();

    /*We need to know the position in the container layout of the old tab widget*/
    int oldIndexInParentSplitter = -1;
    QList<int> oldSizeInParentSplitter;
    if (parentIsSplitter) {
        oldIndexInParentSplitter = parentIsSplitter->indexOf(this);
        oldSizeInParentSplitter = parentIsSplitter->sizes();
    } else {
        assert(parentIsFloating);
        parentIsFloating->removeEmbeddedWidget();
    }

    Splitter* newSplitter = new Splitter;
    newSplitter->setContentsMargins(0, 0, 0, 0);
    newSplitter->setOrientation(orientation);
    _imp->gui->registerSplitter(newSplitter);

    /*Add this to the new splitter*/
    newSplitter->addWidget_mt_safe(this);

    /*Adding now a new TabWidget*/
    TabWidget* newTab = new TabWidget(_imp->gui, newSplitter);
    _imp->gui->registerPane(newTab);
    newTab->setObjectName_mt_safe( _imp->gui->getAvailablePaneName() );
    newSplitter->insertChild_mt_safe(newPaneFirst ? 0 : -1, newTab);

    /*Resize the whole thing so each split gets the same size*/
    QSize splitterSize;
    if (parentIsSplitter) {
        splitterSize = paneSize;
    } else {
        splitterSize = parentIsFloating->size();
    }

    QList<int> sizes;
    if (orientation == Qt::Vertical) {
        sizes << splitterSize.height() / 2;
        sizes << splitterSize.height() / 2;
    } else if (orientation == Qt::Horizontal) {
        sizes << splitterSize.width() / 2;
        sizes << splitterSize.width() / 2;
    } else {
        assert(false);
    }
    newSplitter->resize(splitterSize);
    newSplitter->setSizes_mt_safe(sizes);

    if (parentIsSplitter) {
        /*Inserting back the new splitter at the original index*/
        parentIsSplitter->insertChild_mt_safe(oldIndexInParentSplitter, newSplitter);

        /*restore the container original sizes*/
        parentIsSplitter->setSizes_mt_safe(oldSizeInParentSplitter);
    } else {
        assert(parentIsFloating);
        parentIsFloating->setWidget(newSplitter);
        parentIsFloating->resize(splitterSize);
    }


    if (!_imp->gui->getApp()->getProject()->isLoadingProject() && autoSave) {
        _imp->gui->getApp()->triggerAutoSave();
    }

    return newTab;
} // splitInternal

TabWidget*
TabWidget::splitHorizontally(bool autoSave)
{
    return splitInternal(autoSave, Qt::Horizontal);
}

TabWidget*
TabWidget::splitVertically(bool autoSave)
{
    return splitInternal(autoSave, Qt::Vertical);
}

TabWidget*
TabWidget::paneForDrop(DropRectType type)
{
    switch (type) {
    case eDropRectLeftSplit:

        return splitInternal(true, Qt::Horizontal, true);
    case eDropRectRightSplit:

        return splitInternal(true, Qt::Horizontal);
    case eDropRectTopSplit:

        return splitInternal(true, Qt::Vertical, true);
    case eDropRectBottomSplit:

        return splitInternal(true, Qt::Vertical);
    case eDropRectAll:
    case eDropRectNone:
    default:

        return this;
    }
}

bool
TabWidget::appendTab(PanelWidget* widget,
                     ScriptObject* object)
{
    return appendTab(QIcon(), widget, object);
}

bool
TabWidget::appendTab(const QIcon & icon,
                     PanelWidget* widget,
                     ScriptObject* object)
{
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);

        ///If we do not know the tab ignore it
        std::string name = object->getScriptName();
        std::string label = object->getLabel();
        if ( name.empty() || label.empty() ) {
            return false;
        }

        /*registering this tab for drag&drop*/
        _imp->gui->registerTab(widget, object);

        _imp->tabs.push_back( std::make_pair(widget, object) );
        //widget->setParent(this);
        _imp->modifyingTabBar = true;
        _imp->tabBar->addTab( icon, QString::fromUtf8( label.c_str() ) );
        _imp->tabBar->updateGeometry(); //< necessary
        _imp->modifyingTabBar = false;
        if (_imp->tabs.size() == 1) {
            for (int i = 0; i < _imp->mainLayout->count(); ++i) {
                QSpacerItem* item = dynamic_cast<QSpacerItem*>( _imp->mainLayout->itemAt(i) );
                if (item) {
                    _imp->mainLayout->removeItem(item);
                }
            }
        }
//        if (!widget->isVisible()) {
//            widget->setVisible(true);
//        }
        _imp->floatButton->setEnabled(true);
    }
    _imp->declareTabToPython( widget, object->getScriptName() );
    makeCurrentTab(_imp->tabs.size() - 1);

    return true;
}

void
TabWidget::insertTab(int index,
                     const QIcon & icon,
                     PanelWidget* widget,
                     ScriptObject* object)
{
    QString title = QString::fromUtf8( object->getLabel().c_str() );
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    if ( (U32)index < _imp->tabs.size() ) {
        /*registering this tab for drag&drop*/
        _imp->gui->registerTab(widget, object);

        _imp->tabs.insert( _imp->tabs.begin() + index, std::make_pair(widget, object) );
        _imp->modifyingTabBar = true;
        _imp->tabBar->insertTab(index, icon, title);
        _imp->tabBar->updateGeometry(); //< necessary
        _imp->modifyingTabBar = false;

        // not the current tab: a hidden child of this pane, which makeCurrentTab() shows in its layout when the tab
        // is selected (shown here, it was a stray widget over its parent)
        QWidget* w = widget->getWidget();
        w->setParent(this);
        w->setVisible(false);

        l.unlock();
        _imp->declareTabToPython( widget, object->getScriptName() );
    } else {
        l.unlock();
        appendTab(widget, object);
    }
    _imp->floatButton->setEnabled(true);
}

void
TabWidget::insertTab(int index,
                     PanelWidget* widget,
                     ScriptObject* object)
{
    insertTab(index, QIcon(), widget, object);
}

void
TabWidget::removeTab(int index,
                     bool userAction)
{
    PanelWidget* tab;
    ScriptObject* obj;

    tabAt(index, &tab, &obj);
    if (!tab || !obj) {
        return;
    }

    ViewerTab* isViewer = dynamic_cast<ViewerTab*>(tab);
    Histogram* isHisto = dynamic_cast<Histogram*>(tab);
    NodeGraph* isGraph = dynamic_cast<NodeGraph*>(tab);
    Natron::Python::PyPanel* isPyPanel = dynamic_cast<Natron::Python::PyPanel*>(tab);
    int newIndex = -1;
    if (isGraph) {
        /*
           If the tab is a group pane, try to find the parent group pane in this pane and set it active
         */
        NodeCollectionPtr collect = isGraph->getGroup();
        assert(collect);
        NodeGroup* isGroup = dynamic_cast<NodeGroup*>( collect.get() );
        if (isGroup) {
            collect = isGroup->getNode()->getGroup();
            if (collect) {
                NodeGraph* parentGraph = 0;
                isGroup  = dynamic_cast<NodeGroup*>( collect.get() );
                if (isGroup) {
                    parentGraph = dynamic_cast<NodeGraph*>( isGroup->getNodeGraph() );
                } else {
                    parentGraph = getGui()->getNodeGraph();
                }
                assert(parentGraph);
                for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
                    if (_imp->tabs[i].first == parentGraph) {
                        newIndex = i;
                        break;
                    }
                }
            }
        }
    }

    QWidget* w = tab->getWidget();

    if ( _imp->tabBar->hasClickFocus() && (_imp->currentWidget == tab) ) {
        tab->removeClickFocus();
    }

    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);

        // Another tab than the current one (e.g. the graph of a deleted group, shown in the pane of the node graph):
        // the pane keeps showing its current tab, which the user works in. Making another tab current would show it,
        // and, under the pointer, make its undo stack the active one (PanelWidget::enterEventBase()).
        const bool keepCurrent = _imp->currentWidget && (_imp->currentWidget != tab);
        _imp->tabs.erase(_imp->tabs.begin() + index);
        _imp->modifyingTabBar = true;
        _imp->tabBar->removeTab(index);
        _imp->modifyingTabBar = false;
        if (keepCurrent) {
            // the tab bar shows the same tab, at its new index
            for (std::size_t i = 0; i < _imp->tabs.size(); ++i) {
                if (_imp->tabs[i].first == _imp->currentWidget) {
                    _imp->modifyingTabBar = true;
                    _imp->tabBar->setCurrentIndex( static_cast<int>(i) );
                    _imp->modifyingTabBar = false;
                    break;
                }
            }
        } else if (_imp->tabs.size() > 0) {
            l.unlock();
            int i;
            if (newIndex == -1) {
                i = (index - 1 >= 0) ? index - 1 : 0;
            } else {
                i = newIndex;
            }
            makeCurrentTab(i);
            l.relock();
        } else {
            _imp->currentWidget = 0;
            _imp->mainLayout->addStretch();
            if ( _imp->gui && !_imp->gui->isDraggingPanel() ) {
                if ( isFloatingWindowChild() ) {
                    // queued: moveTab() removes the tab before it adds it to its new pane, which may be in this window
                    QMetaObject::invokeMethod(this, "tryCloseFloatingPane", Qt::QueuedConnection);
                }
            }
        }
        //tab->setParent(_imp->gui);
    }

    if (isPyPanel) {
        // A removed Python panel lives on while Python holds a reference to it: hide it and make it a
        // child of the Gui, as the other tabs below, so that ~Gui() deletes it with the panels in no
        // pane, before the Gui data that ~PyPanel() updates. Left a child of this pane, it would be
        // deleted with the pane, after that data, and Natron would hang at exit.
        w->setVisible(false);
        if (_imp->gui) {
            w->setParent(_imp->gui);
        }
    }

    // Note: The tab may get destroyed inside this call if the python variable on the app
    // object that removeTabToPython() deletes is the only reference to the tab and the
    // tab is a PyPanel created by Python code.
    _imp->removeTabToPython( tab, obj->getScriptName() );

    if (isPyPanel) {
        // At this point tab might have been destroyed if it was a PyPanel
        // and no other python code has a reference to it.
        // tab, w, and obj are all likely invalid now so just return.
        return;
    }

    if (userAction) {
        if (isViewer && _imp->gui) {
            /*special care is taken if this is a viewer: we also
               need to delete the viewer node.*/
            _imp->gui->removeViewerTab(isViewer, false, false);
        } else if (isHisto && _imp->gui) {
            _imp->gui->removeHistogram(isHisto);

            //Return because at this point isHisto is invalid
            return;
        } else {
            ///Do not delete unique widgets such as the properties bin, node graph or curve editor
            w->setVisible(false);
        }
    } else {
        w->setVisible(false);
    }
    if ( isGraph && _imp->gui && (_imp->gui->getLastSelectedGraph() == isGraph) ) {
        _imp->gui->setLastSelectedGraph(0);
    }
    w->setParent(_imp->gui);

} // TabWidget::removeTab

void
TabWidget::removeTab(PanelWidget* widget,
                     bool userAction)
{
    int index = -1;

    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);
        for (U32 i = 0; i < _imp->tabs.size(); ++i) {
            if (_imp->tabs[i].first == widget) {
                index = i;
                break;
            }
        }
    }

    if (index != -1) {
        removeTab(index, userAction);
    }
}

void
TabWidget::setCurrentWidget(PanelWidget* w)
{
    int index = -1;
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);
        for (U32 i = 0; i < _imp->tabs.size(); ++i) {
            if (_imp->tabs[i].first == w) {
                index = i;
                break;
            }
        }
    }

    if (index != -1) {
        makeCurrentTab(index);
    }
}

void
TabWidget::makeCurrentTab(int index)
{
    if (_imp->modifyingTabBar) {
        return;
    }
    PanelWidget* tab = tabAt(index);
    if (!tab) {
        return;
    }
    QWidget* tabW = tab->getWidget();
    PanelWidget* curWidget;
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);
        curWidget = _imp->currentWidget;
    }
    bool hadFocus = false;
    if ( curWidget && _imp->tabBar->hasClickFocus() ) {
        hadFocus = true;
        curWidget->removeClickFocus();
    }
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);

        /*Remove previous widget if any*/

        if (_imp->currentWidget) {
            QWidget* w = _imp->currentWidget->getWidget();
            QObject::disconnect( w, SIGNAL(destroyed()), this, SLOT(onCurrentTabDeleted()) );
            w->setVisible(false);
            _imp->mainLayout->removeWidget(w);
        }
        _imp->currentWidget = tab;
        curWidget = _imp->currentWidget;
    }

    _imp->mainLayout->addWidget(tabW);
    QObject::connect( tabW, SIGNAL(destroyed()), this, SLOT(onCurrentTabDeleted()) );
    if ( !tabW->isVisible() ) {
        tabW->setVisible(true);
    }
    //tab->setParent(this);
    _imp->modifyingTabBar = true;
    _imp->tabBar->setCurrentIndex(index);
    _imp->modifyingTabBar = false;

    if (hadFocus) {
        curWidget->takeClickFocus();
    }
    tab->onPanelMadeCurrent();
} // TabWidget::makeCurrentTab

void
TabWidget::onCurrentTabDeleted()
{
    QObject* s = sender();
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    if ( !_imp->currentWidget || ( s != _imp->currentWidget->getWidget() ) ) {
        return;
    }
    _imp->currentWidget = 0;
    if (!_imp->gui) {
        // The Gui is closing (discardGuiPointer()), and ~Gui() deletes its viewers while they are
        // still in their pane, without removeTab(): other entries of tabs may be deleted already, and
        // the pane is deleted next. Do not look at them, nor show another tab (#1554).
        return;
    }
    for (U32 i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].first->getWidget() == s) {
            _imp->tabs.erase(_imp->tabs.begin() + i);
            _imp->modifyingTabBar = true;
            _imp->tabBar->removeTab(i);
            _imp->modifyingTabBar = false;
            if (_imp->tabs.size() > 0) {
                l.unlock();
                makeCurrentTab(0);
                l.relock();
            } else {
                _imp->currentWidget = 0;
                _imp->mainLayout->addStretch();
                if ( !_imp->gui->isDraggingPanel() ) {
                    if ( isFloatingWindowChild() ) {
                        // queued: moveTab() removes the tab before it adds it to its new pane, which may be in this window
                        QMetaObject::invokeMethod(this, "tryCloseFloatingPane", Qt::QueuedConnection);
                    }
                }
            }
            break;
        }
    }
}

void
TabWidget::paintEvent(QPaintEvent* e)
{
    QFrame::paintEvent(e);

#ifdef DEBUG
    // We should draw something indicating that this pane is the default pane for new viewers if it has no tabs, maybe a pixmap or something
    bool mustDraw = false;
    {
        QMutexLocker k(&_imp->tabWidgetStateMutex);
        mustDraw = _imp->tabs.empty() && _imp->isAnchor;
    }
    if (mustDraw) {
        QPainter p(this);
        QPen pen = p.pen();
        pen.setColor( QColor(200, 200, 200) );
        p.setPen(pen);
        QFont f = font();
        f.setPointSize(50);
        p.setFont(f);
        QString text = tr("(Viewer Pane)");
        QFontMetrics fm(f);
        QPointF pos(width() / 2., height() / 2.);
        pos.rx() -= (fm.horizontalAdvance(text) / 2.);
        pos.ry() -= (fm.height() / 2.);
        p.drawText(pos, text);
    }
#endif
}

void
TabWidget::dropEvent(QDropEvent* e)
{
    e->accept();
    QString name( QString::fromUtf8( e->mimeData()->data( QString::fromUtf8("Tab") ) ) );
    PanelWidget* w;
    ScriptObject* obj;
    _imp->gui->findExistingTab(name.toStdString(), &w, &obj);
    if (w && obj) {
        moveTab( w, obj, paneForDrop( _imp->transparentFloatingWidget->getDropType() ) );
    }
    _imp->drawDropRect = false;
    setFrameShape(QFrame::NoFrame);
    update();
}

TabBar::TabBar(TabWidget* tabWidget,
               QWidget* parent)
    : QTabBar(parent)
    , _dragPos()
    , _dragTab(-1)
    , _dragPix(0)
    , _tabWidget(tabWidget)
    , _processingLeaveEvent(false)
    , mouseOverFocus(false)
    , clickFocus(false)
{
    setTabsClosable(true);
    setMouseTracking(true);
    QObject::connect( this, SIGNAL(tabCloseRequested(int)), tabWidget, SLOT(closeTab(int)) );
}

void
TabBar::setMouseOverFocus(bool focus)
{
    if (mouseOverFocus != focus) {
        mouseOverFocus = focus;
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
}

void
TabBar::setClickFocus(bool focus)
{
    if (clickFocus != focus) {
        clickFocus = focus;
        style()->unpolish(this);
        style()->polish(this);
        update();
    }
}

void
TabBar::mousePressEvent(QMouseEvent* e)
{
    // the tab pressed, before QTabBar scrolls it into view (QTabBarPrivate::makeVisible()) when the scroll buttons cut
    // it: the tab then moves, and the mouse may no longer be over it when the drag starts
    _dragTab = buttonDownIsLeft(e) ? tabAt( e->pos() ) : -1;
    if ( buttonDownIsLeft(e) ) {
        _dragPos = e->pos();
    }
    QTabBar::mousePressEvent(e);
}

QSize
TabBar::minimumSizeHint() const
{
    // QTabBar's minimum, with scroll buttons, is the width of its two scroll buttons plus 75 pixels, wider than one or
    // two tabs; the layout then made the bar that wide, and its tabs expanded to fill it. That width came from the size
    // hint that the hidden scroll buttons cached, which a restyle may leave at the default style's (Gui::loadStyleSheet()
    // clears the stylesheet before setting it): never more than the tabs need, which follow the stylesheet
    return QTabBar::minimumSizeHint().boundedTo( sizeHint() );
}

void
TabBar::leaveEvent(QEvent* e)
{
    if (_processingLeaveEvent) {
        QTabBar::leaveEvent(e);
    } else {
        _processingLeaveEvent = true;
        Q_EMIT mouseLeftTabBar();
        QTabBar::leaveEvent(e);
        _processingLeaveEvent = false;
    }
}

/**
 * @brief Given the widget w, tries to find recursively if a parent is a tabwidget and returns it
 **/
static TabWidget*
findTabWidgetRecursive(QWidget* w)
{
    assert(w);
    TabWidget* isTab = dynamic_cast<TabWidget*>(w);
    TransparentDropRect* isTransparent = dynamic_cast<TransparentDropRect*>(w);
    if (isTab) {
        return isTab;
    } else if (isTransparent) {
        return isTransparent->getPane();
    } else {
        if ( w->parentWidget() ) {
            return findTabWidgetRecursive( w->parentWidget() );
        } else {
            return 0;
        }
    }
}

// Where a tab dropped at globalPos goes in pane: into it (over its header, with the tab bar, or in its middle), or into
// a new split along one of its borders. The position and the size are both the pane's: the widget under the mouse may
// be a child of the pane (e.g. the node graph's viewport, or the tab bar), and comparing the position in the pane with
// the size of that child dropped the tab into a new split of the pane depending on the child under the mouse.
static TabWidget::DropRectType
getDropRectType(const TabWidget* pane,
                const QPoint& globalPos)
{
    const QPointF localPos = pane->mapFromGlobal(globalPos);
    const int w = pane->width();
    const int h = pane->height();
    const TabWidgetHeader* header = pane->findChild<TabWidgetHeader*>(QString(), Qt::FindDirectChildrenOnly);

    if ( (localPos.x() < 0) || (localPos.x() >= w) || (localPos.y() < 0) || (localPos.y() >= h) ) {
        return TabWidget::eDropRectNone;
    } else if ( pane->count() == 0 ) {
        // a split of an empty pane would leave an empty pane (e.g. the only tab of a pane dropped back on it)
        return TabWidget::eDropRectAll;
    } else if ( header && header->geometry().contains( localPos.toPoint() ) ) {
        return TabWidget::eDropRectAll;
    } else if (localPos.x() / (double)w < TAB_DRAG_WIDGET_PERCENT_FOR_SPLITTING) {
        return TabWidget::eDropRectLeftSplit;
    } else if ( localPos.x() / (double)w > (1. - TAB_DRAG_WIDGET_PERCENT_FOR_SPLITTING) ) {
        return TabWidget::eDropRectRightSplit;
    } else if (localPos.y() / (double)h < TAB_DRAG_WIDGET_PERCENT_FOR_SPLITTING) {
        return TabWidget::eDropRectTopSplit;
    } else if ( localPos.y() / (double)h > (1. - TAB_DRAG_WIDGET_PERCENT_FOR_SPLITTING) ) {
        return TabWidget::eDropRectBottomSplit;
    }

    return TabWidget::eDropRectAll;
}

void
TabBar::mouseMoveEvent(QMouseEvent* e)
{
    // If the left button isn't pressed anymore then return
    if ( !buttonDownIsLeft(e) ) {
        return;
    }
    // If the distance is too small then return
    if ( (e->pos() - _dragPos).manhattanLength() < QApplication::startDragDistance() ) {
        return;
    }

    if ( _tabWidget->getGui()->isDraggingPanel() ) {
        const QPoint & globalPos = e->globalPos();
        QWidget* widgetUnderMouse = qApp->widgetAt(globalPos);
        if (widgetUnderMouse) {
            TabWidget* topLvlTabWidget = findTabWidgetRecursive(widgetUnderMouse);
            if (topLvlTabWidget) {
                TabWidget::DropRectType dropType = getDropRectType(topLvlTabWidget, globalPos);


                const std::list<TabWidget*> panes = _tabWidget->getGui()->getPanes();
                for (std::list<TabWidget*>::const_iterator it = panes.begin(); it != panes.end(); ++it) {
                    if (*it == topLvlTabWidget) {
                        (*it)->setDrawDropRect(dropType, true);
                    } else {
                        (*it)->setDrawDropRect(TabWidget::eDropRectNone, false);
                    }
                }
            }
        }

        _dragPix->update(globalPos);
        QTabBar::mouseMoveEvent(e);

        return;
    }
    // the tab pressed, wherever the press scrolled it (mousePressEvent())
    const int selectedTabIndex = _dragTab;
    _dragTab = -1;
    if ( (selectedTabIndex != -1) && ( selectedTabIndex < count() ) ) {
        QPixmap pixmap = makePixmapForDrag(selectedTabIndex);

        _tabWidget->startDragTab(selectedTabIndex);

        _dragPix = new DragPixmap( pixmap, e->pos() );
        _dragPix->update( e->globalPos() );
        _dragPix->show();
        grabMouse();
    }
    QTabBar::mouseMoveEvent(e);
} // TabBar::mouseMoveEvent

QPixmap
TabBar::makePixmapForDrag(int index)
{
    std::vector<std::pair<QString, QIcon > > tabs;

    for (int i = 0; i < count(); ++i) {
        tabs.push_back( std::make_pair( tabText(i), tabIcon(i) ) );
    }

    //remove all tabs
    while (count() > 0) {
        removeTab(0);
    }

    ///insert just the tab we want to screen shot
    addTab(tabs[index].second, tabs[index].first);

    QPixmap currentTabPixmap =  Gui::screenShot( _tabWidget->tabAt(index)->getWidget() );
    QPixmap tabBarPixmap = grab();

    ///re-insert all the tabs into the tab bar
    removeTab(0);

    for (U32 i = 0; i < tabs.size(); ++i) {
        addTab(tabs[i].second, tabs[i].first);
    }


    QImage tabBarImg = tabBarPixmap.toImage();
    QImage currentTabImg = currentTabPixmap.toImage();

    //now we just put together the 2 pixmaps and set it with mid transparency
    QImage ret(currentTabImg.width(), currentTabImg.height() + tabBarImg.height(), QImage::Format_ARGB32_Premultiplied);

    for (int y = 0; y < tabBarImg.height(); ++y) {
        QRgb* src_pixels = reinterpret_cast<QRgb*>( tabBarImg.scanLine(y) );
        for (int x = 0; x < ret.width(); ++x) {
            if ( x < tabBarImg.width() ) {
                QRgb pix = src_pixels[x];
                ret.setPixel( x, y, qRgba(qRed(pix), qGreen(pix), qBlue(pix), 255) );
            } else {
                ret.setPixel( x, y, qRgba(0, 0, 0, 128) );
            }
        }
    }

    for (int y = 0; y < currentTabImg.height(); ++y) {
        QRgb* src_pixels = reinterpret_cast<QRgb*>( currentTabImg.scanLine(y) );
        for (int x = 0; x < ret.width(); ++x) {
            QRgb pix = src_pixels[x];
            ret.setPixel( x, y + tabBarImg.height(), qRgba(qRed(pix), qGreen(pix), qBlue(pix), 255) );
        }
    }

    return QPixmap::fromImage(ret);
} // makePixmapForDrag

void
TabBar::mouseReleaseEvent(QMouseEvent* e)
{
    bool hasClosedTabWidget = false;

    _dragTab = -1;
    if ( _tabWidget->getGui()->isDraggingPanel() ) {
        releaseMouse();
        const QPoint & p = e->globalPos();
        hasClosedTabWidget = _tabWidget->stopDragTab(p);
        _dragPix->hide();
        delete _dragPix;
        _dragPix = 0;
    }
    if (!hasClosedTabWidget) {
        QTabBar::mouseReleaseEvent(e);
    }
}

bool
TabWidget::stopDragTab(const QPoint & globalPos)
{
    if (count() == 0) {
        // queued, after the drop: the dragged tab may go back into this window (another of its panes, or this one)
        QMetaObject::invokeMethod(this, "tryCloseFloatingPane", Qt::QueuedConnection);
    }

    QSize draggedPanelSize;
    PanelWidget* draggedPanel = _imp->gui->stopDragPanel(&draggedPanelSize);
    if (!draggedPanel) {
        return false;
    }
    ScriptObject* obj = 0;
    const RegisteredTabs& tabs = _imp->gui->getRegisteredTabs();
    for (RegisteredTabs::const_iterator it = tabs.begin(); it != tabs.end(); ++it) {
        if (it->second.first == draggedPanel) {
            obj = it->second.second;
            break;
        }
    }
    if (!obj) {
        return false;
    }


    const std::list<TabWidget*> panes = _imp->gui->getPanes();
    QWidget* widgetUnderMouse = qApp->widgetAt(globalPos);
    bool foundTabWidgetUnderneath = false;
    if (widgetUnderMouse) {
        TabWidget* topLvlTabWidget = findTabWidgetRecursive(widgetUnderMouse);
        if (topLvlTabWidget) {
            TabWidget::DropRectType dropType = getDropRectType(topLvlTabWidget, globalPos);

            topLvlTabWidget->paneForDrop(dropType)->appendTab(draggedPanel, obj);
            foundTabWidgetUnderneath = true;
        }
    }

    bool ret = false;
    if (!foundTabWidgetUnderneath) {
        ///if we reach here that means the mouse is not over any tab widget, then float the panel


        QPoint windowPos = globalPos;
        FloatingWidget* floatingW = new FloatingWidget(_imp->gui, _imp->gui);
        TabWidget* newTab = new TabWidget(_imp->gui, floatingW);
        _imp->gui->registerPane(newTab);
        newTab->setObjectName_mt_safe( _imp->gui->getAvailablePaneName() );
        newTab->appendTab(draggedPanel, obj);
        floatingW->setWidget(newTab);
        floatingW->move(windowPos);
        floatingW->resize(draggedPanelSize);
        _imp->gui->registerFloatingWindow(floatingW);
        _imp->gui->checkNumberOfNonFloatingPanes();

        bool isClosable = _imp->closeButton->isEnabled();
        if ( isClosable && (count() == 0) ) {
            closePane();
            ret = true;
        }
    }


    for (std::list<TabWidget*>::const_iterator it = panes.begin(); it != panes.end(); ++it) {
        (*it)->setDrawDropRect(TabWidget::eDropRectNone, false);
    }

    return ret;
} // TabWidget::stopDragTab

void
TabWidget::startDragTab(int index)
{
    PanelWidget* selectedTab = tabAt(index);

    if (!selectedTab) {
        return;
    }
    QWidget* w = selectedTab->getWidget();
    w->setParent(this);

    _imp->gui->startDragPanel(selectedTab);

    removeTab(selectedTab, false);
    w->hide();
}

void
TabWidget::setDrawDropRect(DropRectType type,
                           bool draw)
{
    if ( (draw == _imp->drawDropRect) && (_imp->transparentFloatingWidget->getDropType() == type) ) {
        return;
    }
    _imp->transparentFloatingWidget->setDropType(type);
    _imp->drawDropRect = draw;

    if ( (type == eDropRectNone) || !draw ) {
        _imp->transparentFloatingWidget->hide();
    } else {
        _imp->transparentFloatingWidget->resize( size() );

        if ( !_imp->transparentFloatingWidget->isVisible() ) {
            _imp->transparentFloatingWidget->show();
            if ( !GuiApplicationManager::isGuiTestNoFocus() ) {
                activateWindow();
            }
        }
        QPoint globalPos = mapToGlobal( QPoint(0, 0) );
        _imp->transparentFloatingWidget->move(globalPos);
    }
}

bool
TabWidget::isWithinWidget(const QPoint & globalPos) const
{
    QPoint p = mapToGlobal( QPoint(0, 0) );
    QRect bbox( p.x(), p.y(), width(), height() );

    return bbox.contains(globalPos);
}

bool
TabWidget::isFullScreen() const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    return _imp->fullScreen;
}

bool
TabWidget::isAnchor() const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    return _imp->isAnchor;
}

void
TabWidget::onSetAsAnchorActionTriggered()
{
    const std::list<TabWidget*> & allPanes = _imp->gui->getPanes();

    for (std::list<TabWidget*>::const_iterator it = allPanes.begin(); it != allPanes.end(); ++it) {
        (*it)->setAsAnchor(*it == this);
    }
}

void
TabWidget::onShowHideTabBarActionTriggered()
{
    _imp->tabBarVisible = !_imp->tabBarVisible;
    _imp->header->setVisible(_imp->tabBarVisible);
}

void
TabWidget::setAsAnchor(bool anchor)
{
    bool mustUpdate = false;
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);
        _imp->isAnchor = anchor;
        if ( anchor && _imp->tabs.empty() ) {
            mustUpdate = true;
        }
    }
    QPixmap pix;

    if (anchor) {
        appPTR->getIcon(NATRON_PIXMAP_TAB_WIDGET_LAYOUT_BUTTON_ANCHOR, &pix);
    } else {
        appPTR->getIcon(NATRON_PIXMAP_TAB_WIDGET_LAYOUT_BUTTON, &pix);
    }
    _imp->leftCornerButton->setIcon( QIcon(pix) );
    if (mustUpdate) {
        update();
    }
}

void
TabWidget::togglePaneFullScreen()
{
    if ( isFloatingWindowChild() ) {
        // Gui::maximize() does nothing for a floating pane: don't toggle its state, or the next Space would call
        // Gui::minimize(), which shows the panes that another pane's maximize hid
        return;
    }

    bool oldFullScreen;
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);
        oldFullScreen = _imp->fullScreen;
        _imp->fullScreen = !_imp->fullScreen;
    }

    if (oldFullScreen) {
        _imp->gui->minimize();
    } else {
        _imp->gui->maximize(this);
    }
}

void
TabWidget::restoreIfMaximized()
{
    bool wasFullScreen;
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);
        wasFullScreen = _imp->fullScreen;
        _imp->fullScreen = false;
    }
    if (wasFullScreen) {
        _imp->gui->minimize();
    }
}

void
TabWidget::keyPressEvent (QKeyEvent* e)
{
    Qt::KeyboardModifiers modifiers = e->modifiers();
    Qt::Key key = (Qt::Key)e->key();
    bool accepted = true;

    if ( isKeybind(kShortcutGroupGlobal, kShortcutIDActionShowPaneFullScreen, modifiers, key) ) {
        togglePaneFullScreen();
    } else if ( isKeybind(kShortcutGroupGlobal, kShortcutIDActionNextTab, modifiers, key) ) {
        moveToNextTab();
    } else if ( isKeybind(kShortcutGroupGlobal, kShortcutIDActionPrevTab, modifiers, key) ) {
        moveToPreviousTab();
    } else if ( isKeybind(kShortcutGroupGlobal, kShortcutIDActionCloseTab, modifiers, key) ) {
        closeCurrentWidget();
    } else if ( isFloatingWindowChild() && isKeybind(kShortcutGroupGlobal, kShortcutIDActionFullscreen, modifiers, key) ) {
        _imp->gui->toggleFullScreen();
    } else {
        accepted = false;
        QFrame::keyPressEvent(e);
    }
    if (accepted) {
        if (_imp->currentWidget) {
            _imp->currentWidget->takeClickFocus();
        }
    }
}

bool
TabWidget::moveTab(PanelWidget* what,
                   ScriptObject* obj,
                   TabWidget *where)
{
    TabWidget* from = dynamic_cast<TabWidget*>( what->getWidget()->parentWidget() );

    if (from == where) {
        /*We check that even if it is the same TabWidget, it really exists.*/
        bool found = false;
        for (int i = 0; i < from->count(); ++i) {
            if ( what == from->tabAt(i) ) {
                found = true;
                break;
            }
        }
        if (found) {
            return false;
        }
        //it wasn't found somehow
    }

    bool hadClickFocus = false;
    if (from) {
        hadClickFocus = from->getGui()->getCurrentPanelFocus() == what;

        ///This line will remove click focus
        from->removeTab(what, false);
    }
    assert(where);

    where->appendTab(what, obj);
    if (hadClickFocus) {
        where->setWidgetClickFocus(what, true);
    }

    if ( !where->getGui()->isAboutToClose() &&  !where->getGui()->getApp()->getProject()->isLoadingProject() ) {
        where->getGui()->getApp()->triggerAutoSave();
    }

    return true;
}

DragPixmap::DragPixmap(const QPixmap & pixmap,
                       const QPoint & offsetFromMouse)
    // WindowTransparentForInput: the pixmap, under the mouse during the drag, is not the window under the mouse that
    // QApplication::widgetAt() finds (on macOS, WA_TransparentForMouseEvents alone makes it find no widget there)
    : QWidget(0, Qt::ToolTip | Qt::FramelessWindowHint | Qt::X11BypassWindowManagerHint | Qt::WindowTransparentForInput)
    , _pixmap(pixmap)
    , _offset(offsetFromMouse)
{
    setAttribute( Qt::WA_TransparentForMouseEvents );
    resize( _pixmap.width(), _pixmap.height() );
    setWindowOpacity(0.7);
}

void
DragPixmap::update(const QPoint & globalPos)
{
    move(globalPos - _offset);
}

void
DragPixmap::paintEvent(QPaintEvent*)
{
    QPainter p(this);

    p.drawPixmap(0, 0, _pixmap);
}

QStringList
TabWidget::getTabScriptNames() const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);
    QStringList ret;

    for (U32 i = 0; i < _imp->tabs.size(); ++i) {
        ret << QString::fromUtf8( _imp->tabs[i].second->getScriptName().c_str() );
    }

    return ret;
}

PanelWidget*
TabWidget::currentWidget() const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    return _imp->currentWidget;
}

void
TabWidget::currentWidget(PanelWidget** w,
                         ScriptObject** obj) const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    *w = _imp->currentWidget;
    for (U32 i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].first == _imp->currentWidget) {
            *obj = _imp->tabs[i].second;

            return;
        }
    }
    *obj = 0;
}

void
TabWidget::setWidgetMouseOverFocus(PanelWidget* w,
                                   bool hoverFocus)
{
    assert( QThread::currentThread() == qApp->thread() );
    if (w == _imp->currentWidget) {
        _imp->tabBar->setMouseOverFocus(hoverFocus);
    }
}

void
TabWidget::setWidgetClickFocus(PanelWidget* w,
                               bool clickFocus)
{
    assert( QThread::currentThread() == qApp->thread() );
    if (w == _imp->currentWidget) {
        _imp->tabBar->setClickFocus(clickFocus);
    }
}

int
TabWidget::activeIndex() const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    for (U32 i = 0; i < _imp->tabs.size(); ++i) {
        if (_imp->tabs[i].first == _imp->currentWidget) {
            return i;
        }
    }

    return -1;
}

void
TabWidget::setObjectName_mt_safe(const QString & str)
{
    std::string strs = str.toStdString();
    // the name becomes a Python variable (below): an empty one closes the pane
    if ( !strs.empty() && !NATRON_PYTHON_NAMESPACE::isPythonIdentifier(strs) ) {
        // Report the error instead of throwing: this is called from Qt slots (e.g. splitting a pane),
        // through which an exception must not propagate (#1046, #1436).
        _imp->gui->getApp()->appendPlainTextToScriptEditor("TabWidget::setObjectName_mt_safe: " + strs + " is not a Python identifier, or is a keyword");

        return;
    }
    std::string oldName = objectName_mt_safe().toStdString();
    if ( strs.empty() && oldName.empty() ) {
        return; // a closed pane (closePane() runs twice for a floating one): nothing to do
    }
    {
        QMutexLocker l(&_imp->tabWidgetStateMutex);

        setObjectName(str);
    }
    QString tt = NATRON_NAMESPACE::convertFromPlainText(tr(LEFT_HAND_CORNER_BUTTON_TT), NATRON_NAMESPACE::WhiteSpaceNormal);
    QString toPre = QString::fromUtf8("Script name: <font size=\"4\"><b>%1</font></b><br/>").arg(str);

    tt.prepend(toPre);
    _imp->leftCornerButton->setToolTip(tt);

    std::string appID = _imp->gui->getApp()->getAppIDString();
    std::stringstream ss;
    if ( !oldName.empty() ) {
        ss << "if hasattr(" << appID << ", '"  << oldName << "'):\n";
        ss << "    del " << appID << "." << oldName << "\n";
    }
    if ( !strs.empty() ) { // an empty name: the pane is closed (closePane(), Gui::wipeLayout()), no variable
        ss << appID << "." << strs << " = " << appID << ".getTabWidget('" << strs << "')\n";
    }

    std::string script = ss.str();
    std::string err;
    bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    if (!ok) {
        _imp->gui->getApp()->appendPlainTextToScriptEditor(err);
    }
}

QString
TabWidget::objectName_mt_safe() const
{
    QMutexLocker l(&_imp->tabWidgetStateMutex);

    return objectName();
}

bool
TabWidget::isFloatingWindowChild() const
{
    QWidget* parent = parentWidget();

    while (parent) {
        FloatingWidget* isFloating = dynamic_cast<FloatingWidget*>(parent);
        if (isFloating) {
            return true;
        }
        parent = parent->parentWidget();
    }

    return false;
}

void
TabWidget::discardGuiPointer()
{
    _imp->gui = 0;
}

void
TabWidget::mouseMoveEvent(QMouseEvent* e)
{
    if (!_imp->tabBarVisible) {
        QSize size = _imp->header->sizeHint();
        if ( e->y() <= (size.height() * 1.2) ) {
            if ( !_imp->header->isVisible() ) {
                _imp->header->setVisible(true);
            }
        } else {
            if ( _imp->header->isVisible() ) {
                _imp->header->setVisible(false);
            }
        }
    }
    if ( _imp->gui && _imp->gui->isLeftToolBarDisplayedOnMouseHoverOnly() ) {
        _imp->gui->refreshLeftToolBarVisibility( e->globalPos() );
    }
    QFrame::mouseMoveEvent(e);
}

void
TabWidget::leaveEvent(QEvent* e)
{
    onTabBarMouseLeft();
    QFrame::leaveEvent(e);
}

void
TabWidget::enterEvent(QtCompat::QEnterEvent* e)
{
    if (_imp->gui) {
        _imp->gui->setLastEnteredTabWidget(this);
    }
    QFrame::leaveEvent(e);
}

void
TabWidget::onTabBarMouseLeft()
{
    if (!_imp->tabBarVisible) {
        if ( _imp->header->isVisible() ) {
            _imp->header->setVisible(false);
        }
    }
}

void
TabWidget::onTabScriptNameChanged(PanelWidget* tab,
                                  const std::string& oldName,
                                  const std::string& newName)
{
    ViewerTab* isViewer = dynamic_cast<ViewerTab*>(tab);

    if (!isViewer) {
        return;
    }

    std::string paneName = objectName_mt_safe().toStdString();
    if ( NATRON_PYTHON_NAMESPACE::isKeyword(newName) ) {
        Dialogs::errorDialog(paneName, newName + " is a Python keyword");

        return;
    }
    std::string appID = _imp->gui->getApp()->getAppIDString();
    std::stringstream ss;
    // The old variable may be missing (see removeTabToPython()): only delete it if it exists, and
    // declare the new one in any case.
    ss << "if hasattr(" << appID << ", '" << paneName << "') and hasattr(" << appID << "." << paneName << ", '" << oldName << "'):\n";
    ss << "    del " << appID << "." << paneName << "." << oldName << "\n";
    ss << appID << "." << paneName << "." << newName << " = " << appID << ".getViewer('" << newName << "')\n";

    std::string err;
    std::string script = ss.str();
    _imp->gui->printAutoDeclaredVariable(script);
    bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    if (!ok) {
        // This is called from a Qt slot: an exception must not propagate through Qt or Python (#1046).
        _imp->gui->getApp()->appendPlainTextToScriptEditor("TabWidget::onTabScriptNameChanged: " + err);
    }
}

void
TabWidgetPrivate::declareTabToPython(PanelWidget* widget,
                                     const std::string& tabName)
{
    ViewerTab* isViewer = dynamic_cast<ViewerTab*>(widget);
    NATRON_PYTHON_NAMESPACE::PyPanel* isPanel = dynamic_cast<NATRON_PYTHON_NAMESPACE::PyPanel*>(widget);

    if (!isViewer && !isPanel) {
        return;
    }
    std::string paneName = _publicInterface->objectName_mt_safe().toStdString();
    std::string appID = gui->getApp()->getAppIDString();
    // a Python panel may be named with a keyword (PyPanel(), makeNameScriptFriendly()): app1.pane1.if is a
    // SyntaxError (a viewer can't be: onTabScriptNameChanged())
    const std::string getter = appID + ( isViewer ? ".getViewer('" : ".getUserPanel('" ) + tabName + "')";
    std::stringstream ss;
    ss << NATRON_PYTHON_NAMESPACE::pythonSetAttr(appID + "." + paneName, tabName, getter) << "\n";

    std::string script = ss.str();
    std::string err;
    gui->printAutoDeclaredVariable(script);
    bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    if (!ok) {
        gui->getApp()->appendPlainTextToScriptEditor("TabWidget::declareTabToPython: " + err);
    }
}

void
TabWidgetPrivate::removeTabToPython(PanelWidget* widget,
                                    const std::string& tabName)
{
    if (!gui) {
        return;
    }
    ViewerTab* isViewer = dynamic_cast<ViewerTab*>(widget);
    NATRON_PYTHON_NAMESPACE::PyPanel* isPanel = dynamic_cast<NATRON_PYTHON_NAMESPACE::PyPanel*>(widget);

    if (!isViewer && !isPanel) {
        return;
    }

    std::string paneName = _publicInterface->objectName_mt_safe().toStdString();
    std::string appID = gui->getApp()->getAppIDString();
    std::stringstream ss;
    // The variable may legitimately be missing: Python code may have deleted it, the pane may have
    // been renamed (setObjectName_mt_safe() binds the new name to a new PyTabWidget, without the tab
    // variables), or declareTabToPython() may have failed.
    ss << "if hasattr(" << appID << ", '" << paneName << "') and hasattr(" << appID << "." << paneName << ", '" << tabName << "'):\n";
    ss << "    " << NATRON_PYTHON_NAMESPACE::pythonDelAttr(appID + "." + paneName, tabName) << "\n";

    std::string err;
    std::string script = ss.str();
    gui->printAutoDeclaredVariable(script);
    bool ok = NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, 0);
    if (!ok) {
        // Report the error instead of throwing: this is called from Qt slots (e.g. closePane())
        // and from the Python API, through which an exception must not propagate (#1046).
        gui->getApp()->appendPlainTextToScriptEditor("TabWidget::removeTabToPython: " + err);
    }
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_TabWidget.cpp"
