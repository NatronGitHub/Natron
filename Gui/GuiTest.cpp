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

#include "GuiTest.h"

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <algorithm>
#include <iostream>
#include <iterator>
#include <list>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <QtCore/QCoreApplication>
#include <QtCore/QEventLoop>
#include <QtCore/QPointer>
#include <QtCore/QStringList>
#include <QtCore/QTimer>
#include <QAction>
#include <QApplication>
#include <QCursor>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDrag>
#include <QDropEvent>
#include <QGraphicsView>
#include <QImage>
#include <QKeyEvent>
#include <QLabel>
#include <QKeySequence>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMimeData>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPushButton>
#include <QStyleHints>
#include <QTextEdit>
#include <QTreeWidget>
#include <QUndoStack>
#include <QWheelEvent>
#include <QWindow>

#include "Global/Enums.h"
#include "Global/GlobalDefines.h"

#include "Engine/AppManager.h"
#include "Engine/EffectInstance.h"
#include "Engine/GPURender.h"
#include "Engine/Node.h"
#include "Engine/Plugin.h"
#include "Engine/ViewerInstance.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"
#include "Engine/Settings.h"

#include "Gui/CurveEditor.h"
#include "Gui/CurveEditorUndoRedo.h"
#include "Gui/CurveGui.h"
#include "Gui/CurveWidget.h"
#include "Gui/DopeSheetEditor.h"
#include "Gui/DopeSheetView.h"
#include "Gui/Edge.h"
#include "Gui/Gui.h"
#include "Gui/GuiAppInstance.h"
#include "Gui/GuiApplicationManager.h" // isGuiTestNoFocus()
#include "Gui/NodeGraph.h"
#include "Gui/NodeGui.h"
#include "Gui/PanelWidget.h"
#include "Gui/ProgressPanel.h"
#include "Gui/ProgressTaskInfo.h"
#include "Gui/TimeLineGui.h"
#include "Gui/QtEnumConvert.h"
#include "Gui/SpinBox.h" // KnobSpinBox::endKeptEdits()
#include "Gui/ViewerGL.h"
#include "Gui/ViewerTab.h"

#define NATRON_GUI_TEST_PYTHON_MODULE_NAME "NatronGuiTest"

// QtGui's entry point for a mouse event of the window system (synchronous delivery), which QTest's mouse functions
// use (qtestmouse.h declares it, in Qt 5.15 and Qt 6): see penEvent()'s windowSystem argument.
Q_GUI_EXPORT void qt_handleMouseEvent(QWindow* window, const QPointF& local, const QPointF& global,
                                      Qt::MouseButtons state, Qt::MouseButton button, QEvent::Type type,
                                      Qt::KeyboardModifiers mods, int timestamp);
// and of a key event, which QTest's key functions use (qtestkeyboard.h declares it, in Qt 5.15 and Qt 6): see
// windowSystemKey()
Q_GUI_EXPORT void qt_handleKeyEvent(QWindow* window, QEvent::Type t, int k, Qt::KeyboardModifiers mods,
                                    const QString& text, bool autorep, ushort count);

NATRON_NAMESPACE_ENTER

namespace {
struct DialogRecord
{
    std::string type;
    std::string title;
    std::string text;
    std::string answer;
};

struct GuiTestState
{
    PyObject* answers; // the list of setDialogAnswers() (owned)
    std::vector<DialogRecord> dialogs;
    int unexpectedDialogs; // dialogs that the test did not answer
    Qt::MouseButtons pressedButtons;
    QPoint cursorPos; // global position of the last synthetic pen event (cursorPos())
    bool cursorPosSet; // false before the first pen event
    QPoint realPointerAtPenEvent; // with the real focus, where the real pointer was at the last pen event (cursorPos())
    QPointer<QWidget> hovered; // the widget of the last synthetic pen event (for Enter/Leave)
    QPointer<QWidget> focused; // the target of the last synthetic key event or press (for FocusIn/FocusOut)
    std::vector<QPointer<QWidget> > activated; // the widgets that got a synthetic WindowActivate (updateActivated())
    // the windows deactivated by setWindowActive(), each with the focus widget it had (it gets it back when activated)
    std::vector<std::pair<QPointer<QWidget>, QPointer<QWidget> > > deactivated;
    std::vector<QPointer<QWidget> > openedSubmenus; // submenus opened by a menu answer (not answered again)
    QPointer<QDrag> drag; // the drag of GuiTest::execDrag(), until it is dropped
    Qt::DropActions dragActions; // its supported actions (QDrag::supportedActions() is set by QDrag::exec() only)
    QPointer<QWidget> dragOver; // the widget the drag is over (for DragEnter/DragLeave)
    bool dragAccepted; // whether dragOver accepted the last DragEnter/DragMove (else it gets no Drop)
    int windowSystemTimestamp; // the timestamp of the last penEvent(windowSystem=True), in ms
    bool windowSystemDelivering; // penEvent(windowSystem=True) is delivering its event (isTestWindowSystemMouseEvent())
    int quitHoldMs; // see holdQuitAfterGuiClosing()
    bool quitHoldAfterProjectReset;

    GuiTestState()
        : answers(0)
        , dialogs()
        , unexpectedDialogs(0)
        , pressedButtons(Qt::NoButton)
        , cursorPos()
        , cursorPosSet(false)
        , hovered()
        , focused()
        , activated()
        , deactivated()
        , openedSubmenus()
        , drag()
        , dragActions(Qt::MoveAction)
        , dragOver()
        , dragAccepted(false)
        , windowSystemTimestamp(0)
        , windowSystemDelivering(false)
        , quitHoldMs(0)
        , quitHoldAfterProjectReset(false)
    {
    }
};

GuiTestState&
state()
{
    static GuiTestState s;

    return s;
}

// GuiTestState::windowSystemDelivering for the time of a delivery of penEvent(windowSystem=True), restored after it:
// the event may run an event loop (QMenu::exec()) in which the test sends events of its own
class WindowSystemDelivery
{
public:
    explicit WindowSystemDelivery(bool delivering)
        : _previous(state().windowSystemDelivering)
    {
        state().windowSystemDelivering = delivering;
    }

    ~WindowSystemDelivery()
    {
        state().windowSystemDelivering = _previous;
    }

