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

#include "PythonPanels.h"

#include <stdexcept>
#include <sstream> // stringstream

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QMutex>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QApplication>
#include <QPointer>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/PyNode.h"
#include "Engine/ViewIdx.h"

#include "Gui/DialogButtonBox.h"
#include "Gui/Gui.h"
#include "Gui/TabWidget.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h"
#include "Gui/DockablePanel.h"
#include "Gui/FloatingWidget.h"
#include "Gui/Splitter.h"
#include "Gui/PyGuiApp.h"

NATRON_NAMESPACE_ENTER
NATRON_PYTHON_NAMESPACE_ENTER

struct DialogParamHolderPrivate
{
    std::string uniqueID;
    QMutex paramChangedCBMutex;
    std::string paramChangedCB;
    UserParamHolder* widget;

    DialogParamHolderPrivate(UserParamHolder* widget,
                             const QString& uniqueID)
        : uniqueID( uniqueID.toStdString() )
        , paramChangedCBMutex()
        , paramChangedCB()
        , widget(widget)
    {
    }
};

DialogParamHolder::DialogParamHolder(const QString& uniqueID,
                                     const AppInstancePtr& app,
                                     UserParamHolder* widget)
    : NamedKnobHolder(app)
    , _imp( new DialogParamHolderPrivate(widget, uniqueID) )
{
}

DialogParamHolder::~DialogParamHolder()
{
}

std::string
DialogParamHolder::getScriptName_mt_safe() const
{
    return _imp->uniqueID;
}

std::string
DialogParamHolder::getFullyQualifiedName() const
{
    return _imp->uniqueID;
}

void
DialogParamHolder::setParamChangedCallback(const QString& callback)
{
    QMutexLocker k(&_imp->paramChangedCBMutex);

    _imp->paramChangedCB = callback.toStdString();
}

bool
DialogParamHolder::onKnobValueChanged(KnobI* k,
                                      ValueChangedReasonEnum reason,
                                      double time,
                                      ViewSpec view,
                                      bool originatedFromMainThread)
{
    std::string callback;
    {
        QMutexLocker k(&_imp->paramChangedCBMutex);
        callback = _imp->paramChangedCB;
    }

    if ( !callback.empty() ) {
        bool userEdited = reason == eValueChangedReasonNatronGuiEdited ||
                          reason == eValueChangedReasonUserEdited;
        std::vector<std::string> args;
        std::string error;
        try {
            // set by the Python API only, never read from a file: it runs as in Natron 2.5
            NATRON_PYTHON_NAMESPACE::getFunctionArguments(callback, &error, &args, false);
        } catch (const std::exception& e) {
            getApp()->appendPlainTextToScriptEditor( std::string("Failed to get signature of onParamChanged callback: ")
                                                     + e.what() );

            return false;
        }

        if ( !error.empty() ) {
            getApp()->appendPlainTextToScriptEditor("Failed to get signature of onParamChanged callback: " + error);

            return false;
        }

        std::string signatureError;
        signatureError.append("The param changed callback supports the following signature(s):\n");
        signatureError.append("- callback(paramName, app, userEdited)");
        if (args.size() != 3) {
            getApp()->appendPlainTextToScriptEditor("Wrong signature of onParamChanged callback: " + signatureError);

            return false;
        }

        if ( ( (args[0] != "paramName") || (args[1] != "app") || (args[2] != "userEdited") ) ) {
            getApp()->appendPlainTextToScriptEditor("Wrong signature of onParamChanged callback: " + signatureError);

            return false;
        }

        std::string appID =  getApp()->getAppIDString();
        std::stringstream ss;
        ss << callback << "(\"" << k->getName() << "\"," << appID << ",";
        if (userEdited) {
            ss << "True";
        } else {
            ss << "False";
        }
        ss << ")\n";

        std::string script = ss.str();
        std::string err;
        std::string output;
        if ( !NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &err, &output) ) {
            getApp()->appendPlainTextToScriptEditor( tr("Failed to execute callback: %1").arg( QString::fromUtf8( err.c_str() ) ).toStdString() );
        } else if ( !output.empty() ) {
            getApp()->appendPlainTextToScriptEditor(output);
        }

        return true;
    }
    _imp->widget->onKnobValueChanged(k, reason, time, view, originatedFromMainThread);

    return false;
} // DialogParamHolder::onKnobValueChanged

