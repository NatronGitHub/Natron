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

#ifndef Gui_GuiTest_h
#define Gui_GuiTest_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <QtCore/QPoint>
#include <QtCore/QString>

#include "Engine/EngineFwd.h"
#include "Gui/GuiFwd.h"

class QDrag;
class QInputEvent;
class QMessageBox;
class QWidget;


NATRON_NAMESPACE_ENTER

/**
 * @brief GUI test mode (Natron --test script.py).
 *
 * The test-only Python module NatronGuiTest (synthetic events, idle wait, dialog answers) is
 * only available in test mode, so that the public Python API does not grow test hooks.
 * See Documentation/source/devel/guitesting.rst.
 **/
namespace GuiTest {
/**
 * @brief The mouse gave w the keyboard focus (PanelWidget::enterEventBase(), which called w->setFocus()): in test
 * mode without the focus (NATRON_TEST_NO_FOCUS), the synthetic focus follows, as the real one does in an active
 * window. Nothing otherwise.
 **/
void focusGivenByMouse(QWidget* w);

/**
 * @brief w->clearFocus(), for a widget that refuses the focus in its focusInEvent(): in test mode without the focus
 * (NATRON_TEST_NO_FOCUS), where w has no real focus and clearFocus() sends nothing, the synthetic focus leaves w too,
 * with the FocusOut that Qt sends.
 **/
void clearFocus(QWidget* w);

/**
 * @brief The global position of the mouse cursor, for the code that places or zooms things at the cursor:
 * QCursor::pos(), or in test mode (Natron --test) the position of the last synthetic pen event
 * (NatronGuiTest.penEvent()), since the real cursor is the user's and the tests must not depend on it.
 **/
QPoint cursorPos();

/**
 * @brief Asks the window system to move the mouse cursor to the global position pos (QCursor::setPos()), or, in test
 * mode without the focus (NATRON_TEST_NO_FOCUS), moves only the position that cursorPos() returns. Returns false if it
 * can't be asked: only X11 and Windows let an application move the cursor (Wayland doesn't, and macOS may ask the user
 * for a permission first). true doesn't mean that the cursor moves: an X server may ignore the request (Xwayland), and
 * the mouse events already queued have the old position.
 **/
bool moveCursor(const QPoint& pos);

/**
 * @brief The widget that has the keyboard focus: QApplication::focusWidget(), or in test mode without the focus
 * (NATRON_TEST_NO_FOCUS) the widget of the last synthetic FocusIn (the target of the last NatronGuiTest key event
 * or press). As in Qt, it is already the new focus widget when the old one gets its FocusOut.
 **/
QWidget* focusWidget();

/**
 * @brief The widget of window that has, or gets back when window is activated, the keyboard focus:
 * QWidget::focusWidget(), or in test mode without the focus (NATRON_TEST_NO_FOCUS) the synthetic one (the focus
 * widget kept by NatronGuiTest.setWindowActive() for a deactivated window).
 **/
QWidget* windowFocusWidget(const QWidget* window);

/**
 * @brief Gives box the title title, and keeps it for the dialog records of the tests (NatronGuiTest.getDialogLog()):
 * on macOS, QMessageBox ignores its title (QMessageBox::setWindowTitle()), as the macOS guidelines require.
 **/
void setMessageBoxTitle(QMessageBox* box, const QString& title);

/**
 * @brief The active window: QApplication::activeWindow(), or in test mode without the focus (NATRON_TEST_NO_FOCUS)
 * the window of the synthetic focus widget, or none after NatronGuiTest.setWindowActive() deactivated that window
 * (a switch to another application).
 **/
QWidget* activeWindow();

/**
 * @brief Whether the window of w is the active window: QWidget::isActiveWindow(), or in test mode without the
 * focus (NATRON_TEST_NO_FOCUS), where no window is really activated, unless NatronGuiTest.setWindowActive()
 * deactivated it.
 **/
bool isActiveWindow(const QWidget* w);

/**
 * @brief The mouse buttons that are down: QGuiApplication::mouseButtons(), or in test mode those of the
 * synthetic pen events (NatronGuiTest.penEvent()), which Qt does not count.
 **/
Qt::MouseButtons mouseButtons();

/**
 * @brief Whether e is the mouse event that NatronGuiTest.penEvent(windowSystem=True) is delivering through
 * QGuiApplication, as one of the window system (it has the timestamp that penEvent() gave it): in test mode without
 * the focus (NATRON_TEST_NO_FOCUS), the only spontaneous mouse events that reach Natron's windows; those of the real
 * pointer are dropped, also during an event loop that the test's event runs (QMenu::exec()).
 **/
bool isTestWindowSystemMouseEvent(const QInputEvent& e);

/**
 * @brief Starts a drag and drop, as QDrag::exec(supportedActions), which follows the real mouse. In test mode, it
 * returns at once and keeps the drag: the next synthetic pen events (NatronGuiTest.penEvent()) send drag events to
 * their target (enter, leave and move events, and a drop event on release), with the modifiers of the pen event
 * and supportedActions.
 **/
void execDrag(QDrag* drag, Qt::DropActions supportedActions = Qt::MoveAction);

/**
 * @brief Registers the NatronGuiTest built-in module, and starts watching the modal dialogs (an unexpected
 * one fails the test). Must be called before Python is initialized, once qApp exists.
 **/
void install();

/**
 * @brief Runs the test script once the event loop processes events, then quits the application.
 * Natron then quits as natron.quit(status) does (AppManager::requestQuit()).
 **/
void scheduleTestScript(const QString& path);

/**
 * @brief Called for each node created in the GUI: holds it as being rendered while the test asks for it
 * (NatronGuiTest.holdRenderingOfNewNodes()).
 **/
void nodeCreated(const NodePtr& node);

/**
 * @brief For the GUI tests only (NatronGuiTest.holdQuitAfterGuiClosing()): GuiAppInstance::aboutToQuit() calls it
 * twice once the Gui is closing (Gui::notifyGuiClosing()): before it closes the project (afterProjectReset false),
 * and after, right before it processes the remaining events (afterProjectReset true). At the point the test chose,
 * it processes the events for the time the test set, so that the timers of the panels fire there: the quit itself
 * lasts a few milliseconds, during which a timer armed just before can fire (#2491). Does nothing otherwise.
 **/
void holdQuitAfterGuiClosing(bool afterProjectReset);

/**
 * @brief In test mode: GuiAppInstance::aboutToQuit() calls it right after Gui::notifyGuiClosing(). A registered panel
 * that still has its Gui pointer then fails the test (the exit status becomes 1): its timers would use the closing Gui,
 * as the progress panel's did, in no pane, 3 s after a render start (#2532). Does nothing otherwise.
 **/
void checkPanelsAtGuiClosing(const Gui* gui);

} // namespace GuiTest

NATRON_NAMESPACE_EXIT

#endif // Gui_GuiTest_h