    WindowSystemDelivery(const WindowSystemDelivery&) = delete;
    WindowSystemDelivery& operator=(const WindowSystemDelivery&) = delete;

private:
    const bool _previous;
};

struct ButtonName
{
    StandardButtonEnum button;
    const char* name;
};

const ButtonName buttonNames[] = {
    { eStandardButtonOk, "ok" },
    { eStandardButtonSave, "save" },
    { eStandardButtonSaveAll, "saveall" },
    { eStandardButtonOpen, "open" },
    { eStandardButtonYes, "yes" },
    { eStandardButtonYesToAll, "yestoall" },
    { eStandardButtonNo, "no" },
    { eStandardButtonNoToAll, "notoall" },
    { eStandardButtonAbort, "abort" },
    { eStandardButtonRetry, "retry" },
    { eStandardButtonIgnore, "ignore" },
    { eStandardButtonClose, "close" },
    { eStandardButtonCancel, "cancel" },
    { eStandardButtonDiscard, "discard" },
    { eStandardButtonHelp, "help" },
    { eStandardButtonApply, "apply" },
    { eStandardButtonReset, "reset" },
    { eStandardButtonRestoreDefaults, "restoredefaults" },
    { eStandardButtonEscape, "escape" },
    { eStandardButtonNoButton, "none" },
};

// The UTF-8 text of a Python str, empty if it can't be encoded (e.g. lone surrogates)
std::string
utf8(PyObject* str)
{
    const char* s = PyUnicode_AsUTF8(str);

    if (!s) {
        PyErr_Clear();

        return std::string();
    }

    return s;
}

bool
buttonFromName(const QString& name,
               StandardButtonEnum* b)
{
    const QString lower = name.trimmed().toLower();
    for (const ButtonName& n : buttonNames) {
        if ( lower == QString::fromUtf8(n.name) ) {
            *b = n.button;

            return true;
        }
    }

    return false;
}

// the dynamic property where setMessageBoxTitle() keeps the title of a QMessageBox
const char* const kMessageBoxTitleProperty = "_natron_messageBoxTitle";

void
recordDialog(const char* type,
             const QString& title,
             const QString& text,
             const std::string& answer)
{
    DialogRecord r;
    r.type = type;
    r.title = title.toStdString();
    r.text = text.toStdString();
    r.answer = answer;
    state().dialogs.push_back(r);
    if ( !answer.empty() ) {
        std::cout << "NatronGuiTest: " << type << " \"" << r.title << "\" answered " << answer << std::endl;
    }
}

// The text of a dialog, for the log: the text of a QMessageBox, else the texts of its labels
QString
dialogText(QWidget* dialog)
{
    QMessageBox* box = qobject_cast<QMessageBox*>(dialog);

    if (box) {
        return box->text();
    }
    QStringList texts;
    QList<QLabel*> labels = dialog->findChildren<QLabel*>();
    for (QLabel* l : labels) {
        if ( !l->text().isEmpty() ) {
            texts << l->text();
        }
    }
    QList<QTextEdit*> edits = dialog->findChildren<QTextEdit*>();
    for (QTextEdit* e : edits) {
        texts << e->toPlainText();
    }

    return texts.join( QLatin1Char('\n') );
}

// The next answer of setDialogAnswers(), as a new reference, or NULL if there is none. The GIL must be held.
PyObject*
popAnswer()
{
    PyObject* answers = state().answers;

    if ( !answers || (PyList_Size(answers) == 0) ) {
        return 0;
    }
    PyObject* answer = PyList_GetItem(answers, 0); // borrowed
    Py_INCREF(answer);
    PySequence_DelItem(answers, 0);

    return answer;
}

// A dialog or popup that the test did not answer: it is closed (rejecting is the safe answer, and the
// test must not block until its timeout), and the test fails.
void
rejectUnexpected(QWidget* window,
                 const QString& title,
                 const QString& text,
                 const std::string& reason)
{
    std::cout << "NatronGuiTest: FAIL: " << reason << " \"" << title.toStdString() << "\": "
              << text.toStdString().substr(0, 300) << std::endl;
    ++state().unexpectedDialogs;
    recordDialog( "unexpected", title, text, "reject" );
    if (!window) {
        return; // already deleted (e.g. a popup that its handler closed, then deleteLater())
    }
    QDialog* d = qobject_cast<QDialog*>(window);
    if (d) {
        d->reject();
    } else {
        window->close();
    }
}

bool findMenuItemByText(QMenu* menu, const QString& itemText, QList<QAction*>* path);

bool
usableMenuItem(const QAction* a)
{
    return !a->isSeparator() && a->isVisible() && a->isEnabled();
}

// Finds the item with that text (without '&') in the menu, or else in its submenus (breadth first: the
// first match wins), or else the item at that path ("Other/Dot": the item texts separated by '/'):
// *path is the submenu items to open, then the item.
bool
findMenuItem(QMenu* menu,
             const QString& itemText,
             QList<QAction*>* path)
{
    if ( findMenuItemByText(menu, itemText, path) ) {
        return true;
    }
    const QStringList parts = itemText.split( QLatin1Char('/') );
    if (parts.size() < 2) {
        return false;
    }
    path->clear();
    QMenu* m = menu;
    for (int i = 0; i < parts.size(); ++i) {
        QAction* found = 0;
        for (QAction* a : m ? m->actions() : QList<QAction*>()) {
            if ( usableMenuItem(a) && (a->text().remove( QLatin1Char('&') ) == parts[i]) ) {
                found = a;
                break;
            }
        }
        if (!found) {
            return false;
        }
        path->push_back(found);
        m = found->menu();
    }

    return true;
}

bool
findMenuItemByText(QMenu* menu,
                   const QString& itemText,
                   QList<QAction*>* path)
{
    QList<QList<QAction*> > queue;

    for (QAction* a : menu->actions()) {
        queue.push_back( QList<QAction*>() << a );
    }
    while ( !queue.isEmpty() ) {
        const QList<QAction*> p = queue.takeFirst();
        QAction* a = p.back();
        if ( !usableMenuItem(a) ) {
            continue;
        }
        if ( a->text().remove( QLatin1Char('&') ) == itemText ) {
            *path = p;

            return true;
        }
        if ( a->menu() && (p.size() < 8) ) {
            for (QAction* sub : a->menu()->actions()) {
                queue.push_back( QList<QAction*>(p) << sub );
            }
        }
    }

    return false;
}

// A modal dialog, or a popup (a menu), is shown. They are shown as usual, so that the tests run the real
// code, and the next answer of setDialogAnswers() answers them:
// - a button name ("ok", "yes"...) clicks that standard button of a dialog;
// - for a menu, the text of the item to trigger, in the menu or its submenus, or its path ("Other/Dot");
// - a callable is called with (title, text, className): it may return one of the above, or None if it
//   handled the window itself (e.g. through PySide's QApplication.activeModalWidget()).
// A window that the test does not answer is unexpected: it is closed, and the test fails.
void
handleWindow(QWidget* window)
{
    if (!window) {
        return;
    }
    std::vector<QPointer<QWidget> >& submenus = state().openedSubmenus;
    for (std::vector<QPointer<QWidget> >::iterator it = submenus.begin(); it != submenus.end(); ) {
        if ( !it->data() ) {
            it = submenus.erase(it);
        } else if (it->data() == window) {
            submenus.erase(it);

            return; // a submenu opened by the answer of its parent menu
        } else {
            ++it;
        }
    }
    if ( !window->isVisible() ) {
        return;
    }
    const bool isMenu = (window->windowType() == Qt::Popup);
    // the title that setMessageBoxTitle() kept (a QMessageBox has none on macOS), else the window's
    const QVariant requestedTitle = window->property(kMessageBoxTitleProperty);
    const QString title = requestedTitle.isValid() ? requestedTitle.toString() : window->windowTitle();
    const QString text = isMenu ? QString::fromUtf8( window->metaObject()->className() ) : dialogText(window);
    std::string answer;
    // a handler may process the events (e.g. waitIdle()), which can delete the window: a non-modal popup that it
    // closed, such as the keyframe fields of the Curve Editor, deletes itself later
    QPointer<QWidget> guard(window);
    {
        PythonGILLocker pgl;
        PyObject* a = popAnswer();
        if (!a) {
            rejectUnexpected(window, title, text, isMenu ? "unexpected menu" : "unexpected dialog");

            return;
        }
        if ( PyCallable_Check(a) ) {
            PyObject* r = PyObject_CallFunction( a, "sss", title.toStdString().c_str(), text.toStdString().c_str(),
                                                 window->metaObject()->className() );
            Py_DECREF(a);
            if (!r) {
                PyErr_Print();
                rejectUnexpected(guard.data(), title, text, "the dialog handler raised an exception for");

                return;
            }
            if (r == Py_None) {
                Py_DECREF(r);
                recordDialog( isMenu ? "menu" : "dialog", title, text, "handler" );

                return; // the handler answered it
            }
            if ( PyUnicode_Check(r) ) {
                answer = utf8(r);
            }
            Py_DECREF(r);
        } else if ( PyUnicode_Check(a) ) {
            answer = utf8(a);
            Py_DECREF(a);
        } else {
            Py_DECREF(a);
        }
    }
    if ( !guard || !window->isVisible() ) {
        return; // the handler closed it
    }
    if (isMenu) {
        QMenu* menu = qobject_cast<QMenu*>(window);
        QList<QAction*> path;
        if ( !menu || !findMenuItem(menu, QString::fromUtf8( answer.c_str() ), &path) ) {
            rejectUnexpected(window, title, text, menu ? ( "no item \"" + answer + "\" in the menu" ) :
                             ( "a popup that is not a menu (answer it with a callable), answer \"" + answer + "\"," ) );

            return;
        }
        recordDialog("menu", title, text, answer);
        // as the user does: make each item active and press Return, which opens a submenu, or
        // triggers the item and sets the action that QMenu::exec() returns
        for (QAction* action : path) {
            if ( !menu || !menu->isVisible() ) {
                break;
            }
            menu->setActiveAction(action);
            QKeyEvent press(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
            QCoreApplication::sendEvent(menu, &press);
            menu = action->menu(); // the submenu, now shown (its own Show event finds it hidden)
            if (menu) {
                state().openedSubmenus.push_back( QPointer<QWidget>(menu) );
            }
        }

        return;
    }
    StandardButtonEnum button;
    QDialogButtonBox* buttonBox = window->findChild<QDialogButtonBox*>();
    QPushButton* pushButton = ( buttonBox && buttonFromName(QString::fromUtf8( answer.c_str() ), &button) ) ?
                              buttonBox->button( (QDialogButtonBox::StandardButton)QtEnumConvert::toQtStandardButton(button) ) : 0;
    if (!pushButton) {
        rejectUnexpected(window, title, text, "no button \"" + answer + "\" in the dialog");

        return;
    }
    recordDialog("dialog", title, text, answer);
    pushButton->click();
}

// Calls handleWindow() when a modal window or a popup is shown, once its event loop runs.
class ModalDialogWatcher
    : public QObject
{
public:
    ModalDialogWatcher(QObject* parent)
        : QObject(parent)
    {
    }

    virtual bool eventFilter(QObject* watched,
                             QEvent* event) OVERRIDE FINAL
    {
        if ( event->type() == QEvent::Show ) {
            QWidget* w = qobject_cast<QWidget*>(watched);
            if ( w && w->isWindow() &&
                 ( (w->windowModality() != Qt::NonModal) || (w->windowType() == Qt::Popup) ) ) {
                QPointer<QWidget> window(w);
                QTimer::singleShot(0, this, [window]() {
                    handleWindow( window.data() );
                });
            }
        }

        return QObject::eventFilter(watched, event);
    }
};

Gui*
getGui()
{
    GuiAppInstancePtr app = std::dynamic_pointer_cast<GuiAppInstance>( appPTR->getTopLevelInstance() );

    return app ? app->getGui() : 0;
}

// The viewer whose node has that script name, or NULL
ViewerGL*
lookupViewer(const char* name)
{
    Gui* gui = getGui();

    if (gui) {
        const std::list<ViewerTab*>& viewers = gui->getViewersList();
        for (std::list<ViewerTab*>::const_iterator it = viewers.begin(); it != viewers.end(); ++it) {
            ViewerInstance* viewer = (*it)->getInternalNode();
            if ( viewer && (viewer->getNode()->getScriptName_mt_safe() == name) ) {
                return (*it)->getViewer();
            }
        }
    }

    return 0;
}

// Sets a Python exception and returns 0 if there is no viewer with that node name.
ViewerGL*
findViewer(const char* name)
{
    ViewerGL* gl = lookupViewer(name);

    if (!gl) {
        PyErr_Format(PyExc_ValueError, "no viewer named %s", name);
    }

    return gl;
}

// The widget with that objectName, the visible one first
QWidget*
lookupWidget(const char* name)
{
    const QString objectName = QString::fromUtf8(name);
    QWidget* found = 0;
    QList<QWidget*> widgets = QApplication::allWidgets();
    for (QWidget* w : widgets) {
        if (w->objectName() == objectName) {
            if ( w->isVisible() ) {
                return w;
            }
            if (!found) {
                found = w;
            }
        }
    }

    return found;
}

QWidget* lookupAnimationPanelWidget(const std::string& name);

// The target of an event: a viewer (by node name), the node graph of the project ("NodeGraph" or its
// objectName "nodeGraph"), the curve view of the Curve Editor ("curveEditor") or the keyframe view of the
// Dope Sheet ("dopeSheetEditor"), or any widget by its objectName (e.g. a node settings panel or a node
// group's graph). Sets a Python exception and returns NULL if there is none.
QWidget*
findTarget(const char* name)
{
    const std::string n(name);

    if ( (n == "NodeGraph") || (n == kNodeGraphObjectName) ) {
        Gui* gui = getGui();
        if ( gui && gui->getNodeGraph() ) {
            return gui->getNodeGraph();
        }
        PyErr_SetString(PyExc_ValueError, "no node graph");

        return 0;
    }
    ViewerGL* gl = lookupViewer(name);
    if (gl) {
        return gl;
    }
    QWidget* panelWidget = lookupAnimationPanelWidget(n);
    if (panelWidget) {
        return panelWidget;
    }
    QWidget* w = lookupWidget(name);
    if (!w) {
        PyErr_Format(PyExc_ValueError, "no viewer or widget named %s", name);
    }

    return w;
}

bool
parseModifiers(const char* str,
               Qt::KeyboardModifiers* mods)
{
    *mods = Qt::NoModifier;
    const QStringList parts = QString::fromUtf8(str).split( QLatin1Char('+') );
    for (const QString& p : parts) {
        const QString m = p.trimmed().toLower();
        if ( m.isEmpty() ) {
            continue;
        } else if ( m == QString::fromUtf8("shift") ) {
            *mods |= Qt::ShiftModifier;
        } else if ( ( m == QString::fromUtf8("ctrl") ) || ( m == QString::fromUtf8("control") ) ) {
            *mods |= Qt::ControlModifier;
        } else if ( m == QString::fromUtf8("alt") ) {
            *mods |= Qt::AltModifier;
        } else if ( m == QString::fromUtf8("meta") ) {
            *mods |= Qt::MetaModifier;
        } else {
            PyErr_Format(PyExc_ValueError, "unknown modifier %s", m.toStdString().c_str());

            return false;
        }
    }

    return true;
}

bool
parseButton(const char* str,
            Qt::MouseButton* button)
{
    const std::string b(str);

    if (b == "left") {
        *button = Qt::LeftButton;
    } else if (b == "middle") {
        *button = Qt::MiddleButton;
    } else if (b == "right") {
        *button = Qt::RightButton;
    } else if (b == "none") {
        *button = Qt::NoButton;
    } else {
        PyErr_Format(PyExc_ValueError, "unknown button %s (left, middle, right or none)", str);

        return false;
    }

    return true;
}

// ----------------------------------------------------------------- Python functions

PyObject*
py_waitIdle(PyObject* /*self*/,
            PyObject* args,
            PyObject* kwds)
{
    static const char* kwlist[] = { "timeout", "settle", 0 };
    double timeout = 30.;
    double settle = 0.2;

    if ( !PyArg_ParseTupleAndKeywords(args, kwds, "|dd", const_cast<char**>(kwlist), &timeout, &settle) ) {
        return 0;
    }
    AppInstancePtr app = appPTR->getTopLevelInstance();
    if (!app) {
        PyErr_SetString(PyExc_RuntimeError, "no project");

        return 0;
    }
    bool ok;
    // The renders may need the GIL (expressions, Python callbacks): release it while waiting.
    Py_BEGIN_ALLOW_THREADS
    ok = app->waitForRenders( (int)(timeout * 1000.), (int)(settle * 1000.) );
    Py_END_ALLOW_THREADS

    return PyBool_FromLong(ok);
}

// ----- renders held on the nodes created (holdRenderingOfNewNodes()) -----
// While held, each node created holds a RenderingFlagSetter, as during a render of it: the values that a plug-in sets
// are queued until the hold is released (Knob<T>::setValue(), EffectInstance::canSetValue()).
struct HeldRenders
{
    bool hold = false;
    std::list<std::shared_ptr<RenderingFlagSetter> > setters;
};

HeldRenders&
heldRenders()
{
    static HeldRenders held;

    return held;
}

PyObject*
py_holdRenderingOfNewNodes(PyObject* /*self*/,
                           PyObject* args)
{
    int hold = 0;
    if ( !PyArg_ParseTuple(args, "p", &hold) ) {
        return NULL;
    }
    heldRenders().hold = hold;
    if (!hold) {
        heldRenders().setters.clear(); // the nodes then apply their queued values (Node::dequeueActions())
    }
    Py_RETURN_NONE;
}

PyObject*
py_holdRenderingOf(PyObject* /*self*/,
                   PyObject* args)
{
    const char* name = 0;
    if ( !PyArg_ParseTuple(args, "s", &name) ) {
        return NULL;
    }
    Gui* gui = getGui();
    const NodePtr node = gui ? gui->getApp()->getProject()->getNodeByFullySpecifiedName(name) : NodePtr();
    if (!node) {
        PyErr_Format(PyExc_ValueError, "no node named %s", name);

        return NULL;
    }
    heldRenders().setters.push_back( std::make_shared<RenderingFlagSetter>(node) );
    Py_RETURN_NONE;
}

// Sets a message on the node, then clears it as EffectInstance::clearPersistentMessage() does, with another message
// set as soon as the first is cleared, as when a render of the node sets one meanwhile (by a direct connection to
// Node::persistentMessageChanged(), which the clear emits before it returns). Returns the message of the node then.
PyObject*
py_clearPersistentMessageSetAgain(PyObject* /*self*/,
                                  PyObject* args)
{
    const char* name = 0;
    const char* first = 0;
    const char* again = 0;
    if ( !PyArg_ParseTuple(args, "sss", &name, &first, &again) ) {
        return NULL;
    }
    Gui* gui = getGui();
    const NodePtr node = gui ? gui->getApp()->getProject()->getNodeByFullySpecifiedName(name) : NodePtr();
    if (!node) {
        PyErr_Format(PyExc_ValueError, "no node named %s", name);

        return NULL;
    }
    node->setPersistentMessage( eMessageTypeError, std::string(first) );
    const std::string againMessage(again);
    Node* nodePtr = node.get();
    bool setAgain = false;
    const auto setAgainOnClear = [nodePtr, againMessage, &setAgain]() {
        if ( !setAgain && !nodePtr->hasPersistentMessage() ) {
            setAgain = true;
            nodePtr->setPersistentMessage(eMessageTypeError, againMessage);
        }
    };
    const QMetaObject::Connection connection = QObject::connect(nodePtr, &Node::persistentMessageChanged, nodePtr,
                                                                setAgainOnClear, Qt::DirectConnection);
    node->getEffectInstance()->clearPersistentMessage(false);
    QObject::disconnect(connection);
    QString message;
    int type = 0;
    node->getPersistentMessage(&message, &type, false);

    return PyUnicode_FromString( message.toUtf8().constData() );
}

// The persistent message of the node (of its Read or Write node, for a decoder or an encoder), "" if none
PyObject*
py_persistentMessage(PyObject* /*self*/,
                     PyObject* args)
{
    const char* name = 0;
    if ( !PyArg_ParseTuple(args, "s", &name) ) {
        return NULL;
    }
    Gui* gui = getGui();
    const NodePtr node = gui ? gui->getApp()->getProject()->getNodeByFullySpecifiedName(name) : NodePtr();
    if (!node) {
        PyErr_Format(PyExc_ValueError, "no node named %s", name);

        return NULL;
    }
    QString message;
    int type = 0;
    node->getPersistentMessage(&message, &type, false);

    return PyUnicode_FromString( message.toUtf8().constData() );
}

// neatRenderPending(nodeName): whether the neat render of the last paint stroke of the RotoPaint node of that fully
// qualified name is asked for or running (RotoContext::evaluateNeatStrokeRender()): False once its pen-up is done,
// which waits for it, and leaves none asked for when no viewer renders the node
PyObject*
py_neatRenderPending(PyObject* /*self*/,
                     PyObject* args)
{
    const char* name = 0;
    if ( !PyArg_ParseTuple(args, "s", &name) ) {
        return NULL;
    }
    Gui* gui = getGui();
    const NodePtr node = gui ? gui->getApp()->getProject()->getNodeByFullySpecifiedName(name) : NodePtr();
    const RotoContextPtr context = node ? node->getRotoContext() : RotoContextPtr();
    if (!context) {
        PyErr_Format(PyExc_ValueError, "no Roto or RotoPaint node named %s", name);

        return NULL;
    }

    return PyBool_FromLong( context->mustDoNeatRender() || context->isDoingNeatRender() );
}

PyObject*
py_isRendering(PyObject* /*self*/,
               PyObject* /*args*/)
{
    return PyBool_FromLong( appPTR->hasRenderInProgress() );
}

// restartRenderTask(nodeName): the Restart button of the Progress panel task of the render of the node of that fully
// qualified name, which must have one (ValueError otherwise)
PyObject*
py_restartRenderTask(PyObject* /*self*/,
                     PyObject* args)
{
    const char* nodeName = 0;

    if ( !PyArg_ParseTuple(args, "s", &nodeName) ) {
        return 0;
    }
    GuiAppInstancePtr app = std::dynamic_pointer_cast<GuiAppInstance>( appPTR->getTopLevelInstance() );
    NodePtr node = app ? app->getNodeByFullySpecifiedName(nodeName) : NodePtr();
    ProgressTaskInfoPtr task = ( node && app->getGui() ) ? app->getGui()->getProgressPanel()->getTask(node) : ProgressTaskInfoPtr();
    if (!task) {
        PyErr_Format(PyExc_ValueError, "no render task of a node named %s in the Progress panel", nodeName);

        return 0;
    }
    task->restartTask();
    Py_RETURN_NONE;
}

// renderTaskMessage(nodeName): the Task column of the Progress panel task of the render of the node of that fully
// qualified name (the file that it writes), which must have one (ValueError otherwise)
PyObject*
py_renderTaskMessage(PyObject* /*self*/,
                     PyObject* args)
{
    const char* nodeName = 0;

    if ( !PyArg_ParseTuple(args, "s", &nodeName) ) {
        return 0;
    }
    GuiAppInstancePtr app = std::dynamic_pointer_cast<GuiAppInstance>( appPTR->getTopLevelInstance() );
    NodePtr node = app ? app->getNodeByFullySpecifiedName(nodeName) : NodePtr();
    ProgressTaskInfoPtr task = ( node && app->getGui() ) ? app->getGui()->getProgressPanel()->getTask(node) : ProgressTaskInfoPtr();
    if (!task) {
        PyErr_Format(PyExc_ValueError, "no render task of a node named %s in the Progress panel", nodeName);

        return 0;
    }

    return PyUnicode_FromString( task->getMessage().toUtf8().constData() );
}

// ----- timeline keyframe marks (#1955) -----
PyObject*
py_getTimelineKeyframes(PyObject* /*self*/,
                        PyObject* /*args*/)
{
    std::list<SequenceTime> keys;
    GuiAppInstancePtr app = std::dynamic_pointer_cast<GuiAppInstance>( appPTR->getTopLevelInstance() );

    if (app) {
        app->getKeyframes(&keys);
    }
    PyObject* list = PyList_New(0);
    if (!list) {
        return 0;
    }
    for (std::list<SequenceTime>::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        PyObject* t = PyLong_FromLong(*it);
        if ( !t || (PyList_Append(list, t) < 0) ) {
            Py_XDECREF(t);
            Py_DECREF(list);

            return 0;
        }
        Py_DECREF(t);
    }

    return list;
}
// ----- end of the timeline keyframe marks -----

// ----------------------------------------------------------------- Curve Editor, Dope Sheet, timeline

QWidget* penEventWidget(const char* targetName, double x, double y, QPointF* pos, QWidget** target);

// The widget of an animation panel by the tab script name of the panel: "curveEditor" is the curve view of
// the Curve Editor, "dopeSheetEditor" the keyframe view of the Dope Sheet, or NULL
QWidget*
lookupAnimationPanelWidget(const std::string& name)
{
    Gui* gui = getGui();

    if (!gui) {
        return 0;
    }
    if ( (name == kCurveEditorObjectName) && gui->getCurveEditor() ) {
        return gui->getCurveEditor()->getCurveWidget();
    }
    if ( (name == kDopeSheetEditorObjectName) && gui->getDopeSheetEditor() ) {
        return gui->getDopeSheetEditor()->findChild<DopeSheetView*>();
    }

    return 0;
}

// Whether a pen event target name is one of the documented names of the curves of the Curve Editor, the
// keyframes of the Dope Sheet or a timeline (see penEvent()), which take their own coordinates. The same
// widget found by another object name (e.g. one that a test gave it) takes widget coordinates, as any widget.
bool
isAnimationTargetName(const std::string& name)
{
    return (name == kCurveEditorObjectName) || (name == "CurveEditorCurves") ||
           (name.compare(0, 17, "ParametricCurves.") == 0) || // the curves of a parametric parameter (KnobGuiParametric)
           (name == kDopeSheetEditorObjectName) || (name == "DopeSheetView") || (name == "TimeLine");
}

// The position in the widget that gets the mouse events of the target coordinates (x, y) of an animation
// widget: the curve coordinates (time, value) for a curve view, the time and the widget y for the Dope
// Sheet view and the timeline (when targetName is one of their names, see isAnimationTargetName()), the
// coordinates in the viewport for a tree or a list (QAbstractItemView). Returns that widget, or NULL if w is
// none of these.
QWidget*
animationPenEventWidget(QWidget* w,
                        const std::string& targetName,
                        double x,
                        double y,
                        QPointF* pos)
{
    QAbstractItemView* view = qobject_cast<QAbstractItemView*>(w);
    if (view) {
        *pos = QPointF(x, y);

        return view->viewport();
    }
    if ( !isAnimationTargetName(targetName) ) {
        return 0;
    }
    CurveWidget* curves = qobject_cast<CurveWidget*>(w);

    if (curves) {
        double wx = x, wy = y;
        curves->toWidgetCoordinates(&wx, &wy);
        *pos = QPointF(wx, wy);

        return curves;
    }
    DopeSheetView* dopeSheet = qobject_cast<DopeSheetView*>(w);
    if (dopeSheet) {
        double wx = x, wy = 0.;
        dopeSheet->toWidgetCoordinates(&wx, &wy);
        *pos = QPointF(wx, y);

        return dopeSheet;
    }
    TimeLineGui* timeline = qobject_cast<TimeLineGui*>(w);
    if (timeline) {
        *pos = QPointF(timeline->toWidget(x), y);

        return timeline;
    }

    return 0;
}

// The item of a tree at that path of item texts ("Transform1/translate/x"), or NULL
QTreeWidgetItem*
findTreeItem(QTreeWidget* tree,
             const QString& path)
{
    const QStringList parts = path.split( QLatin1Char('/') );
    QTreeWidgetItem* item = 0;

    for (const QString& part : parts) {
        const int n = item ? item->childCount() : tree->topLevelItemCount();
        QTreeWidgetItem* found = 0;
        for (int i = 0; i < n && !found; ++i) {
            QTreeWidgetItem* child = item ? item->child(i) : tree->topLevelItem(i);
            if ( !child->isHidden() && (child->text(0) == part) ) {
                found = child;
            }
        }
        if (!found) {
            return 0;
        }
        item = found;
    }

    return item;
}

PyObject*
py_getTreeItemPosition(PyObject* /*self*/,
                       PyObject* args)
{
    const char* targetName = 0;
    const char* path = 0;

    if ( !PyArg_ParseTuple(args, "ss", &targetName, &path) ) {
        return 0;
    }
    QWidget* w = findTarget(targetName);
    if (!w) {
        return 0;
    }
    QTreeWidget* tree = qobject_cast<QTreeWidget*>(w);
    if (!tree) {
        PyErr_Format(PyExc_ValueError, "%s is not a tree", targetName);

        return 0;
    }
    QTreeWidgetItem* item = findTreeItem( tree, QString::fromUtf8(path) );
    if (!item) {
        PyErr_Format(PyExc_ValueError, "no visible item %s in %s", path, targetName);

        return 0;
    }
    // as the user scrolls to the item: its parents are expanded and it is in the viewport
    for (QTreeWidgetItem* p = item->parent(); p; p = p->parent()) {
        p->setExpanded(true);
    }
    tree->scrollToItem(item);
    const QRect r = tree->visualItemRect(item);

    return Py_BuildValue( "(dd)", (double)r.center().x(), (double)r.center().y() );
}

// The undo stack of a node's settings panel (the node, an Effect or its fully qualified name) or of a panel
// (its tab script name: "nodeGraph", "curveEditor", "dopeSheetEditor"). Sets a Python exception and returns
// NULL if there is none.
QUndoStack*
findUndoStack(PyObject* target)
{
    Gui* gui = getGui();

    if (!gui) {
        PyErr_SetString(PyExc_RuntimeError, "no GUI");

        return 0;
    }
    std::string name;
    if ( PyUnicode_Check(target) ) {
        name = utf8(target);
    } else {
        // an Effect: its script name, prefixed by the names of the groups that contain it ("Group1.Blur1")
        PyObject* obj = target;
        Py_INCREF(obj);
        while ( obj && PyObject_HasAttrString(obj, "getScriptName") ) {
            PyObject* r = PyObject_CallMethod(obj, "getScriptName", 0);
            if ( !r || !PyUnicode_Check(r) ) {
                Py_XDECREF(r);
                break;
            }
            name = name.empty() ? utf8(r) : utf8(r) + "." + name;
            Py_DECREF(r);
            PyObject* group = PyObject_HasAttrString(obj, "getContainerGroup") ? PyObject_CallMethod(obj, "getContainerGroup", 0) : 0;
            Py_DECREF(obj);
            obj = group; // the App (top level) has no script name
        }
        Py_XDECREF(obj);
        PyErr_Clear();
        if ( name.empty() ) {
            PyErr_SetString(PyExc_TypeError, "getUndoStack(): the target is a node (an Effect or its name) or a panel name");

            return 0;
        }
    }
    PanelWidget* panel = 0;
    if ( (name == kNodeGraphObjectName) || (name == "NodeGraph") ) {
        panel = gui->getNodeGraph();
    } else if (name == kCurveEditorObjectName) {
        panel = gui->getCurveEditor();
    } else if (name == kDopeSheetEditorObjectName) {
        panel = gui->getDopeSheetEditor();
    }
    if (panel) {
        return panel->getUndoStack();
    }
    NodePtr node = gui->getApp()->getProject()->getNodeByFullySpecifiedName(name);
    NodeGuiPtr nodeGui = node ? std::dynamic_pointer_cast<NodeGui>( node->getNodeGui() ) : NodeGuiPtr();
    QUndoStackPtr stack = nodeGui ? nodeGui->getUndoStack() : QUndoStackPtr();
    if (!stack) {
        PyErr_Format(PyExc_ValueError, "no node or panel named %s", name.c_str());

        return 0;
    }

    return stack.get();
}

PyObject*
py_getUndoStack(PyObject* /*self*/,
                PyObject* args)
{
    PyObject* target = 0;

    if ( !PyArg_ParseTuple(args, "O", &target) ) {
        return 0;
    }
    QUndoStack* stack = findUndoStack(target);
    if (!stack) {
        return 0;
    }
    PyObject* commands = PyList_New(0);
    if (!commands) {
        return 0;
    }
    for (int i = 0; i < stack->count(); ++i) {
        PyObject* text = PyUnicode_FromString( stack->text(i).toStdString().c_str() );
        if ( !text || (PyList_Append(commands, text) < 0) ) {
            Py_XDECREF(text);
            Py_DECREF(commands);

            return 0;
        }
        Py_DECREF(text);
    }
    PyObject* ret = Py_BuildValue( "{s:i,s:O}", "index", stack->index(), "commands", commands );
    Py_DECREF(commands);

    return ret;
}

// The flags of a plug-in that Preferences > Plug-ins edits
PyObject*
py_getPluginFlags(PyObject* /*self*/,
                  PyObject* args)
{
    const char* pluginID = 0;
    int majorVersion = -1;

    if ( !PyArg_ParseTuple(args, "s|i", &pluginID, &majorVersion) ) {
        return 0;
    }
    Plugin* plugin = 0;
    try {
        plugin = appPTR->getPluginBinary(QString::fromUtf8(pluginID), majorVersion, -1, false);
    } catch (const std::exception&) {
        plugin = 0;
    }
    if (!plugin) {
        PyErr_Format(PyExc_ValueError, "no plug-in %s", pluginID);

        return 0;
    }
    PyObject* gpu = PyDict_New();
    PyObject* gpuSupported = PyDict_New();
    if (!gpu || !gpuSupported) {
        Py_XDECREF(gpu);
        Py_XDECREF(gpuSupported);

        return 0;
    }
    for (GPUApi api : gpuApis()) {
        if ( (PyDict_SetItemString(gpu, gpuApiName(api), plugin->isGPUApiEnabled(api) ? Py_True : Py_False) < 0) ||
             (PyDict_SetItemString(gpuSupported, gpuApiName(api), (plugin->getGPUSupport(api) != GPUSupport::None) ? Py_True : Py_False) < 0) ) {
            Py_DECREF(gpu);
            Py_DECREF(gpuSupported);

            return 0;
        }
    }
    const std::string version = std::to_string( plugin->getMajorVersion() ) + "." + std::to_string( plugin->getMinorVersion() );
    PyObject* ret = Py_BuildValue( "{s:s,s:O,s:O,s:O,s:O,s:O,s:O}",
                                   "version", version.c_str(),
                                   "activated", plugin->isActivated() ? Py_True : Py_False,
                                   "renderScale", plugin->isRenderScaleEnabled() ? Py_True : Py_False,
                                   "multiThreading", plugin->isMultiThreadingEnabled() ? Py_True : Py_False,
                                   "deprecated", plugin->getIsDeprecated() ? Py_True : Py_False,
                                   "gpu", gpu,
                                   "gpuSupported", gpuSupported );
    Py_DECREF(gpu);
    Py_DECREF(gpuSupported);

    return ret;
}

PyObject*
py_getWidgetPosition(PyObject* /*self*/,
                     PyObject* args)
{
    const char* targetName = 0;
    double x = 0., y = 0.;

    if ( !PyArg_ParseTuple(args, "sdd", &targetName, &x, &y) ) {
        return 0;
    }
    QPointF pos;
    QWidget* target = 0;
    QWidget* w = penEventWidget(targetName, x, y, &pos, &target);
    if (!w) {
        return 0;
    }
    const QPointF inTarget = target->mapFromGlobal( w->mapToGlobal( pos.toPoint() ) );

    return Py_BuildValue( "(ddii)", inTarget.x(), inTarget.y(), target->width(), target->height() );
}

PyObject*
py_getTimelineCachedFrames(PyObject* /*self*/,
                           PyObject* args)
{
    const char* viewerName = "Viewer1";

    if ( !PyArg_ParseTuple(args, "|s", &viewerName) ) {
        return 0;
    }
    ViewerGL* gl = findViewer(viewerName);
    if (!gl) {
        return 0;
    }
    TimeLineGui* timeline = gl->getViewerTab()->findChild<TimeLineGui*>();
    if (!timeline) {
        PyErr_Format(PyExc_ValueError, "the viewer %s has no timeline", viewerName);

        return 0;
    }
    const std::list<SequenceTime> frames = timeline->getCachedFrames();
    PyObject* list = PyList_New(0);
    if (!list) {
        return 0;
    }
    for (std::list<SequenceTime>::const_iterator it = frames.begin(); it != frames.end(); ++it) {
        PyObject* f = PyLong_FromLong(*it);
        if ( !f || (PyList_Append(list, f) < 0) ) {
            Py_XDECREF(f);
            Py_DECREF(list);

            return 0;
        }
        Py_DECREF(f);
    }

    return list;
}

PyObject*
py_getCurveEditorSelection(PyObject* /*self*/,
                           PyObject* /*args*/)
{
    Gui* gui = getGui();
    CurveWidget* curves = ( gui && gui->getCurveEditor() ) ? gui->getCurveEditor()->getCurveWidget() : 0;

    if (!curves) {
        PyErr_SetString(PyExc_RuntimeError, "no Curve Editor");

        return 0;
    }
    PyObject* list = PyList_New(0);
    if (!list) {
        return 0;
    }
    const SelectedKeys& keys = curves->getSelectedKeyFrames();
    for (SelectedKeys::const_iterator it = keys.begin(); it != keys.end(); ++it) {
        for (std::list<KeyPtr>::const_iterator k = it->second.begin(); k != it->second.end(); ++k) {
            const SelectedKey& key = **k;
            PyObject* d = Py_BuildValue( "{s:s,s:d,s:d,s:(dd),s:(dd)}",
                                         "curve", it->first->getName().toStdString().c_str(),
                                         "time", key.key.getTime(),
                                         "value", it->first->getKeyFrameDisplayValue(key.key),
                                         "leftTangent", key.leftTan.first, key.leftTan.second,
                                         "rightTangent", key.rightTan.first, key.rightTan.second );
            if ( !d || (PyList_Append(list, d) < 0) ) {
                Py_XDECREF(d);
                Py_DECREF(list);

                return 0;
            }
            Py_DECREF(d);
        }
    }

    return list;
}

PyObject*
py_getDopeSheetClip(PyObject* /*self*/,
                    PyObject* args)
{
    const char* nodeName = 0;

    if ( !PyArg_ParseTuple(args, "s", &nodeName) ) {
        return 0;
    }
    Gui* gui = getGui();
    DopeSheetView* view = gui && gui->getDopeSheetEditor() ? gui->getDopeSheetEditor()->findChild<DopeSheetView*>() : 0;
    if (!view) {
        PyErr_SetString(PyExc_RuntimeError, "no Dope Sheet");

        return 0;
    }
    NodePtr node = gui->getApp()->getProject()->getNodeByFullySpecifiedName(nodeName);
    if (!node) {
        PyErr_Format(PyExc_ValueError, "no node named %s", nodeName);

        return 0;
    }
    double first, last;
    if ( !view->getClipRange(node, &first, &last) ) {
        Py_RETURN_NONE;
    }

    return Py_BuildValue("(dd)", first, last);
}

PyObject*
py_getDopeSheetSelectionCount(PyObject* /*self*/,
                              PyObject* /*args*/)
{
    Gui* gui = getGui();
    DopeSheetView* view = gui && gui->getDopeSheetEditor() ? gui->getDopeSheetEditor()->findChild<DopeSheetView*>() : 0;
    if (!view) {
        PyErr_SetString(PyExc_RuntimeError, "no Dope Sheet");

        return 0;
    }

    return PyLong_FromLong( view->getSelectedKeyframesCount() );
}

// ----------------------------------------------------------------- end of Curve Editor, Dope Sheet, timeline

// The widget that receives the mouse events of a pen event target (see findTarget()), and the position in
// that widget of the target coordinates: canvas coordinates for a viewer, node graph coordinates for a node graph
// (a QGraphicsView), widget coordinates for another widget. *target is the target itself.
QWidget*
penEventWidget(const char* targetName,
               double x,
               double y,
               QPointF* pos,
               QWidget** target)
{
    QWidget* w = findTarget(targetName);

    *target = w;
    if (!w) {
        return 0;
    }
    ViewerGL* gl = qobject_cast<ViewerGL*>(w);
    if (gl) {
        // canvas (OpenGL canonical) coordinates to widget coordinates
        *pos = gl->toWidgetCoordinates( QPointF(x, y) );

        return gl;
    }
    QWidget* animationWidget = animationPenEventWidget(w, targetName, x, y, pos);
    if (animationWidget) {
        return animationWidget;
    }
    QGraphicsView* view = qobject_cast<QGraphicsView*>(w);
    if (view) {
        // a QGraphicsView receives the mouse events in its viewport, in whose coordinates mapFromScene() is.
        // A node graph's coordinates are those of its root item (the parent of the nodes, as
        // Effect.getPosition()), which moves in the scene when the graph is panned or framed (F).
        NodeGraph* graph = qobject_cast<NodeGraph*>(view);
        QGraphicsItem* root = graph ? graph->getRootItem() : 0;
        const QPointF scenePos = root ? root->mapToScene( QPointF(x, y) ) : QPointF(x, y);
        *pos = QPointF( view->mapFromScene(scenePos) );

        return view->viewport();
    }
    *pos = QPointF(x, y);

    return w;
}

// Enter and Leave events, as the real mouse would send when moving from a widget to another
void
updateHovered(QWidget* w,
              const QPointF& pos)
{
    QPointer<QWidget>& hovered = state().hovered;

    if (hovered == w) {
        return;
    }
    // as Qt does, the widgets that the pointer leaves get Leave (from the old widget up), and those it enters
    // get Enter (down to the new widget): e.g. a node graph gets Enter when the pointer enters its viewport
    std::vector<QWidget*> newChain;
    for (QWidget* p = w; p; p = p->isWindow() ? 0 : p->parentWidget()) {
        newChain.push_back(p);
    }
    for (QWidget* p = hovered.data(); p; p = p->isWindow() ? 0 : p->parentWidget()) {
        if ( std::find(newChain.begin(), newChain.end(), p) != newChain.end() ) {
            break;
        }
        QEvent leave(QEvent::Leave);
        QCoreApplication::sendEvent(p, &leave);
    }
    std::vector<QWidget*> oldChain;
    for (QWidget* p = hovered.data(); p; p = p->isWindow() ? 0 : p->parentWidget()) {
        oldChain.push_back(p);
    }
    hovered = w;
    const QPointF global( w->mapToGlobal( pos.toPoint() ) );
    for (std::vector<QWidget*>::reverse_iterator it = newChain.rbegin(); it != newChain.rend(); ++it) {
        if ( std::find(oldChain.begin(), oldChain.end(), *it) != oldChain.end() ) {
            continue;
        }
        const QPointF local( (*it)->mapFromGlobal( global.toPoint() ) );
        QEnterEvent enter( local, (*it)->window()->mapFromGlobal( global.toPoint() ), global );
        QCoreApplication::sendEvent(*it, &enter);
    }
}

// FocusOut and FocusIn events, as when the user clicks or types in another widget. They are synthetic: the
// window is not activated and QApplication::focusWidget() does not change (NATRON_TEST_NO_FOCUS), but the
// widgets react as usual, e.g. the node graph becomes the "last focused graph" (paste, render with F7) and a
// panel's undo stack becomes active. reason is that of the FocusIn (Qt::MouseFocusReason for the focus of a wheel).
void
updateFocused(QWidget* w,
              Qt::FocusReason reason = Qt::OtherFocusReason)
{
    QPointer<QWidget>& focused = state().focused;

    if (!w) {
        return;
    }
    // a key or a press in a deactivated window activates it, as a click would
    std::vector<std::pair<QPointer<QWidget>, QPointer<QWidget> > >& deactivated = state().deactivated;
    for (std::size_t i = 0; i < deactivated.size(); ++i) {
        if ( deactivated[i].first == w->window() ) {
            deactivated.erase( deactivated.begin() + i );
            break;
        }
    }
    if (focused == w) {
        return;
    }
    // as in Qt, GuiTest::focusWidget() is already the new focus widget during the FocusOut of the old one
    QPointer<QWidget> old = focused;
    focused = w;
    // With the real focus (NATRON_TEST_NO_FOCUS=0), not to a widget that no longer has it: Qt has sent it its
    // FocusOut already, e.g. of the window deactivation when a dialog showed, and a second one, of another reason,
    // would end what that one kept (the edit of a field, whose typing goes on when the dialog closes)
    if ( old && ( GuiApplicationManager::isGuiTestNoFocus() || (QApplication::focusWidget() == old.data()) ) ) {
        QFocusEvent out(QEvent::FocusOut, Qt::OtherFocusReason);
        QCoreApplication::sendEvent(old.data(), &out);
    }
    QFocusEvent in(QEvent::FocusIn, reason);
    QCoreApplication::sendEvent(w, &in);
    if (focused != w) {
        // w refused the focus in its FocusIn (GuiTest::clearFocus()), as a field does for the focus of a wheel
        return;
    }
    // as Gui::onFocusChanged() at a real focus change: the edit kept by another field ends
    KnobSpinBox::endKeptEdits(w);
}

// The synthetic focus given to w (with a FocusIn of reason), as the real focus in an active window. In a window
// deactivated by setWindowActive(), the widget gets it only when the window is activated again (setFocus() in an
// inactive window activates nothing).
void
giveSyntheticFocus(QWidget* w,
                   Qt::FocusReason reason)
{
    QWidget* window = w->window();
    bool inDeactivated = false;
    std::vector<std::pair<QPointer<QWidget>, QPointer<QWidget> > >& deactivated = state().deactivated;
    for (std::size_t i = 0; i < deactivated.size(); ++i) {
        if ( deactivated[i].first == window ) {
            deactivated[i].second = w;
            inDeactivated = true;
        }
    }
    if (!inDeactivated) {
        updateFocused(w, reason);
    }
}

// A synthetic WindowActivate, once, to the widget of a press in a window that is not active, as the window
// activation of a real click would send. The window itself is not activated (NATRON_TEST_NO_FOCUS), but e.g.
// a node graph's scene becomes active, as its items must be: QGraphicsItem::isActive() is false in an inactive
// scene, and the node graph only picks active nodes (NodeGraph::hasItemNearbyMouse()).
void
updateActivated(QWidget* w)
{
    std::vector<QPointer<QWidget> >& activated = state().activated;

    if ( !w || w->isActiveWindow() || ( std::find( activated.begin(), activated.end(), QPointer<QWidget>(w) ) != activated.end() ) ) {
        return;
    }
    activated.push_back(w);
    QEvent activate(QEvent::WindowActivate);
    QCoreApplication::sendEvent(w, &activate);
}

// The drag events of a move or release (evType) at pos in w, during a drag started with GuiTest::execDrag(), as
// QDrag::exec() sends them: to the nearest widget that accepts drops, and a widget that refused the DragEnter or
// the last DragMove gets no Drop (a DragLeave instead)
void
sendDragEvent(QWidget* w,
              QPointF pos,
              QEvent::Type evType,
              Qt::KeyboardModifiers mods)
{
    QDrag* drag = state().drag.data();
    QPointer<QWidget>& over = state().dragOver;
    bool& accepted = state().dragAccepted;
    const QMimeData* data = drag->mimeData();
    const Qt::DropActions actions = state().dragActions;
    const Qt::MouseButtons buttons = state().pressedButtons;

    while ( w && !w->acceptDrops() && !w->isWindow() ) {
        pos += QPointF( w->pos() ); // mapToParent() (its QPointF overload is Qt 6 only)
        w = w->parentWidget();
    }
    if ( w && !w->acceptDrops() ) {
        w = 0; // no widget under the pointer takes drops
    }
    if (over != w) {
        if (over) {
            QDragLeaveEvent leave;
            QCoreApplication::sendEvent(over.data(), &leave);
        }
        over = w;
        accepted = false;
        if (w) {
            QDragEnterEvent enter(pos.toPoint(), actions, data, buttons, mods);
            enter.setAccepted(false);
            QCoreApplication::sendEvent(w, &enter);
            accepted = enter.isAccepted();
        }
    }
    if ( (evType == QEvent::MouseMove) && w && accepted ) {
        QDragMoveEvent move(pos.toPoint(), actions, data, buttons, mods);
        move.setAccepted(true); // as Qt does: the answer of the DragEnter, unless the widget ignores the move
        QCoreApplication::sendEvent(w, &move);
        accepted = move.isAccepted();
    } else if (evType == QEvent::MouseButtonRelease) {
        state().drag.clear();
        over.clear();
        if (w && accepted) {
            QDropEvent drop(pos, actions, data, buttons, mods);
            QCoreApplication::sendEvent(w, &drop);
        } else if (w) {
            QDragLeaveEvent leave; // a refused drop: the drag only leaves the widget
            QCoreApplication::sendEvent(w, &leave);
        }
        drag->deleteLater();
    }
}

PyObject*
py_penEvent(PyObject* /*self*/,
            PyObject* args,
            PyObject* kwds)
{
    static const char* kwlist[] = { "target", "type", "x", "y", "button", "modifiers", "windowSystem", "realPointer", 0 };
    const char* targetName = 0;
    const char* typeStr = 0;
    double x = 0., y = 0.;
    const char* buttonStr = "left";
    const char* modsStr = "";
    int windowSystem = 0;
    int realPointer = 0;

    if ( !PyArg_ParseTupleAndKeywords(args, kwds, "ssdd|sspp", const_cast<char**>(kwlist),
                                      &targetName, &typeStr, &x, &y, &buttonStr, &modsStr, &windowSystem, &realPointer) ) {
        return 0;
    }
    if (realPointer) {
        // an event of the window system, which the test mode without the focus drops as one of the real pointer
        windowSystem = 1;
    }
    QPointF pos;
    QWidget* target = 0;
    QWidget* w = penEventWidget(targetName, x, y, &pos, &target);
    if (!w) {
        return 0;
    }
    Qt::MouseButton button;
    Qt::KeyboardModifiers mods;
    if ( !parseButton(buttonStr, &button) || !parseModifiers(modsStr, &mods) ) {
        return 0;
    }
    const std::string type(typeStr);
    QEvent::Type evType;
    Qt::MouseButtons& pressed = state().pressedButtons;
    if (type == "press") {
        evType = QEvent::MouseButtonPress;
        pressed |= button;
    } else if (type == "move") {
        evType = QEvent::MouseMove;
        button = Qt::NoButton;
    } else if (type == "release") {
        evType = QEvent::MouseButtonRelease;
        pressed &= ~Qt::MouseButtons(button);
    } else if ( (type == "doubleclick") && !windowSystem ) {
        // the second press of a double click (Qt sends press, release, double click, release)
        evType = QEvent::MouseButtonDblClick;
        pressed |= button;
    } else {
        PyErr_Format(PyExc_ValueError, "unknown pen event type %s (press, doubleclick, move or release; "
                                       "no doubleclick with windowSystem=True)", typeStr);

        return 0;
    }
    QWindow* handle = 0;
    if (windowSystem) {
        handle = w->window()->windowHandle();
        if ( !handle || state().drag ) {
            PyErr_Format(PyExc_RuntimeError, "penEvent(windowSystem=True): %s", handle ? "a drag is in progress" :
                         "the window of the target has no native window");

            return 0;
        }
    }
    const QPoint global = w->mapToGlobal( pos.toPoint() );
    // the substitute of QCursor::pos() in test mode
    state().cursorPos = global;
    state().cursorPosSet = true;
    state().realPointerAtPenEvent = QCursor::pos();
    QPointer<QWidget> window = w->window();
    QPointer<QWidget> windowFocus = window->focusWidget();
    updateHovered(w, pos);
    if ( window && (window->focusWidget() != windowFocus.data()) && window->focusWidget() ) {
        // the Enter gave the focus (inside Natron the focus follows the mouse: PanelWidget::enterEventBase()): the
        // synthetic focus follows, before the event itself
        GuiTest::focusGivenByMouse( window->focusWidget() );
    }
    if ( (evType == QEvent::MouseButtonPress) || (evType == QEvent::MouseButtonDblClick) ) {
        // the target, not a graph's viewport; not with the real focus for a press of the window system, whose
        // delivery gives the focus as a real press does (to the target, to an ancestor, or nowhere)
        if ( !handle || GuiApplicationManager::isGuiTestNoFocus() ) {
            updateFocused(target);
        }
        // the widget that gets the mouse events: a graph's viewport sends it to its scene (QGraphicsView::viewportEvent())
        updateActivated(w);
    }
    if ( state().drag && (evType != QEvent::MouseButtonPress) ) {
        // a drag started with GuiTest::execDrag(): as during QDrag::exec(), the drop target gets drag events
        sendDragEvent(w, pos, evType, mods);
        QCoreApplication::processEvents();

        Py_RETURN_NONE;
    }
    if (handle) {
        // Through QGuiApplication, as a mouse event of the window system: Qt updates its own record of the pointer
        // (QMenu reads it in Qt 6) and its button state, drops a move to the same position, and delivers the event
        // to the active popup if there is one, else to the widget under the pointer in that window. A press comes
        // later than the double-click interval after the previous one, so that Qt never makes it a double click.
        int& timestamp = state().windowSystemTimestamp;
        const int doubleClickInterval = QGuiApplication::styleHints()->mouseDoubleClickInterval();
        timestamp += (evType == QEvent::MouseButtonPress) ? doubleClickInterval + 1 : 1;
        // let it through the filter of the real pointer's events (isTestWindowSystemMouseEvent()), unless it
        // stands for one of them
        WindowSystemDelivery delivery(!realPointer);
        qt_handleMouseEvent( handle, QPointF( handle->mapFromGlobal(global) ), QPointF(global), pressed, button, evType,
                             mods, timestamp );
    } else {
        QMouseEvent e( evType, pos, QPointF(global), button, pressed, mods );
        QCoreApplication::sendEvent(w, &e);
    }
    QCoreApplication::processEvents();

    Py_RETURN_NONE;
}

// The text of a key event: the character of a printable key without Ctrl, Alt or Meta.
QString
keyText(Qt::Key key,
        Qt::KeyboardModifiers mods)
{
    QString text;

    if ( (key >= Qt::Key_Space) && (key <= Qt::Key_AsciiTilde) && !( mods & (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier) ) ) {
        text = QChar( (ushort)key );
        if ( !(mods & Qt::ShiftModifier) ) {
            text = text.toLower();
        }
    }

    return text;
}

// Whether Qt's shortcut map would trigger a in w: an action with Qt::WidgetShortcut only when w is one of its widgets,
// with Qt::WidgetWithChildrenShortcut when w or one of its ancestors is (the Qt::ShortcutContext documentation; e.g.
// the Connect Viewer to Input actions, which are the viewer input menus' only). The window and application shortcuts
// are triggered as before.
bool
shortcutContextMatches(const QAction* a,
                       QWidget* w)
{
    const Qt::ShortcutContext context = a->shortcutContext();
    if ( (context != Qt::WidgetShortcut) && (context != Qt::WidgetWithChildrenShortcut) ) {
        return true;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    const QList<QObject*> owners = a->associatedObjects();
#else
    const QList<QWidget*> owners = a->associatedWidgets();
#endif
    for (QWidget* p = w; p; p = p->parentWidget()) {
        if ( owners.contains(p) ) {
            return true;
        }
        if (context == Qt::WidgetShortcut) {
            break;
        }
    }

    return false;
}

// Delivers a key as Qt does: a ShortcutOverride event, then a matching shortcut, else the key events.
void
sendKeyCombination(QWidget* w,
                   Qt::Key key,
                   Qt::KeyboardModifiers mods)
{
    const QString text = keyText(key, mods);
    QKeyEvent override(QEvent::ShortcutOverride, key, mods, text);
    override.setAccepted(false);
    QCoreApplication::sendEvent(w, &override);
    if ( !override.isAccepted() ) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QKeySequence seq( QKeyCombination(mods, key) );
#else
        const QKeySequence seq( (int)key | (int)mods );
#endif
        // the actions of the target and its parents, then the ones of the menu bar (as the Edit menu
        // has the undo/redo actions of the current undo stack)
        QList<QAction*> actions;
        for (QWidget* p = w; p; p = p->parentWidget()) {
            actions += p->actions();
        }
        QMainWindow* mainWindow = qobject_cast<QMainWindow*>( w->window() );
        if (!mainWindow) {
            mainWindow = getGui(); // the target is in a floating window
        }
        if ( mainWindow && mainWindow->menuBar() ) {
            QList<QAction*> menuActions = mainWindow->menuBar()->actions();
            while ( !menuActions.isEmpty() ) {
                QAction* a = menuActions.takeFirst();
                actions.push_back(a);
                QMenu* menu = a->menu();
                if (menu) {
                    menuActions += menu->actions();
                }
            }
        }
        for (QAction* a : actions) {
            if ( !a->isEnabled() || !a->shortcuts().contains(seq) ) {
                continue;
            }
            if ( !shortcutContextMatches(a, w) ) {
                std::cout << "NatronGuiTest: shortcut " << seq.toString(QKeySequence::PortableText).toStdString()
                          << " of \"" << a->text().toStdString() << "\" is not for this widget" << std::endl;
                continue;
            }
            std::cout << "NatronGuiTest: shortcut " << seq.toString(QKeySequence::PortableText).toStdString()
                      << " triggers \"" << a->text().toStdString() << "\"" << std::endl;
            a->trigger();
            QCoreApplication::processEvents();

            return;
        }
    }
    QKeyEvent press(QEvent::KeyPress, key, mods, text);
    QCoreApplication::sendEvent(w, &press);
    QKeyEvent release(QEvent::KeyRelease, key, mods, text);
    QCoreApplication::sendEvent(w, &release);
    QCoreApplication::processEvents();
}

PyObject*
py_sendKey(PyObject* /*self*/,
           PyObject* args)
{
    const char* targetName = 0;
    const char* keys = 0;

    if ( !PyArg_ParseTuple(args, "ss", &targetName, &keys) ) {
        return 0;
    }
    QWidget* w = findTarget(targetName);
    if (!w) {
        return 0;
    }
    updateFocused(w);
    const QKeySequence seq = QKeySequence::fromString(QString::fromUtf8(keys), QKeySequence::PortableText);
    if ( seq.isEmpty() ) {
        PyErr_Format(PyExc_ValueError, "invalid key sequence %s", keys);

        return 0;
    }
    for (int i = 0; i < seq.count(); ++i) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const QKeyCombination c = seq[i];
        sendKeyCombination( w, c.key(), c.keyboardModifiers() );
#else
        const int c = seq[i];
        sendKeyCombination( w, Qt::Key(c & ~Qt::KeyboardModifierMask), Qt::KeyboardModifiers(c & Qt::KeyboardModifierMask) );
#endif
    }

    Py_RETURN_NONE;
}

// Keys typed as the window system delivers them (QTest's way, qt_handleKeyEvent()): to the window that has the real
// keyboard focus, where Qt gives them to its focus widget, after the shortcut override and the shortcuts, as for a
// real key press. Only with the real focus (NATRON_TEST_NO_FOCUS=0): the synthetic focus never activates a window.
PyObject*
py_windowSystemKey(PyObject* /*self*/,
                   PyObject* args)
{
    const char* keys = 0;

    if ( !PyArg_ParseTuple(args, "s", &keys) ) {
        return 0;
    }
    if ( GuiApplicationManager::isGuiTestNoFocus() ) {
        PyErr_SetString(PyExc_RuntimeError, "windowSystemKey() needs the real focus (NATRON_TEST_NO_FOCUS=0)");

        return 0;
    }
    const QKeySequence seq = QKeySequence::fromString(QString::fromUtf8(keys), QKeySequence::PortableText);
    if ( seq.isEmpty() ) {
        PyErr_Format(PyExc_ValueError, "invalid key sequence %s", keys);

        return 0;
    }
    // each event goes to the window that has the focus when it is sent: a key may move the focus to another window
    bool noWindow = false;
    auto send = [&noWindow](QEvent::Type type, int key, Qt::KeyboardModifiers mods, const QString & text) {
        QWindow* window = QGuiApplication::focusWindow();
        if (!window) {
            noWindow = true;

            return;
        }
        qt_handleKeyEvent(window, type, key, mods, text, false, 1);
        QCoreApplication::processEvents();
    };
    // the modifier keys are pressed before the key and released after it, as QTest does (qtestkeyboard.h), each with
    // the modifiers already held: code that tracks the modifiers from their key events sees them
    static const struct
    {
        Qt::KeyboardModifier modifier;
        Qt::Key key;
    } modifierKeys[] = {
        { Qt::ShiftModifier, Qt::Key_Shift }, { Qt::ControlModifier, Qt::Key_Control }, { Qt::AltModifier, Qt::Key_Alt },
        { Qt::MetaModifier, Qt::Key_Meta }
    };
    for (int i = 0; i < seq.count() && !noWindow; ++i) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        const Qt::Key key = seq[i].key();
        const Qt::KeyboardModifiers mods = seq[i].keyboardModifiers();
#else
        const Qt::Key key = Qt::Key(seq[i] & ~Qt::KeyboardModifierMask);
        const Qt::KeyboardModifiers mods( seq[i] & Qt::KeyboardModifierMask );
#endif
        const QString text = keyText(key, mods);
        Qt::KeyboardModifiers held;
        for (const auto& m : modifierKeys) {
            if (mods & m.modifier) {
                send(QEvent::KeyPress, m.key, held, QString());
                held |= m.modifier;
            }
        }
        send(QEvent::KeyPress, key, mods, text);
        send(QEvent::KeyRelease, key, mods, text);
        for (auto m = std::rbegin(modifierKeys); m != std::rend(modifierKeys); ++m) {
            if (mods & m->modifier) {
                send(QEvent::KeyRelease, m->key, held, QString());
                held &= ~m->modifier;
            }
        }
    }
    if (noWindow) {
        PyErr_SetString(PyExc_RuntimeError, "windowSystemKey(): no window has the keyboard focus");

        return 0;
    }