struct PyModalDialogPrivate
{
    Gui* gui;
    DialogParamHolder* holder;
    QVBoxLayout* mainLayout;
    DockablePanel* panel;
    QWidget* centerContainer;
    QVBoxLayout* centerLayout;
    DialogButtonBox* buttons;

    PyModalDialogPrivate(Gui* gui)
        : gui(gui)
        , holder(0)
        , mainLayout(0)
        , panel(0)
        , centerContainer(0)
        , centerLayout(0)
        , buttons(0)
    {
    }
};

PyModalDialog::PyModalDialog(Gui* gui,
                             StandardButtons defaultButtons)
    : QDialog(gui)
    , UserParamHolder()
    , _imp( new PyModalDialogPrivate(gui) )
{
    appPTR->hideSplashScreen();

    _imp->holder = new DialogParamHolder( QString(), gui->getApp(), this );
    setHolder(_imp->holder);
    _imp->holder->initializeKnobsPublic();
    _imp->mainLayout = new QVBoxLayout(this);
    _imp->mainLayout->setContentsMargins(0, 0, 0, 0);

    _imp->centerContainer = new QWidget(this);
    _imp->centerLayout = new QVBoxLayout(_imp->centerContainer);
    _imp->centerLayout->setContentsMargins(0, 0, 0, 0);


    _imp->panel = new DockablePanel(gui,
                                    _imp->holder,
                                    _imp->mainLayout,
                                    DockablePanel::eHeaderModeNoHeader,
                                    false,
                                    QUndoStackPtr(),
                                    QString(), QString(),
                                    _imp->centerContainer);
    _imp->panel->turnOffPages();
    _imp->panel->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Expanding);
    _imp->centerLayout->insertWidget(0, _imp->panel);

    _imp->mainLayout->addWidget(_imp->centerContainer);

    if ( (defaultButtons & eStandardButtonNoButton) == 0 ) {
        QDialogButtonBox::StandardButtons qbuttons;
        if (defaultButtons & eStandardButtonOk) {
            qbuttons |= QDialogButtonBox::Ok;
        }
        if (defaultButtons & eStandardButtonSave) {
            qbuttons |= QDialogButtonBox::Save;
        }
        if (defaultButtons & eStandardButtonSaveAll) {
            qbuttons |= QDialogButtonBox::SaveAll;
        }
        if (defaultButtons & eStandardButtonOpen) {
            qbuttons |= QDialogButtonBox::Open;
        }
        if (defaultButtons & eStandardButtonYes) {
            qbuttons |= QDialogButtonBox::Yes;
        }
        if (defaultButtons & eStandardButtonYesToAll) {
            qbuttons |= QDialogButtonBox::YesToAll;
        }
        if (defaultButtons & eStandardButtonNo) {
            qbuttons |= QDialogButtonBox::No;
        }
        if (defaultButtons & eStandardButtonNoToAll) {
            qbuttons |= QDialogButtonBox::NoToAll;
        }
        if (defaultButtons & eStandardButtonAbort) {
            qbuttons |= QDialogButtonBox::Abort;
        }
        if (defaultButtons & eStandardButtonRetry) {
            qbuttons |= QDialogButtonBox::Retry;
        }
        if (defaultButtons & eStandardButtonIgnore) {
            qbuttons |= QDialogButtonBox::Ignore;
        }
        if (defaultButtons & eStandardButtonClose) {
            qbuttons |= QDialogButtonBox::Close;
        }
        if (defaultButtons & eStandardButtonCancel) {
            qbuttons |= QDialogButtonBox::Cancel;
        }
        if (defaultButtons & eStandardButtonDiscard) {
            qbuttons |= QDialogButtonBox::Discard;
        }
        if (defaultButtons & eStandardButtonHelp) {
            qbuttons |= QDialogButtonBox::Help;
        }
        if (defaultButtons & eStandardButtonApply) {
            qbuttons |= QDialogButtonBox::Apply;
        }
        if (defaultButtons & eStandardButtonReset) {
            qbuttons |= QDialogButtonBox::Reset;
        }
        if (defaultButtons & eStandardButtonRestoreDefaults) {
            qbuttons |= QDialogButtonBox::RestoreDefaults;
        }


        _imp->buttons = new DialogButtonBox(qbuttons, Qt::Horizontal, this);
        _imp->buttons->setFocusPolicy(Qt::TabFocus);
        QObject::connect( _imp->buttons, SIGNAL(accepted()), this, SLOT(accept()) );
        QObject::connect( _imp->buttons, SIGNAL(rejected()), this, SLOT(reject()) );
        _imp->mainLayout->addWidget(_imp->buttons);
    }
}