    Py_RETURN_NONE;
}

// A single key press or release, without the shortcut handling of sendKey(): e.g. a modifier key held during pen
// events, which the Roto overlay counts from its key events (the ellipse and rectangle tools).
PyObject*
py_keyEvent(PyObject* /*self*/,
            PyObject* args)
{
    const char* targetName = 0;
    const char* typeName = 0;
    const char* keyName = 0;
    const char* modsName = "";

    if ( !PyArg_ParseTuple(args, "sss|s", &targetName, &typeName, &keyName, &modsName) ) {
        return 0;
    }
    QEvent::Type evType;
    const QString type = QString::fromUtf8(typeName);
    if ( type == QString::fromUtf8("press") ) {
        evType = QEvent::KeyPress;
    } else if ( type == QString::fromUtf8("release") ) {
        evType = QEvent::KeyRelease;
    } else {
        PyErr_Format(PyExc_ValueError, "unknown key event type %s", typeName);

        return 0;
    }
    Qt::KeyboardModifiers mods;
    if ( !parseModifiers(modsName, &mods) ) {
        return 0;
    }
    // a modifier key by its modifier name (QKeySequence has no text for them); its press has its modifier, its
    // release no longer has it, as the window system reports them
    Qt::Key key = Qt::Key_unknown;
    Qt::KeyboardModifier keyMod = Qt::NoModifier;
    const QString name = QString::fromUtf8(keyName).trimmed().toLower();
    if ( name == QString::fromUtf8("shift") ) {
        key = Qt::Key_Shift;
        keyMod = Qt::ShiftModifier;
    } else if ( ( name == QString::fromUtf8("ctrl") ) || ( name == QString::fromUtf8("control") ) ) {
        key = Qt::Key_Control;
        keyMod = Qt::ControlModifier;
    } else if ( name == QString::fromUtf8("alt") ) {
        key = Qt::Key_Alt;
        keyMod = Qt::AltModifier;
    } else if ( name == QString::fromUtf8("meta") ) {
        key = Qt::Key_Meta;
        keyMod = Qt::MetaModifier;
    } else {
        const QKeySequence seq = QKeySequence::fromString(QString::fromUtf8(keyName), QKeySequence::PortableText);
        if (seq.count() != 1) {
            PyErr_Format(PyExc_ValueError, "keyEvent() takes a single key, not %s", keyName);

            return 0;
        }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
        key = seq[0].key();
        mods |= seq[0].keyboardModifiers();
#else
        key = Qt::Key(seq[0] & ~Qt::KeyboardModifierMask);
        mods |= Qt::KeyboardModifiers(seq[0] & Qt::KeyboardModifierMask);
#endif
    }
    if (keyMod != Qt::NoModifier) {
        if (evType == QEvent::KeyPress) {
            mods |= keyMod;
        } else {
            mods &= ~Qt::KeyboardModifiers(keyMod);
        }
    }
    QWidget* w = findTarget(targetName);
    if (!w) {
        return 0;
    }
    updateFocused(w);
    QKeyEvent e( evType, key, mods, keyText(key, mods) );
    QCoreApplication::sendEvent(w, &e);
    QCoreApplication::processEvents();

    Py_RETURN_NONE;
}

// hasFocus(target): whether target (as for penEvent()), resolved through its focus proxies, has the keyboard focus.
PyObject*
py_hasFocus(PyObject* /*self*/,
            PyObject* args)
{
    const char* targetName = 0;

    if ( !PyArg_ParseTuple(args, "s", &targetName) ) {
        return 0;
    }
    QWidget* w = findTarget(targetName);
    if (!w) {
        return 0;
    }
    while ( w->focusProxy() ) {
        w = w->focusProxy();
    }

    return PyBool_FromLong( w == GuiTest::focusWidget() );
}

// syntheticFocus(): whether the harness fakes the keyboard focus (NATRON_TEST_NO_FOCUS, the default in test mode)
PyObject*
py_syntheticFocus(PyObject* /*self*/,
                  PyObject* /*args*/)
{
    return PyBool_FromLong( GuiApplicationManager::isGuiTestNoFocus() );
}

// draftRender(): whether the viewers render in draft mode, as during a drag of an overlay (Gui::isDraftRenderEnabled())
PyObject*
py_draftRender(PyObject* /*self*/,
               PyObject* /*args*/)
{
    Gui* gui = getGui();

    return PyBool_FromLong( gui && gui->isDraftRenderEnabled() );
}

// setFocus(target, reason='other'): a programmatic QWidget::setFocus() on target (as for penEvent()), resolved through
// its focus proxies: what a Python callback or Natron's code can do during a drag, which no user action can. With
// reason 'mouse', the focus that Qt gives for a mouse wheel over a widget that accepts it (Qt::WheelFocus), which the
// harness's wheel events don't give (they are not spontaneous). With the synthetic focus, the synthetic focus moves as
// the real one would (in a window deactivated by setWindowActive(), only when it is activated again).
PyObject*
py_setFocus(PyObject* /*self*/,
            PyObject* args)
{
    const char* targetName = 0;
    const char* reasonName = "other";

    if ( !PyArg_ParseTuple(args, "s|s", &targetName, &reasonName) ) {
        return 0;
    }
    Qt::FocusReason reason;
    if (std::strcmp(reasonName, "other") == 0) {
        reason = Qt::OtherFocusReason;
    } else if (std::strcmp(reasonName, "mouse") == 0) {
        reason = Qt::MouseFocusReason;
    } else {
        PyErr_Format(PyExc_ValueError, "setFocus(): unknown reason %s (other, mouse)", reasonName);

        return 0;
    }
    QWidget* w = findTarget(targetName);
    if (!w) {
        return 0;
    }
    while ( w->focusProxy() ) {
        w = w->focusProxy();
    }
    if ( GuiApplicationManager::isGuiTestNoFocus() ) {
        giveSyntheticFocus(w, reason); // the same rule as the focus that the mouse gives
    } else {
        w->setFocus(reason);
    }
    QCoreApplication::processEvents();

    Py_RETURN_NONE;
}