PyModalDialog::~PyModalDialog()
{
}

DialogParamHolder*
PyModalDialog::getKnobsHolder() const
{
    return _imp->holder;
}

void
PyModalDialog::insertWidget(int index,
                            QWidget* widget)
{
    if ( raiseIfNotMainThread("PyModalDialog.insertWidget()") ) {
        return;
    }
    _imp->centerLayout->insertWidget(index, widget);
}

void
PyModalDialog::addWidget(QWidget* widget)
{
    if ( raiseIfNotMainThread("PyModalDialog.addWidget()") ) {
        return;
    }
    _imp->centerLayout->addWidget(widget);
}

void
PyModalDialog::setParamChangedCallback(const QString& callback)
{
    _imp->holder->setParamChangedCallback(callback);
}

Param*
PyModalDialog::getParam(const QString& scriptName) const
{
    KnobIPtr knob =  _imp->holder->getKnobByName( scriptName.toStdString() );

    if (!knob) {
        return 0;
    }

    return Effect::createParamWrapperForKnob(knob);
}

QSize
PyModalDialog::minimumSizeHint() const
{
    return QWidget::minimumSizeHint();
}

int
PyModalDialog::exec()
{
    if ( raiseIfNotMainThread("PyModalDialog.exec()") ) {
        return QDialog::Rejected;
    }
    if ( appPTR->isDialogsDisabled() ) {
        // --no-dialogs: the dialog counts as rejected (cancelled)
        Dialogs::printDismissedDialog( windowTitle().toStdString(), tr("Dialog not shown, rejected.").toStdString() );

        return QDialog::Rejected;
    }
    QPointer<QWidget> previous = QApplication::activeWindow(); // (the dialog isn't shown yet)
    const int ret = QDialog::exec();

    GuiApplicationManager::activateWindowAfterModalDialog(previous);

    return ret;
}

QSize
PyModalDialog::sizeHint() const
{
    return QWidget::sizeHint();
}

struct PyPanelPrivate
{
    DialogParamHolder* holder;
    QVBoxLayout* mainLayout;
    DockablePanel* panel;
    QWidget* centerContainer;
    QVBoxLayout* centerLayout;
    mutable QMutex serializationMutex;
    QString serialization;


    PyPanelPrivate()
        : holder(0)
        , mainLayout(0)
        , panel(0)
        , centerContainer(0)
        , centerLayout(0)
        , serializationMutex()
        , serialization()
    {
    }
};

PyPanel::PyPanel(const QString& scriptName,
                 const QString& label,
                 bool useUserParameters,
                 GuiApp* app)
    : QWidget( app->getGui() )
    , UserParamHolder()
    , PanelWidget( this, app->getGui() )
    , _imp( new PyPanelPrivate() )
{
    setLabel( label.toStdString() );


    int idx = 1;
    std::string name = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly( scriptName.toStdString() );
    PanelWidget* existing = 0;
    existing = getGui()->findExistingTab(name);
    while (existing) {
        std::stringstream ss;
        ss << name << idx;
        existing = getGui()->findExistingTab( ss.str() );
        if (!existing) {
            name = ss.str();
        }
        ++idx;
    }

    setScriptName(name);
    getGui()->registerTab(this, this);


    if (useUserParameters) {
        _imp->holder = new DialogParamHolder( QString::fromUtf8( name.c_str() ), getGui()->getApp(), this );
        setHolder(_imp->holder);
        _imp->holder->initializeKnobsPublic();
        _imp->mainLayout = new QVBoxLayout(this);
        _imp->mainLayout->setContentsMargins(0, 0, 0, 0);

        _imp->centerContainer = new QWidget(this);
        _imp->centerLayout = new QVBoxLayout(_imp->centerContainer);
        _imp->centerLayout->setContentsMargins(0, 0, 0, 0);

        _imp->panel = new DockablePanel(getGui(),
                                        _imp->holder,
                                        _imp->mainLayout,
                                        DockablePanel::eHeaderModeNoHeader,
                                        false,
                                        QUndoStackPtr(),
                                        QString(), QString(),
                                        _imp->centerContainer);
        _imp->panel->turnOffPages();
        _imp->centerLayout->insertWidget(0, _imp->panel);

        _imp->mainLayout->addWidget(_imp->centerContainer);
        _imp->mainLayout->addStretch();
    }
}