// The window of target deactivated or activated again, as when the user switches to another application and
// back: the focus widget of a deactivated window loses the focus (FocusOut, ActiveWindowFocusReason), and gets it
// back (FocusIn) when the window is activated. GuiTest::isActiveWindow() follows it.
PyObject*
py_setWindowActive(PyObject* /*self*/,
                   PyObject* args)
{
    const char* targetName = 0;
    int active = 1;

    if ( !PyArg_ParseTuple(args, "sp", &targetName, &active) ) {
        return 0;
    }
    if ( !GuiApplicationManager::isGuiTestNoFocus() ) {
        PyErr_SetString(PyExc_RuntimeError, "setWindowActive() needs the synthetic focus (NATRON_TEST_NO_FOCUS=1)");

        return 0;
    }
    QWidget* w = findTarget(targetName);
    if (!w) {
        return 0;
    }
    QWidget* window = w->window();
    GuiTestState& s = state();
    std::vector<std::pair<QPointer<QWidget>, QPointer<QWidget> > >::iterator it = s.deactivated.begin();
    while ( (it != s.deactivated.end()) && (it->first != window) ) {
        ++it;
    }
    if (!active) {
        if ( it == s.deactivated.end() ) {
            QPointer<QWidget> old;
            if ( s.focused && (s.focused->window() == window) ) {
                old = s.focused;
                s.focused.clear();
                QFocusEvent out(QEvent::FocusOut, Qt::ActiveWindowFocusReason);
                QCoreApplication::sendEvent(old.data(), &out);
            }
            s.deactivated.push_back( std::make_pair(QPointer<QWidget>(window), old) );
        }
    } else if ( it != s.deactivated.end() ) {
        QPointer<QWidget> focus = it->second;
        s.deactivated.erase(it);
        if ( focus && !s.focused && focus->isVisible() ) {
            // as QApplication::setActiveWindow(): no FocusIn for a widget hidden meanwhile
            s.focused = focus;
            QFocusEvent in(QEvent::FocusIn, Qt::ActiveWindowFocusReason);
            QCoreApplication::sendEvent(focus.data(), &in);
            KnobSpinBox::endKeptEdits( focus.data() ); // as Gui::onFocusChanged()
        }
    }
    QCoreApplication::processEvents();

    Py_RETURN_NONE;
}

PyObject*
py_getDisplayedPixel(PyObject* /*self*/,
                     PyObject* args)
{
    const char* viewerName = 0;
    double x = 0., y = 0.;

    if ( !PyArg_ParseTuple(args, "sdd", &viewerName, &x, &y) ) {
        return 0;
    }
    ViewerGL* gl = findViewer(viewerName);
    if (!gl) {
        return 0;
    }
    const QPointF pos = gl->toWidgetCoordinates( QPointF(x, y) );
    const QImage img = gl->grabFramebuffer();
    const double ratio = gl->devicePixelRatioF();
    const double fx = pos.x() * ratio;
    const double fy = pos.y() * ratio;
    // compare before converting to int: the conversion of an out-of-range value is undefined, and truncation
    // would put e.g. -0.5 in pixel 0
    if ( !( (fx >= 0.) && ( fx < img.width() ) && (fy >= 0.) && ( fy < img.height() ) ) ) {
        // PyErr_Format() has no floating-point conversions (Python 3.12+ raises SystemError on %g): format
        // the message first
        char msg[128];
        std::snprintf(msg, sizeof(msg), "(%g, %g) is not visible in the viewer", x, y);
        PyErr_SetString(PyExc_ValueError, msg);

        return 0;
    }
    const QRgb c = img.pixel( (int)fx, (int)fy );

    return Py_BuildValue( "(iiii)", qRed(c), qGreen(c), qBlue(c), qAlpha(c) );
}

PyObject*
py_holdQuitAfterGuiClosing(PyObject* /*self*/,
                           PyObject* args)
{
    double seconds = 0.;
    int afterProjectReset = 0;

    if ( !PyArg_ParseTuple(args, "d|p", &seconds, &afterProjectReset) ) {
        return 0;
    }
    // at most a minute (the test timeout is longer); 0 for a negative time or NaN
    seconds = (seconds > 0.) ? std::min(seconds, 60.) : 0.;
    state().quitHoldMs = static_cast<int>(seconds * 1000.);
    state().quitHoldAfterProjectReset = (afterProjectReset != 0);

    Py_RETURN_NONE;
}

PyObject*
py_setDialogAnswers(PyObject* /*self*/,
                    PyObject* args)
{
    PyObject* list = 0;

    if ( !PyArg_ParseTuple(args, "O", &list) ) {
        return 0;
    }
    PyObject* answers = PySequence_List(list); // a copy
    if (!answers) {
        return 0;
    }
    const Py_ssize_t n = PyList_Size(answers);
    for (Py_ssize_t i = 0; i < n; ++i) {
        PyObject* item = PyList_GetItem(answers, i);
        if ( !PyUnicode_Check(item) && !PyCallable_Check(item) ) {
            Py_DECREF(answers);
            PyErr_SetString(PyExc_TypeError, "setDialogAnswers(): each answer is a button name, a menu item text or a callable");

            return 0;
        }
    }
    Py_XDECREF(state().answers);
    state().answers = answers;

    Py_RETURN_NONE;
}

PyObject*
py_getDialogLog(PyObject* /*self*/,
                PyObject* /*args*/)
{
    const std::vector<DialogRecord>& dialogs = state().dialogs;
    PyObject* list = PyList_New(0);

    if (!list) {
        return 0;
    }
    for (std::vector<DialogRecord>::const_iterator it = dialogs.begin(); it != dialogs.end(); ++it) {
        PyObject* d = Py_BuildValue( "{s:s,s:s,s:s,s:s}", "type", it->type.c_str(), "title", it->title.c_str(),
                                     "text", it->text.c_str(), "answer", it->answer.c_str() );
        if ( !d || (PyList_Append(list, d) < 0) ) {
            Py_XDECREF(d);
            Py_DECREF(list);

            return 0;
        }
        Py_DECREF(d);
    }

    return list;
}

PyObject*
py_clearDialogLog(PyObject* /*self*/,
                  PyObject* /*args*/)
{
    state().dialogs.clear();

    Py_RETURN_NONE;
}

// ----- Qt message log (#1955) -----
// The Qt messages (qDebug(), qWarning()...) since the start or the last clearMessageLog(), from any thread: e.g. a
// test checks that a drag logs no warning. They still go to the previous handler (the terminal).
struct MessageLog
{
    std::mutex mutex;
    std::vector<std::string> messages;
    QtMessageHandler previousHandler = 0;
};

// never destroyed: a thread or a static destructor may log after the test ends, at exit
MessageLog&
messageLog()
{
    static MessageLog* log = new MessageLog;

    return *log;
}

void
recordMessage(QtMsgType type,
              const QMessageLogContext& context,
              const QString& message)
{
    MessageLog& log = messageLog();
    {
        std::lock_guard<std::mutex> l(log.mutex);
        log.messages.push_back( message.toStdString() );
    }
    if (log.previousHandler) {
        log.previousHandler(type, context, message);
    } else {
        std::fprintf( stderr, "%s\n", qPrintable( qFormatLogMessage(type, context, message) ) );
    }
}

PyObject*
py_getMessageLog(PyObject* /*self*/,
                 PyObject* /*args*/)
{
    std::vector<std::string> messages;
    {
        MessageLog& log = messageLog();
        std::lock_guard<std::mutex> l(log.mutex);
        messages = log.messages;
    }
    PyObject* list = PyList_New(0);

    if (!list) {
        return 0;
    }
    for (std::vector<std::string>::const_iterator it = messages.begin(); it != messages.end(); ++it) {
        PyObject* m = PyUnicode_DecodeUTF8( it->c_str(), it->size(), "replace" );
        if ( !m || (PyList_Append(list, m) < 0) ) {
            Py_XDECREF(m);
            Py_DECREF(list);

            return 0;
        }
        Py_DECREF(m);
    }

    return list;
}

PyObject*
py_clearMessageLog(PyObject* /*self*/,
                   PyObject* /*args*/)
{
    MessageLog& log = messageLog();
    std::lock_guard<std::mutex> l(log.mutex);
    log.messages.clear();

    Py_RETURN_NONE;
}
// ----- end of the Qt message log -----

// ----------------------------------------------------------------- Node Graph (#2316)

// the node UI of the node named nodeName (its fully qualified name), or NULL with a Python error set
NodeGuiPtr
nodeGuiFromName(const char* nodeName)
{
    GuiAppInstancePtr app = std::dynamic_pointer_cast<GuiAppInstance>( appPTR->getTopLevelInstance() );
    NodePtr node = app ? app->getNodeByFullySpecifiedName(nodeName) : NodePtr();
    NodeGuiPtr nodeUi = node ? std::dynamic_pointer_cast<NodeGui>( node->getNodeGui() ) : NodeGuiPtr();
    if (!nodeUi) {
        PyErr_Format(PyExc_ValueError, "no node named %s in a node graph", nodeName);
    }

    return nodeUi;
}

// getEdgeLine(node, inputNb): the arrow of an input of a node (inputNb >= 0), or its output arrow (-1), as
// ((x1, y1), (x2, y2)) in the node graph coordinates of penEvent() (those of Effect.getPosition()): (x1, y1)
// is the end at the node (the arrow head of an input), (x2, y2) the other end (the source node, or the tail
// of an unconnected input).
// None if the arrow is hidden (e.g. an optional input with "auto-hide inputs").
PyObject*
py_getEdgeLine(PyObject* /*self*/,
               PyObject* args)
{
    const char* nodeName = 0;
    int inputNb = 0;

    if ( !PyArg_ParseTuple(args, "si", &nodeName, &inputNb) ) {
        return 0;
    }
    NodeGuiPtr nodeUi = nodeGuiFromName(nodeName);
    if (!nodeUi) {
        return 0;
    }
    if ( (inputNb < -1) || ( inputNb >= nodeUi->getNode()->getNInputs() ) ) {
        PyErr_Format(PyExc_ValueError, "%s has no input %d", nodeName, inputNb);

        return 0;
    }
    Edge* edge = (inputNb < 0) ? nodeUi->getOutputArrow() : nodeUi->getInputArrow(inputNb);
    if ( !edge || !edge->isVisible() ) {
        Py_RETURN_NONE;
    }
    // in the coordinates of the root item of the graph (the parent of the nodes)
    QGraphicsItem* root = nodeUi->parentItem();
    const QPointF p1 = root ? edge->mapToItem( root, edge->line().p1() ) : edge->mapToScene( edge->line().p1() );
    const QPointF p2 = root ? edge->mapToItem( root, edge->line().p2() ) : edge->mapToScene( edge->line().p2() );

    return Py_BuildValue( "((dd)(dd))", p1.x(), p1.y(), p2.x(), p2.y() );
}

// getNodeBadges(node): what the node graph shows of the state of a node: {"disabled": the cross of a disabled node,
// "message": the badge of its persistent message, "toolTip": the message shown as the node's tool tip}
PyObject*
py_getNodeBadges(PyObject* /*self*/,
                 PyObject* args)
{
    const char* nodeName = 0;

    if ( !PyArg_ParseTuple(args, "s", &nodeName) ) {
        return 0;
    }
    NodeGuiPtr nodeUi = nodeGuiFromName(nodeName);
    if (!nodeUi) {
        return 0;
    }
    const QByteArray toolTip = nodeUi->toolTip().toUtf8();

    return Py_BuildValue( "{s:O,s:O,s:s}", "disabled", nodeUi->isDisabledMarkShown() ? Py_True : Py_False,
                          "message", nodeUi->isPersistentMessageShown() ? Py_True : Py_False,
                          "toolTip", toolTip.constData() );
}

// the arrow of an input of a node, from the arguments (node, inputNb), or NULL with a Python error set
Edge*
inputArrowFromArgs(PyObject* args)
{
    const char* nodeName = 0;
    int inputNb = 0;

    if ( !PyArg_ParseTuple(args, "si", &nodeName, &inputNb) ) {
        return 0;
    }
    NodeGuiPtr nodeUi = nodeGuiFromName(nodeName);
    if (!nodeUi) {
        return 0;
    }
    const bool hasInput = (inputNb >= 0) && ( inputNb < nodeUi->getNode()->getNInputs() );
    Edge* edge = hasInput ? nodeUi->getInputArrow(inputNb) : 0;
    if (!edge) {
        PyErr_Format(PyExc_ValueError, "%s has no input %d", nodeName, inputNb);
    }

    return edge;
}

// isEdgeDashed(node, inputNb): whether the arrow of an input of a node is drawn dashed.
PyObject*
py_isEdgeDashed(PyObject* /*self*/,
                PyObject* args)
{
    Edge* edge = inputArrowFromArgs(args);

    return edge ? PyBool_FromLong( edge->isDashed() ) : 0;
}

// isEdgeFaded(node, inputNb): whether the arrow of an input of a node is drawn faded (an optional input).
PyObject*
py_isEdgeFaded(PyObject* /*self*/,
               PyObject* args)
{
    Edge* edge = inputArrowFromArgs(args);

    return edge ? PyBool_FromLong( edge->isFaded() ) : 0;
}

// getEdgeStyle(node, inputNb): how the arrow of an input of a node (or its output arrow, -1, or the connection hint
// of its node graph to an input, -2, or from an output, -3) is drawn.
PyObject*
py_getEdgeStyle(PyObject* /*self*/,
                PyObject* args)
{
    const char* nodeName = 0;
    int inputNb = 0;

    if ( !PyArg_ParseTuple(args, "si", &nodeName, &inputNb) ) {
        return 0;
    }
    NodeGuiPtr nodeUi = nodeGuiFromName(nodeName);
    if (!nodeUi) {
        return 0;
    }
    if ( (inputNb < -3) || ( inputNb >= nodeUi->getNode()->getNInputs() ) ) {
        PyErr_Format(PyExc_ValueError, "%s has no input %d", nodeName, inputNb);

        return 0;
    }
    Edge* edge;
    if (inputNb >= 0) {
        edge = nodeUi->getInputArrow(inputNb);
    } else if (inputNb == -1) {
        edge = nodeUi->getOutputArrow();
    } else {
        edge = nodeUi->getDagGui()->getHintEdge(inputNb == -2);
    }
    if (!edge) {
        PyErr_Format(PyExc_ValueError, "%s has no arrow %d", nodeName, inputNb);

        return 0;
    }
    const QColor& c = edge->getDefaultColor();

    return Py_BuildValue( "{s:d,s:(dddd),s:d}", "width", edge->pen().widthF(),
                          "color", c.redF(), c.greenF(), c.blueF(), c.alphaF(),
                          "dpiScale", appPTR->getLogicalDPIXRATIO() );
}

// getEdgeStateColor(node, inputNb, state): the colour of the arrow of input inputNb of node (-1: its output arrow)
// when it is in state, "selected", "highlighted" (a connection hint) or "rendering", as (r, g, b, a) from 0 to 1,
// whatever its state is now.
PyObject*
py_getEdgeStateColor(PyObject* /*self*/,
                     PyObject* args)
{
    const char* nodeName = 0;
    int inputNb = 0;
    const char* state = 0;

    if ( !PyArg_ParseTuple(args, "sis", &nodeName, &inputNb, &state) ) {
        return 0;
    }
    NodeGuiPtr nodeUi = nodeGuiFromName(nodeName);
    if (!nodeUi) {
        return 0;
    }
    if ( (inputNb < -1) || ( inputNb >= nodeUi->getNode()->getNInputs() ) ) {
        PyErr_Format(PyExc_ValueError, "%s has no input %d", nodeName, inputNb);

        return 0;
    }
    Edge* edge = (inputNb < 0) ? nodeUi->getOutputArrow() : nodeUi->getInputArrow(inputNb);
    if (!edge) {
        PyErr_Format(PyExc_ValueError, "%s has no arrow %d", nodeName, inputNb);

        return 0;
    }
    const std::string s(state);
    if ( (s != "selected") && (s != "highlighted") && (s != "rendering") ) {
        PyErr_Format(PyExc_ValueError, "unknown state %s (selected, highlighted or rendering)", state);

        return 0;
    }
    const QColor c = edge->stateColor(s == "selected", s == "highlighted", s == "rendering");

    return Py_BuildValue( "(dddd)", c.redF(), c.greenF(), c.blueF(), c.alphaF() );
}

// getThemeColors(theme): the colours of the "dark" or "light" theme, whatever the selected one, as a dict that maps
// the script name of each Appearance colour preference to its value in that theme: (r, g, b) or (r, g, b, a), as many
// values from 0 to 1 as the preference has.
PyObject*
py_getThemeColors(PyObject* /*self*/,
                  PyObject* args)
{
    const char* theme = 0;

    if ( !PyArg_ParseTuple(args, "s", &theme) ) {
        return 0;
    }
    const std::string t(theme);
    if ( (t != "dark") && (t != "light") ) {
        PyErr_Format(PyExc_ValueError, "unknown theme %s (dark or light)", theme);

        return 0;
    }
    PyObject* colors = PyDict_New();
    if (!colors) {
        return 0;
    }
    for (const auto& color : appPTR->getCurrentSettings()->getThemeColors(t == "light")) {
        PyObject* value = PyTuple_New( color.second.size() );
        if (!value) {
            Py_DECREF(colors);

            return 0;
        }
        for (std::size_t i = 0; i < color.second.size(); ++i) {
            PyTuple_SET_ITEM( value, i, PyFloat_FromDouble(color.second[i]) );
        }
        const int failed = PyDict_SetItemString(colors, color.first.c_str(), value);
        Py_DECREF(value);
        if (failed < 0) {
            Py_DECREF(colors);

            return 0;
        }
    }

    return colors;
}

// getVisibleRect(graph="NodeGraph"): the part of a node graph shown in its view, as (x, y, width, height) in
// the node graph coordinates of penEvent().
PyObject*
py_getVisibleRect(PyObject* /*self*/,
                  PyObject* args)
{
    const char* graphName = "NodeGraph";

    if ( !PyArg_ParseTuple(args, "|s", &graphName) ) {
        return 0;
    }
    QWidget* w = findTarget(graphName);
    if (!w) {
        return 0;
    }
    NodeGraph* graph = qobject_cast<NodeGraph*>(w);
    if ( !graph || !graph->getRootItem() ) {
        PyErr_Format(PyExc_ValueError, "%s is not a node graph", graphName);

        return 0;
    }
    const QRectF r = graph->getRootItem()->mapFromScene( graph->visibleSceneRect() ).boundingRect();

    return Py_BuildValue( "(dddd)", r.x(), r.y(), r.width(), r.height() );
}

// ----------------------------------------------------------------- Viewer

// getOverlayInfo(viewer): the overlays drawn at the last redraw of the viewer
PyObject*
py_getOverlayInfo(PyObject* /*self*/,
                  PyObject* args)
{
    const char* viewerName = 0;

    if ( !PyArg_ParseTuple(args, "s", &viewerName) ) {
        return 0;
    }
    ViewerGL* gl = findViewer(viewerName);
    if (!gl) {
        return 0;
    }
    const std::list<ViewerTab::DrawnOverlay>& overlays = gl->getViewerTab()->getDrawnOverlays();
    PyObject* list = PyList_New(0);
    if (!list) {
        return 0;
    }
    for (std::list<ViewerTab::DrawnOverlay>::const_iterator it = overlays.begin(); it != overlays.end(); ++it) {
        PyObject* param = 0;
        if ( it->param.empty() ) {
            Py_INCREF(Py_None);
            param = Py_None;
        } else {
            param = PyUnicode_FromString( it->param.c_str() );
        }
        PyObject* d = param ? Py_BuildValue( "{s:s,s:s,s:N,s:d}", "node", it->node.c_str(), "kind", it->kind.c_str(), "param", param,
                                             "time", it->time ) : 0;
        if ( !d || (PyList_Append(list, d) < 0) ) {
            Py_XDECREF(d);
            Py_DECREF(list);

            return 0;
        }
        Py_DECREF(d);
    }

    return list;
}

// wheelEvent(target, x, y, delta, modifiers=''): a vertical mouse wheel turn at (x, y) in target (as penEvent())
PyObject*
py_wheelEvent(PyObject* /*self*/,
              PyObject* args,
              PyObject* kwds)
{
    static const char* kwlist[] = { "target", "x", "y", "delta", "modifiers", 0 };
    const char* targetName = 0;
    double x = 0., y = 0.;
    int delta = 0;
    const char* modsStr = "";

    if ( !PyArg_ParseTupleAndKeywords(args, kwds, "sddi|s", const_cast<char**>(kwlist),
                                      &targetName, &x, &y, &delta, &modsStr) ) {
        return 0;
    }
    QPointF pos;
    QWidget* target = 0;
    QWidget* w = penEventWidget(targetName, x, y, &pos, &target);
    Qt::KeyboardModifiers mods;
    if ( !w || !parseModifiers(modsStr, &mods) ) {
        return 0;
    }
    const QPoint global = w->mapToGlobal( pos.toPoint() );
    state().cursorPos = global;
    state().cursorPosSet = true;
    state().realPointerAtPenEvent = QCursor::pos();
    updateHovered(w, pos);
    QWheelEvent e( pos, QPointF(global), QPoint(), QPoint(0, delta), state().pressedButtons, mods, Qt::NoScrollPhase, false );
    QCoreApplication::sendEvent(w, &e);
    QCoreApplication::processEvents();

    Py_RETURN_NONE;
}