PyPanel::~PyPanel()
{
    // null once the Gui is closing (PanelWidget::notifyGuiClosingPublic()), e.g. when the Gui
    // deletes the panel (#1554)
    Gui* gui = getGui();
    if (gui) {
        gui->unregisterTab(this);
        gui->unregisterPyPanel(this);
    }
}

QString
PyPanel::getPanelScriptName() const
{
    return QString::fromUtf8( getScriptName().c_str() );
}

void
PyPanel::setPanelLabel(const QString& label)
{
    if ( raiseIfNotMainThread("PyPanel.setPanelLabel()") ) {
        return;
    }
    setLabel( label.toStdString() );
    TabWidget* parent = dynamic_cast<TabWidget*>( parentWidget() );
    if (parent) {
        parent->setTabLabel(this, label);
    }
}

QString
PyPanel::getPanelLabel() const
{
    return QString::fromUtf8( getLabel().c_str() );
}

Param*
PyPanel::getParam(const QString& scriptName) const
{
    if (!_imp->holder) {
        return 0;
    }
    KnobIPtr knob =  _imp->holder->getKnobByName( scriptName.toStdString() );
    if (!knob) {
        return 0;
    }

    return Effect::createParamWrapperForKnob(knob);
}

std::list<Param*>
PyPanel::getParams() const
{
    std::list<Param*> ret;

    if (!_imp->holder) {
        return ret;
    }
    KnobsVec knobs = _imp->holder->getKnobs_mt_safe();
    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        Param* p = Effect::createParamWrapperForKnob(*it);
        if (p) {
            ret.push_back(p);
        }
    }

    return ret;
}

void
PyPanel::setParamChangedCallback(const QString& callback)
{
    if (_imp->holder) {
        _imp->holder->setParamChangedCallback(callback);
    }
}

void
PyPanel::insertWidget(int index,
                      QWidget* widget)
{
    if ( raiseIfNotMainThread("PyPanel.insertWidget()") ) {
        return;
    }
    if (!_imp->centerLayout) {
        return;
    }
    _imp->centerLayout->insertWidget(index, widget);
}

void
PyPanel::addWidget(QWidget* widget)
{
    if ( raiseIfNotMainThread("PyPanel.addWidget()") ) {
        return;
    }
    if (!_imp->centerLayout) {
        return;
    }
    _imp->centerLayout->addWidget(widget);
}

void
PyPanel::onUserDataChanged()
{
    QMutexLocker k(&_imp->serializationMutex);

    _imp->serialization = save();
}

QString
PyPanel::save_serialization_thread() const
{
    QMutexLocker k(&_imp->serializationMutex);

    return _imp->serialization;
}

void
PyPanel::mousePressEvent(QMouseEvent* e)
{
    takeClickFocus();
    QWidget::mousePressEvent(e);
}

void
PyPanel::enterEvent(QtCompat::QEnterEvent* e)
{
    enterEventBase();
    QWidget::enterEvent(e);
}

void
PyPanel::leaveEvent(QEvent* e)
{
    leaveEventBase();
    QWidget::leaveEvent(e);
}

void
PyPanel::keyPressEvent(QKeyEvent* e)
{
    // a key that no parameter of the panel took: to the main window, also from a floating window, as in the
    // other panels
    handleUnCaughtKeyPressEvent(e);
    QWidget::keyPressEvent(e);
}

void
PyPanel::keyReleaseEvent(QKeyEvent* e)
{
    handleUnCaughtKeyUpEvent(e);
    QWidget::keyReleaseEvent(e);
}

PyTabWidget::PyTabWidget(TabWidget* pane)
    : _tab(pane)
{
}

PyTabWidget::~PyTabWidget()
{
}

TabWidget*
PyTabWidget::getInternalTabWidget() const
{
    return _tab.data();
}

// Using a PyTabWidget whose pane was closed raises RuntimeError, as Shiboken does for a deleted C++ object, instead of
// using the deleted pane (#2086). The caller then returns a dummy value, which the binding drops, since it checks
// PyErr_Occurred() after the call.
TabWidget*
PyTabWidget::paneOrRaise() const
{
    TabWidget* tab = _tab.data();

    if (!tab) {
        PyErr_SetString(PyExc_RuntimeError, "The pane was closed");
    }

    return tab;
}