// cursorPos(): the position of the mouse cursor for Natron (GuiTest::cursorPos()), in global coordinates
PyObject*
py_cursorPos(PyObject* /*self*/,
             PyObject* /*args*/)
{
    const QPoint p = GuiTest::cursorPos();

    return Py_BuildValue( "(ii)", p.x(), p.y() );
}

PyMethodDef guiTestMethods[] = {
    { "waitIdle", (PyCFunction)(void (*)(void))py_waitIdle, METH_VARARGS | METH_KEYWORDS,
      "waitIdle(timeout=30.0, settle=0.2) -> bool\n"
      "Process the events until no render has been running for settle seconds. "
      "Returns False if this did not happen within timeout seconds." },
    { "isRendering", py_isRendering, METH_NOARGS,
      "isRendering() -> bool\nTrue if a render is running or queued." },
    { "holdRenderingOfNewNodes", py_holdRenderingOfNewNodes, METH_VARARGS,
      "holdRenderingOfNewNodes(hold)\n"
      "With hold True, each node created until holdRenderingOfNewNodes(False) is held as being rendered, as by a "
      "render of it in the GUI: the values that its plug-in sets are queued, and set when the hold is released "
      "(then call waitIdle())." },
    { "holdRenderingOf", py_holdRenderingOf, METH_VARARGS,
      "holdRenderingOf(name)\n"
      "Holds the node of that fully qualified name as being rendered, as holdRenderingOfNewNodes(True) does for the "
      "nodes created, until holdRenderingOfNewNodes(False)." },
    { "clearPersistentMessageSetAgain", py_clearPersistentMessageSetAgain, METH_VARARGS,
      "clearPersistentMessageSetAgain(name, first, again) -> str\n"
      "Sets the message first on the node of that fully qualified name, then clears it as the plug-ins and Natron do, "
      "with the message again set as soon as first is cleared, as by a render of the node meanwhile. Returns the "
      "message of the node then." },
    { "persistentMessage", py_persistentMessage, METH_VARARGS,
      "persistentMessage(name) -> str\n"
      "The persistent message of the node of that fully qualified name (that of its Read or Write node, for a decoder "
      "or an encoder), \"\" if none." },
    { "getTimelineKeyframes", py_getTimelineKeyframes, METH_NOARGS,
      "getTimelineKeyframes() -> list of int\n"
      "The frames of the keyframe marks of the timeline, one per key of a parameter of an open settings panel." },
    { "penEvent", (PyCFunction)(void (*)(void))py_penEvent, METH_VARARGS | METH_KEYWORDS,
      "penEvent(target, type, x, y, button='left', modifiers='', windowSystem=False, realPointer=False)\n"
      "Send a mouse event to target: a viewer (its node script name), at the canvas coordinates (x, y); "
      "the node graph ('nodeGraph' or 'NodeGraph') or another node graph by its object name, at the node "
      "graph coordinates (x, y) (as Effect.getPosition()); the Curve Editor ('curveEditor') or the curves of a "
      "parametric parameter ('ParametricCurves.<its script name>') at the curve coordinates (time, value); the "
      "Dope Sheet ('dopeSheetEditor') or a timeline ('TimeLine') at a time x and a widget y; or another widget by "
      "its object name, at its widget coordinates (for a tree, the coordinates of getTreeItemPosition()). "
      "type is 'press', 'doubleclick', 'move' or 'release'; button is 'left', 'middle', 'right' or 'none' (the button "
      "of a press or release; a move has the pressed buttons); modifiers is e.g. 'Shift+Ctrl'. "
      "windowSystem=True delivers the event through QGuiApplication, as one of the window system (no doubleclick). "
      "realPointer=True delivers it so, as an event of the real pointer, which the synthetic focus drops. "
      "The real cursor is not moved." },
    { "sendKey", py_sendKey, METH_VARARGS,
      "sendKey(target, keys)\n"
      "Send keys (e.g. 'F', 'Ctrl+Z', 'Backspace', in QKeySequence portable text) to target (as for "
      "penEvent()). A key that the target does not override triggers the matching shortcut." },
    { "windowSystemKey", py_windowSystemKey, METH_VARARGS,
      "windowSystemKey(keys)\n"
      "Type keys (as for sendKey()) as the window system delivers them: to the window that has the keyboard focus, "
      "where Qt gives them to its focus widget, after the shortcuts; the modifier keys are pressed before a key and "
      "released after it, as QTest does. Needs the real focus (NATRON_TEST_NO_FOCUS=0)." },
    { "keyEvent", py_keyEvent, METH_VARARGS,
      "keyEvent(target, type, key, modifiers='')\n"
      "Send one key press (type 'press') or release ('release') of key (a key in QKeySequence portable text, or "
      "'Shift', 'Ctrl', 'Alt' or 'Meta' for a modifier key) to target (as for sendKey()), without shortcuts: e.g. "
      "a modifier key held during pen events." },
    { "hasFocus", py_hasFocus, METH_VARARGS,
      "hasFocus(target) -> bool\n"
      "Whether target (as for penEvent()), resolved through its focus proxies, has the keyboard focus." },
    { "syntheticFocus", py_syntheticFocus, METH_NOARGS,
      "syntheticFocus() -> bool\n"
      "True with the synthetic keyboard focus (NATRON_TEST_NO_FOCUS, the default in test mode), False with the real "
      "one (NATRON_TEST_NO_FOCUS=0)." },
    { "neatRenderPending", py_neatRenderPending, METH_VARARGS,
      "neatRenderPending(nodeName) -> bool\n"
      "Whether the neat render of the last paint stroke of that RotoPaint node is asked for or running." },
    { "draftRender", py_draftRender, METH_NOARGS,
      "draftRender() -> bool\n"
      "Whether the viewers render in draft mode, as during a drag of an overlay." },
    { "setFocus", py_setFocus, METH_VARARGS,
      "setFocus(target, reason='other')\n"
      "A programmatic setFocus() on target (as for penEvent()), as a Python callback or Natron's code can do during a "
      "drag, which no user action can; the synthetic focus follows. reason 'mouse' gives the focus that Qt gives for a "
      "mouse wheel (Qt::MouseFocusReason)." },
    { "setWindowActive", py_setWindowActive, METH_VARARGS,
      "setWindowActive(target, active)\n"
      "Deactivate the window of target (active False), as when the user switches to another application: its focus "
      "widget loses the focus, and gets it back when the window is activated again (active True), or a key or a "
      "press in that window activates it." },
    { "getDisplayedPixel", py_getDisplayedPixel, METH_VARARGS,
      "getDisplayedPixel(viewer, x, y) -> (r, g, b, a)\n"
      "The 8-bit colour displayed by the viewer at the canvas coordinates (x, y), after the display LUT." },
    { "holdQuitAfterGuiClosing", py_holdQuitAfterGuiClosing, METH_VARARGS,
      "holdQuitAfterGuiClosing(seconds, afterProjectReset=False)\n"
      "When Natron quits at the end of the test, process the events for that time (at most 60 s) once the window "
      "is closing: before the project is closed, or after it if afterProjectReset is True. The timers of the "
      "panels then fire while the window is closing." },
    { "setDialogAnswers", py_setDialogAnswers, METH_VARARGS,
      "setDialogAnswers(answers)\n"
      "The answers of the next modal dialogs and menus, in order: a button name (e.g. 'yes', 'ok') clicks that "
      "button of a dialog, a text triggers that item of a menu, and a callable is called with (title, text, "
      "className) and returns one of those, or None if it handled the window itself. A dialog or menu that "
      "gets no answer is closed, and fails the test." },
    { "getDialogLog", py_getDialogLog, METH_NOARGS,
      "getDialogLog() -> list of dict\n"
      "The modal dialogs and menus shown so far: dicts with the keys type ('dialog' or 'menu' when answered, "
      "'unexpected' when closed), title, text and answer (the button name or menu item, 'handler' when a "
      "callable handled it, or 'reject')." },
    { "clearDialogLog", py_clearDialogLog, METH_NOARGS,
      "clearDialogLog()\nClear the dialog log." },
    { "getMessageLog", py_getMessageLog, METH_NOARGS,
      "getMessageLog() -> list of str\n"
      "The Qt messages (qDebug(), qWarning()...) logged so far by any thread, without their type." },
    { "clearMessageLog", py_clearMessageLog, METH_NOARGS,
      "clearMessageLog()\nClear the message log." },
    // Node Graph (#2316)
    { "getEdgeLine", py_getEdgeLine, METH_VARARGS,
      "getEdgeLine(node, inputNb) -> ((x1, y1), (x2, y2)) or None\n"
      "The arrow of the input inputNb of node (its fully qualified name), or its output arrow (inputNb -1), in "
      "the node graph coordinates of penEvent(): (x1, y1) is the end at the node, (x2, y2) the other end. "
      "None if the arrow is hidden." },
    { "isEdgeDashed", py_isEdgeDashed, METH_VARARGS,
      "isEdgeDashed(node, inputNb) -> bool\n"
      "Whether the arrow of the input inputNb of node (its fully qualified name) is drawn dashed." },
    { "isEdgeFaded", py_isEdgeFaded, METH_VARARGS,
      "isEdgeFaded(node, inputNb) -> bool\n"
      "Whether the arrow of the input inputNb of node (its fully qualified name) is drawn faded, as that of an "
      "optional input." },
    { "getNodeBadges", py_getNodeBadges, METH_VARARGS,
      "getNodeBadges(node) -> dict\n"
      "What the node graph shows of the state of node (its fully qualified name): disabled (its cross is drawn), "
      "message (the badge of its persistent message is shown) and toolTip (the node's tool tip: the message)." },
    { "getEdgeStyle", py_getEdgeStyle, METH_VARARGS,
      "getEdgeStyle(node, inputNb) -> dict\n"
      "How the arrow of the input inputNb of node (its fully qualified name), its output arrow (inputNb -1), or the "
      "connection hint of its node graph to an input (-2) or from an output (-3), is drawn when it is not selected, "
      "highlighted or rendering: width (the pen width), color (r, g, b, a), from 0 to 1, and dpiScale (the interface "
      "scale that the width preference is multiplied by)." },
    { "getEdgeStateColor", py_getEdgeStateColor, METH_VARARGS,
      "getEdgeStateColor(node, inputNb, state) -> (r, g, b, a)\n"
      "The colour of the arrow of the input inputNb of node (its fully qualified name), or of its output arrow (inputNb "
      "-1), when it is in state: 'selected', 'highlighted' (a connection hint) or 'rendering', from 0 to 1, whatever "
      "its state is now." },
    { "getVisibleRect", py_getVisibleRect, METH_VARARGS,
      "getVisibleRect(graph='NodeGraph') -> (x, y, width, height)\n"
      "The part of a node graph (as for penEvent()) shown in its view, in the node graph coordinates of "
      "penEvent()." },
    // Preferences (#2316)
    { "getThemeColors", py_getThemeColors, METH_VARARGS,
      "getThemeColors(theme) -> dict\n"
      "The colours of the 'dark' or 'light' theme, whatever the selected one: the value in that theme of each "
      "Appearance colour preference, by script name: (r, g, b) or (r, g, b, a), as many values from 0 to 1 as the "
      "preference has." },
    // Viewer
    { "getOverlayInfo", py_getOverlayInfo, METH_VARARGS,
      "getOverlayInfo(viewer) -> list of dict\n"
      "The overlays that the viewer drew at its last redraw, in drawing order: dicts with the keys node (its fully "
      "qualified name), kind ('ofx' for the interact of a node that is an OpenFX effect, 'node' for the overlay of a "
      "built-in node such as Roto, Tracker, or the OpenFX reader or writer inside a Read or Write node, 'host' for a "
      "handle that Natron draws for a parameter), param (the parameter of a 'host' handle, else None) and time (the time "
      "at which it was drawn)." },
    { "wheelEvent", (PyCFunction)(void (*)(void))py_wheelEvent, METH_VARARGS | METH_KEYWORDS,
      "wheelEvent(target, x, y, delta, modifiers='')\n"
      "Turn the mouse wheel by delta (120 is one notch, positive away from the user) at (x, y) in target (as for "
      "penEvent())." },
    { "cursorPos", py_cursorPos, METH_NOARGS,
      "cursorPos() -> (x, y)\n"
      "The global position of the mouse cursor for Natron: that of the last pen event, or where Natron moved the "
      "cursor since." },
    { "getTreeItemPosition", py_getTreeItemPosition, METH_VARARGS,
      "getTreeItemPosition(tree, path) -> (x, y)\n"
      "The centre of the visible item at path (the item texts separated by '/', e.g. 'Transform1/Translate/x') "
      "of the tree with that object name (e.g. 'CurveEditorTree', 'DopeSheetHierarchy'), in the coordinates "
      "that penEvent() takes for the tree. Its parents are expanded and it is scrolled into view." },
    { "getWidgetPosition", py_getWidgetPosition, METH_VARARGS,
      "getWidgetPosition(target, x, y) -> (wx, wy, width, height)\n"
      "The position in the target widget (as for penEvent()) of the target coordinates (x, y), e.g. the curve "
      "coordinates of the Curve Editor, and the size of the widget: (x, y) is visible if 0 <= wx < width and "
      "0 <= wy < height." },
    { "getTimelineCachedFrames", py_getTimelineCachedFrames, METH_VARARGS,
      "getTimelineCachedFrames(viewer='Viewer1') -> list of int\n"
      "The frames shown as cached (in RAM or on disk) on the timeline of the viewer, in increasing order." },
    { "getCurveEditorSelection", py_getCurveEditorSelection, METH_NOARGS,
      "getCurveEditorSelection() -> list of dict\n"
      "The selected keyframes of the Curve Editor: dicts with the keys curve (the curve name, e.g. "
      "'Translate.x'), time, value, and leftTangent and rightTangent (the curve coordinates of the handles of "
      "its derivatives)." },
    { "getDopeSheetSelectionCount", py_getDopeSheetSelectionCount, METH_NOARGS,
      "getDopeSheetSelectionCount() -> int\n"
      "The number of keyframes selected in the Dope Sheet." },
    { "getDopeSheetClip", py_getDopeSheetClip, METH_VARARGS,
      "getDopeSheetClip(node) -> (start, end) or None\n"
      "The times of the left and right edges of the clip that the Dope Sheet draws for a node (a Read, a time node "
      "or a group; node: its fully qualified name; end is one frame after the last frame shown), or None if it has "
      "none." },
    { "restartRenderTask", py_restartRenderTask, METH_VARARGS,
      "restartRenderTask(nodeName)\n"
      "Restarts the Progress panel task of the render of the node of that fully qualified name, as its Restart button "
      "does: a finished task renders its frame range again, a paused one goes on from the first frame of the task that "
      "was not rendered. ValueError if the node has no task." },
    { "renderTaskMessage", py_renderTaskMessage, METH_VARARGS,
      "renderTaskMessage(nodeName) -> str\n"
      "The Task column of the Progress panel task of the render of the node of that fully qualified name: the file "
      "that the render writes (the Proxy File of a render at a render scale). ValueError if the node has no task." },
    { "getPluginFlags", py_getPluginFlags, METH_VARARGS,
      "getPluginFlags(pluginID, majorVersion=-1) -> dict\n"
      "The flags of a plug-in version that Preferences > Plug-ins edits (the one that a new node of majorVersion gets, "
      "-1: the highest; AppManager::getPluginBinary()): version ('major.minor'), activated "
      "(Enabled), renderScale (R-S), multiThreading (M-T), gpu (a dict: for each GPU API name, e.g. 'OpenGL', "
      "whether it is enabled), gpuSupported (for each GPU API name, whether the plug-in supports it) and "
      "deprecated." },
    { "getUndoStack", py_getUndoStack, METH_VARARGS,
      "getUndoStack(target) -> dict\n"
      "The undo stack of a node's settings panel (target: the Effect or its fully qualified name) or of a "
      "panel ('nodeGraph' or 'NodeGraph', 'curveEditor', 'dopeSheetEditor'): {'index': the number of commands that can be "
      "undone, 'commands': their texts, oldest first}." },
    { 0, 0, 0, 0 }
};