// The pane of which tab is a tab, or null.
static TabWidget*
paneOfTab(const TabWidget* anyPane,
          const PanelWidget* tab)
{
    const std::list<TabWidget*>& panes = anyPane->getGui()->getPanes();

    typedef std::list<TabWidget*>::const_iterator PaneIt;
    for (PaneIt it = panes.begin(); it != panes.end(); ++it) {
        for (int i = 0; i < (*it)->count(); ++i) {
            if ( (*it)->tabAt(i) == tab ) {
                return *it;
            }
        }
    }

    return 0;
}

// As GuiApp.moveTab() (TabWidget::moveTab()): a tab of another pane is removed from it first, and a tab of this
// pane stays where it is (a pane that lists a tab twice shows it in one place only).
bool
PyTabWidget::appendTab(PyPanel* tab)
{
    if ( raiseIfNotMainThread("PyTabWidget.appendTab()") ) {
        return false;
    }
    TabWidget* pane = paneOrRaise();

    if (!pane || !tab) {
        return false;
    }
    TabWidget* from = paneOfTab(pane, tab);
    if (from == pane) {
        return false;
    }
    if (from) {
        from->removeTab(tab, false);
    }

    return pane->appendTab(tab, tab);
}

void
PyTabWidget::insertTab(int index,
                       PyPanel* tab)
{
    if ( raiseIfNotMainThread("PyTabWidget.insertTab()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (!pane || !tab) {
        return;
    }
    TabWidget* from = paneOfTab(pane, tab);
    if (from == pane) {
        return;
    }
    if (from) {
        from->removeTab(tab, false);
    }
    pane->insertTab(index, QIcon(), tab, tab);
}

void
PyTabWidget::removeTab(QWidget* tab)
{
    if ( raiseIfNotMainThread("PyTabWidget.removeTab()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();
    PyPanel* isPanel = dynamic_cast<PyPanel*>(tab);

    if (!pane || !isPanel) {
        return;
    }
    pane->removeTab(isPanel, false);
}

void
PyTabWidget::removeTab(int index)
{
    if ( raiseIfNotMainThread("PyTabWidget.removeTab()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (pane) {
        pane->removeTab(index, false);
    }
}

void
PyTabWidget::closeTab(int index)
{
    if ( raiseIfNotMainThread("PyTabWidget.closeTab()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (pane) {
        pane->removeTab(index, true);
    }
}

QString
PyTabWidget::getTabLabel(int index) const
{
    TabWidget* pane = paneOrRaise();

    return pane ? pane->getTabLabel(index) : QString();
}

int
PyTabWidget::count()
{
    TabWidget* pane = paneOrRaise();

    return pane ? pane->count() : 0;
}

QWidget*
PyTabWidget::currentWidget()
{
    TabWidget* pane = paneOrRaise();
    PanelWidget* w = pane ? pane->currentWidget() : 0;

    if (!w) {
        return 0;
    }

    return w->getWidget();
}

void
PyTabWidget::setCurrentIndex(int index)
{
    if ( raiseIfNotMainThread("PyTabWidget.setCurrentIndex()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (pane) {
        pane->makeCurrentTab(index);
    }
}

int
PyTabWidget::getCurrentIndex() const
{
    TabWidget* pane = paneOrRaise();

    return pane ? pane->activeIndex() : -1;
}

PyTabWidget*
PyTabWidget::splitHorizontally()
{
    if ( raiseIfNotMainThread("PyTabWidget.splitHorizontally()") ) {
        return 0;
    }
    TabWidget* pane = paneOrRaise();
    TabWidget* ret = pane ? pane->splitHorizontally() : 0;

    if (ret) {
        return new PyTabWidget(ret);
    } else {
        return 0;
    }
}

PyTabWidget*
PyTabWidget::splitVertically()
{
    if ( raiseIfNotMainThread("PyTabWidget.splitVertically()") ) {
        return 0;
    }
    TabWidget* pane = paneOrRaise();
    TabWidget* ret = pane ? pane->splitVertically() : 0;

    if (ret) {
        return new PyTabWidget(ret);
    } else {
        return 0;
    }
}

void
PyTabWidget::closePane()
{
    if ( raiseIfNotMainThread("PyTabWidget.closePane()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (!pane) {
        return;
    }
    if (pane->getGui()->getPanes().size() == 1) {
        pane->getGui()->getApp()->appendPlainTextToScriptEditor( tr("Cannot close pane when this is the last one remaining.").toStdString() );

        return;
    }
    pane->closePane();
    pane->close();
}

void
PyTabWidget::floatPane()
{
    if ( raiseIfNotMainThread("PyTabWidget.floatPane()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (pane) {
        pane->floatPane();
    }
}

void
PyTabWidget::setNextTabCurrent()
{
    if ( raiseIfNotMainThread("PyTabWidget.setNextTabCurrent()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (pane) {
        pane->moveToNextTab();
    }
}

void
PyTabWidget::floatCurrentTab()
{
    if ( raiseIfNotMainThread("PyTabWidget.floatCurrentTab()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (pane) {
        pane->floatCurrentWidget();
    }
}

void
PyTabWidget::closeCurrentTab()
{
    if ( raiseIfNotMainThread("PyTabWidget.closeCurrentTab()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();

    if (pane) {
        pane->closeCurrentWidget();
    }
}

QString
PyTabWidget::getScriptName() const
{
    TabWidget* pane = paneOrRaise();

    return pane ? pane->objectName_mt_safe() : QString();
}

// The splitter that holds pane, or null if the pane fills its window (the central widget of the main window, which
// sits in a splitter with the toolbar, or the widget of a floating window).
static Splitter*
splitterOfPane(TabWidget* pane)
{
    if ( pane == pane->getGui()->getCentralWidget() ) {
        return 0;
    }

    return dynamic_cast<Splitter*>( pane->parentWidget() );
}

// The pane and its splitter, or null after setting RuntimeError
static Splitter*
splitterOrRaise(TabWidget* pane)
{
    Splitter* splitter = pane ? splitterOfPane(pane) : 0;

    if (pane && !splitter) {
        PyErr_SetString(PyExc_RuntimeError, "The pane is not in a splitter: it fills its window");
    }

    return splitter;
}

OrientationEnum
PyTabWidget::getSplitterOrientation() const
{
    Splitter* splitter = splitterOrRaise( paneOrRaise() );

    return (splitter && splitter->orientation() == Qt::Vertical) ? eOrientationVertical : eOrientationHorizontal;
}

std::list<int>
PyTabWidget::getSplitterSizes() const
{
    std::list<int> ret;
    Splitter* splitter = splitterOrRaise( paneOrRaise() );

    if (splitter) {
        const QList<int> sizes = splitter->sizes();
        ret.assign( sizes.begin(), sizes.end() );
    }

    return ret;
}

void
PyTabWidget::setSplitterSizes(const std::list<int>& sizes)
{
    if ( raiseIfNotMainThread("PyTabWidget.setSplitterSizes()") ) {
        return;
    }
    Splitter* splitter = splitterOrRaise( paneOrRaise() );
    if (!splitter) {
        return;
    }
    if ( (sizes.size() != 2) || (sizes.front() <= 0) || (sizes.back() <= 0) ) {
        PyErr_SetString(PyExc_ValueError, "a splitter has two sides, of positive sizes");

        return;
    }
    QList<int> qSizes;
    qSizes << sizes.front() << sizes.back();
    splitter->setSizes(qSizes);
}

bool
PyTabWidget::isFloating() const
{
    TabWidget* pane = paneOrRaise();

    return pane && dynamic_cast<FloatingWidget*>( pane->window() );
}

std::list<int>
PyTabWidget::getWindowGeometry() const
{
    std::list<int> ret;
    TabWidget* pane = paneOrRaise();

    if (pane) {
        const QWidget* window = pane->window();
        ret.push_back( window->x() );
        ret.push_back( window->y() );
        ret.push_back( window->width() );
        ret.push_back( window->height() );
    }

    return ret;
}

void
PyTabWidget::setWindowGeometry(int x,
                               int y,
                               int width,
                               int height)
{
    if ( raiseIfNotMainThread("PyTabWidget.setWindowGeometry()") ) {
        return;
    }
    TabWidget* pane = paneOrRaise();
    if (!pane) {
        return;
    }
    if ( (width <= 0) || (height <= 0) ) {
        PyErr_SetString(PyExc_ValueError, "the window size must be positive");

        return;
    }
    QWidget* window = pane->window();
    window->move(x, y);
    window->resize(width, height);
}

NATRON_PYTHON_NAMESPACE_EXIT
NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
NATRON_PYTHON_NAMESPACE_USING
#include "moc_PythonPanels.cpp"