// The Python part of the module: skip(), drag() and the test runner.
const char* guiTestPythonSource =
    "class Skip(Exception):\n"
    "    \"\"\"Raised by skip(): the test cannot run here (exit status 77).\"\"\"\n"
    "    pass\n"
    "\n"
    "def skip(reason):\n"
    "    \"\"\"Stop the test, which is reported as skipped (exit status 77).\"\"\"\n"
    "    raise Skip(reason)\n"
    "\n"
    "def requireInteractive(reason='needs the real focus or mouse'):\n"
    "    \"\"\"Skip the test unless NATRON_TEST_INTERACTIVE=1 (Xvfb on CI, a VM, or an explicit opt-in).\"\"\"\n"
    "    import os\n"
    "    if os.environ.get('NATRON_TEST_INTERACTIVE') != '1':\n"
    "        raise Skip('interactive test (%s): set NATRON_TEST_INTERACTIVE=1 to run it' % reason)\n"
    "\n"
    "def drag(target, x0, y0, x1, y1, steps=10, button='left', modifiers=''):\n"
    "    \"\"\"Drag in target (see penEvent()) from (x0, y0) to (x1, y1).\"\"\"\n"
    "    penEvent(target, 'move', x0, y0, 'none', modifiers)\n"
    "    penEvent(target, 'press', x0, y0, button, modifiers)\n"
    "    for i in range(1, steps + 1):\n"
    "        t = float(i) / steps\n"
    "        penEvent(target, 'move', x0 + (x1 - x0) * t, y0 + (y1 - y0) * t, 'none', modifiers)\n"
    "    penEvent(target, 'release', x1, y1, button, modifiers)\n"
    "\n"
    "class _StderrTee(object):\n"
    "    \"\"\"The sys.stderr of a test: it writes to the terminal and keeps the text, for stderrText().\"\"\"\n"
    "    def __init__(self, stream):\n"
    "        self._stream = stream\n"
    "        self.value = ''\n"
    "    def write(self, txt):\n"
    "        self.value += txt\n"
    "        return self._stream.write(txt)\n"
    "    def __getattr__(self, name):\n"
    "        return getattr(self._stream, name)\n"
    "\n"
    "_stderr = None\n"
    "\n"
    "def stderrText():\n"
    "    \"\"\"What was written to sys.stderr since the test started or since clearStderrText(), the Python\n"
    "    tracebacks that Natron prints included (not what C++ code writes to the standard error).\"\"\"\n"
    "    return _stderr.value if _stderr is not None else ''\n"
    "\n"
    "def clearStderrText():\n"
    "    \"\"\"Forget what stderrText() returns.\"\"\"\n"
    "    if _stderr is not None:\n"
    "        _stderr.value = ''\n"
    "\n"
    "def _run(path, timeout=0):\n"
    "    global _stderr\n"
    "    import faulthandler, os, sys, traceback\n"
    "    import NatronGui\n"
    "    saved = (sys.stdout, sys.stderr)\n"
    "    # the GUI redirects the output to the Script Editor: print to the terminal\n"
    "    if sys.__stdout__ is not None:\n"
    "        sys.stdout = sys.__stdout__\n"
    "    if sys.__stderr__ is not None:\n"
    "        _stderr = _StderrTee(sys.__stderr__)\n"
    "        sys.stderr = _stderr\n"
    "    status = 1\n"
    "    if timeout > 0 and sys.__stderr__ is not None:\n"
    "        # if the main thread is blocked, so that the watchdog timer can't fire: print the\n"
    "        # tracebacks and exit (from another thread)\n"
    "        faulthandler.dump_traceback_later(timeout + 10, exit=True, file=sys.__stderr__)\n"
    "    try:\n"
    "        d = os.path.dirname(path)\n"
    "        if d not in sys.path:\n"
    "            sys.path.insert(0, d)\n"
    "        g = {'__name__': '__main__', '__file__': path, '__builtins__': __builtins__,\n"
    "             'app': NatronGui.natron.getGuiInstance(0)}\n"
    "        with open(path, encoding='utf-8') as f:\n"
    "            code = compile(f.read(), path, 'exec')\n"
    "        exec(code, g)\n"
    "        status = 0\n"
    "    except Skip as e:\n"
    "        print('SKIP: %s' % e)\n"
    "        status = 77\n"
    "    except SystemExit as e:\n"
    "        status = e.code if isinstance(e.code, int) else (0 if e.code is None else 1)\n"
    "        if status < 0 or status > 255:\n"
    "            status = 1  # an exit status is 0-255: 256 would be 0, a pass\n"
    "    except BaseException:\n"
    "        traceback.print_exc()\n"
    "        status = 1\n"
    "    finally:\n"
    "        faulthandler.cancel_dump_traceback_later()\n"
    "        sys.stdout.flush()\n"
    "        sys.stderr.flush()\n"
    "        (sys.stdout, sys.stderr) = saved\n"
    "    return status\n";

PyModuleDef guiTestModule = {
    PyModuleDef_HEAD_INIT,
    NATRON_GUI_TEST_PYTHON_MODULE_NAME,
    "Test-only functions for the GUI tests (Natron --test script.py).\n"
    "Not part of the Natron Python API: only available in test mode.",
    -1,
    guiTestMethods,
    0, 0, 0, 0
};

PyObject*
PyInit_NatronGuiTest()
{
    PyObject* module = PyModule_Create(&guiTestModule);

    if (!module) {
        return 0;
    }
    PyObject* dict = PyModule_GetDict(module); // borrowed
    PyObject* r = PyRun_String(guiTestPythonSource, Py_file_input, dict, dict);
    if (!r) {
        Py_DECREF(module);

        return 0;
    }
    Py_DECREF(r);

    return module;
}

void
runTestScript(const QString& path)
{
    int status = 1;
    // Watchdog: a test that blocks (e.g. on a window that is not modal) fails instead of running until
    // the ctest timeout. NATRON_TEST_TIMEOUT is in seconds (default 120). The timer fires in the nested
    // event loops (waitIdle(), dialogs, menus).
    int timeoutSec = 120;
    if ( qEnvironmentVariableIsSet("NATRON_TEST_TIMEOUT") ) {
        bool ok = false;
        const int t = qgetenv("NATRON_TEST_TIMEOUT").toInt(&ok);
        if (ok && t > 0) {
            timeoutSec = t;
        }
    }
    QTimer* watchdog = new QTimer(qApp);
    watchdog->setSingleShot(true);
    QObject::connect( watchdog, &QTimer::timeout, [path, timeoutSec]() {
        std::cout << "NatronGuiTest: " << path.toStdString() << ": FAIL: timeout after " << timeoutSec
                  << " s (NATRON_TEST_TIMEOUT)" << std::endl;
        std::cout.flush();
        {
            // where the script is (it called a function that processes the events, e.g. waitIdle())
            PythonGILLocker pgl;
            PyRun_SimpleString("import faulthandler, sys\n"
                               "faulthandler.dump_traceback(sys.__stderr__ or sys.stderr, all_threads=True)\n");
        }
        std::fflush(0);
        // the test is blocked: nothing can be closed cleanly (no auto-save was written in test mode)
        std::_Exit(1);
    } );
    watchdog->start(timeoutSec * 1000);
    {
        // the script processes events (waitIdle()...): natron.quit() and the close requests wait
        // until it returns
        AppManager::NestedEventLoopRAII nestedLoop;
        PythonGILLocker pgl;
        PyObject* module = PyImport_ImportModule(NATRON_GUI_TEST_PYTHON_MODULE_NAME);
        PyObject* r = module ? PyObject_CallMethod( module, "_run", "si", path.toStdString().c_str(), timeoutSec ) : 0;
        if (r) {
            status = (int)PyLong_AsLong(r);
            Py_DECREF(r);
        }
        if ( PyErr_Occurred() ) {
            PyErr_Print();
            status = 1;
        }
        Py_XDECREF(module);
    }
    // the undo groups that the test left open end with it
    AppInstancePtr topLevel = appPTR->getTopLevelInstance();
    if (topLevel) {
        topLevel->closeUndoGroups("end of the GUI test", true);
    }
    if ( (status == 0) && appPTR->isQuitRequested() ) {
        // the script called natron.quit(n): n is the exit status, unless the script failed afterwards
        status = appPTR->getRequestedExitCode();
    }
    watchdog->stop();
    watchdog->deleteLater();
    // an unexpected dialog fails the test, even a skipped one (it would hide it)
    if ( ( (status == 0) || (status == 77) ) && (state().unexpectedDialogs > 0) ) {
        std::cout << "NatronGuiTest: " << state().unexpectedDialogs << " unexpected dialog(s)" << std::endl;
        status = 1;
    }
    std::cout << "NatronGuiTest: " << path.toStdString() << ": "
              << ( (status == 0) ? "PASS" : (status == 77) ? "SKIP" : "FAIL" ) << std::endl;
    // as natron.quit(status): close the projects without asking to save them, and exit with status
    appPTR->requestQuit(status);
}
} // anonymous namespace

namespace GuiTest {
void
focusGivenByMouse(QWidget* w)
{
    if ( !w || !appPTR || !appPTR->isTestMode() || !GuiApplicationManager::isGuiTestNoFocus() ) {
        return;
    }
    giveSyntheticFocus(w, Qt::OtherFocusReason);
}

void
clearFocus(QWidget* w)
{
    w->clearFocus();
    if ( !appPTR || !appPTR->isTestMode() || !GuiApplicationManager::isGuiTestNoFocus() ) {
        return;
    }
    // with the synthetic focus, w has no real focus, and its clearFocus() sends nothing: the FocusOut that Qt sends
    QPointer<QWidget>& focused = state().focused;
    if (focused == w) {
        focused.clear();
        QFocusEvent out(QEvent::FocusOut, Qt::OtherFocusReason);
        QCoreApplication::sendEvent(w, &out);
    }
}

void
setMessageBoxTitle(QMessageBox* box,
                   const QString& title)
{
    box->setWindowTitle(title);
    box->setProperty(kMessageBoxTitleProperty, title);
}

QPoint
cursorPos()
{
    if ( appPTR && appPTR->isTestMode() ) {
        if ( !state().cursorPosSet ) {
            // before the first pen event: the centre of the main window, so that a node created at the
            // cursor lands in the node graph and a dialog opened at the cursor is on the screen
            Gui* gui = getGui();
            if (gui) {
                return gui->mapToGlobal( gui->rect().center() );
            }
        }

        if ( !GuiApplicationManager::isGuiTestNoFocus() && state().cursorPosSet &&
             (QCursor::pos() != state().realPointerAtPenEvent) ) {
            // with the real focus, the real pointer moved since the last pen event (the window system's events, e.g.
            // XTest's, which the pen events don't move): it is the cursor
            return QCursor::pos();
        }

        return state().cursorPos;
    }

    return QCursor::pos();
}

bool
moveCursor(const QPoint& pos)
{
    if ( appPTR && appPTR->isTestMode() && GuiApplicationManager::isGuiTestNoFocus() ) {
        state().cursorPos = pos;
        state().cursorPosSet = true;

        return true;
    }
    const QString platform = QGuiApplication::platformName();
    if ( ( platform != QLatin1String("xcb") ) && ( platform != QLatin1String("windows") ) ) {
        return false;
    }
    QCursor::setPos(pos);

    return true;
}

QWidget*
focusWidget()
{
    if ( appPTR && appPTR->isTestMode() && GuiApplicationManager::isGuiTestNoFocus() ) {
        return state().focused.data();
    }

    return QApplication::focusWidget();
}

QWidget*
windowFocusWidget(const QWidget* window)
{
    if (!window) {
        return 0;
    }
    if ( appPTR && appPTR->isTestMode() && GuiApplicationManager::isGuiTestNoFocus() ) {
        const GuiTestState& s = state();
        for (std::size_t i = 0; i < s.deactivated.size(); ++i) {
            if (s.deactivated[i].first == window) {
                return s.deactivated[i].second.data();
            }
        }

        return ( s.focused && (s.focused->window() == window) ) ? s.focused.data() : 0;
    }

    return window->focusWidget();
}

QWidget*
activeWindow()
{
    if ( appPTR && appPTR->isTestMode() && GuiApplicationManager::isGuiTestNoFocus() ) {
        const GuiTestState& s = state();
        if (!s.focused) {
            return 0;
        }
        QWidget* window = s.focused->window();
        for (std::size_t i = 0; i < s.deactivated.size(); ++i) {
            if (s.deactivated[i].first == window) {
                return 0;
            }
        }

        return window;
    }

    return QApplication::activeWindow();
}

bool
isActiveWindow(const QWidget* w)
{
    if (!w) {
        return false;
    }
    if ( appPTR && appPTR->isTestMode() && GuiApplicationManager::isGuiTestNoFocus() ) {
        const std::vector<std::pair<QPointer<QWidget>, QPointer<QWidget> > >& deactivated = state().deactivated;
        for (std::size_t i = 0; i < deactivated.size(); ++i) {
            if ( deactivated[i].first == w->window() ) {
                return false;
            }
        }

        return true;
    }

    return w->isActiveWindow();
}

Qt::MouseButtons
mouseButtons()
{
    if ( appPTR && appPTR->isTestMode() ) {
        return state().pressedButtons;
    }

    return QGuiApplication::mouseButtons();
}

bool
isTestWindowSystemMouseEvent(const QInputEvent& e)
{
    // the real pointer's events, delivered during the test's (in an event loop that it runs), have the timestamps of
    // the window system
    return state().windowSystemDelivering && ( e.timestamp() == static_cast<ulong>(state().windowSystemTimestamp) );
}

void
execDrag(QDrag* drag,
         Qt::DropActions supportedActions)
{
    if ( appPTR && appPTR->isTestMode() ) {
        if ( state().drag && (state().drag != drag) ) {
            state().drag->deleteLater();
        }
        state().drag = drag;
        state().dragActions = supportedActions;
        state().dragOver.clear();
        state().dragAccepted = false;

        return;
    }
    drag->exec(supportedActions);
}

void
install()
{
    if (PyImport_AppendInittab(NATRON_GUI_TEST_PYTHON_MODULE_NAME, &PyInit_NatronGuiTest) == -1) {
        throw std::runtime_error("Failed to initialize built-in Python module.");
    }
    // from the start: the dialogs shown while Natron loads must not block the test either
    qApp->installEventFilter( new ModalDialogWatcher(qApp) );
    messageLog().previousHandler = qInstallMessageHandler(&recordMessage);
}

void
nodeCreated(const NodePtr& node)
{
    if ( node && heldRenders().hold ) {
        heldRenders().setters.push_back( std::make_shared<RenderingFlagSetter>(node) );
    }
}

void
holdQuitAfterGuiClosing(bool afterProjectReset)
{
    if ( !appPTR || !appPTR->isTestMode() || (state().quitHoldMs <= 0) ||
         (state().quitHoldAfterProjectReset != afterProjectReset) ) {
        return;
    }
    AppManager::NestedEventLoopRAII nestedLoop;
    QEventLoop loop;
    QTimer::singleShot( state().quitHoldMs, &loop, &QEventLoop::quit );
    loop.exec();
}

void
checkPanelsAtGuiClosing(const Gui* gui)
{
    if ( !gui || !appPTR || !appPTR->isTestMode() ) {
        return;
    }
    const RegisteredTabs& tabs = gui->getRegisteredTabs();
    bool failed = false;
    for (RegisteredTabs::const_iterator it = tabs.begin(); it != tabs.end(); ++it) {
        if ( it->second.first && it->second.first->getGui() ) {
            std::cout << "NatronGuiTest: FAIL: the panel " << it->first << " still has the Gui once it is closing"
                      << std::endl;
            failed = true;
        }
    }
    if (failed) {
        // once, whatever the test's own status (a skip included)
        appPTR->requestQuit(1);
    }
}

void
scheduleTestScript(const QString& path)
{
    QTimer::singleShot(0, qApp, [path]() {
        runTestScript(path);
    });
}

} // namespace GuiTest

NATRON_NAMESPACE_EXIT
