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

#ifndef Gui_ApplicationManagerPrivate_h
#define Gui_ApplicationManagerPrivate_h

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <map>
#include <string>

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCursor>
#include <QFutureWatcher>
#include <QList>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QWidget>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/Variant.h"
#include "Engine/CLArgs.h"
#include "Engine/EngineFwd.h"

#include "Gui/ActionShortcuts.h" // AppShortcuts
#include "Gui/GuiApplicationManager.h" // PythonUserCommand
#include "Gui/NodeClipBoard.h"
#include "Gui/GuiFwd.h"
#include "Gui/PreviewThread.h"

NATRON_NAMESPACE_ENTER

struct KnobsClipBoard
{
    KnobClipBoardType type;
    int dimension;
    KnobIPtr serialization;
};

struct GuiApplicationManagerPrivate
{
    GuiApplicationManager* _publicInterface;
    std::list<PluginGroupNodePtr> _topLevelToolButtons;
    std::unique_ptr<KnobsClipBoard> _knobsClipBoard;
    std::unique_ptr<KnobGuiFactory> _knobGuiFactory;
    QCursor _colorPickerCursor, _linkToCursor, _linkMultCursor;
    SplashScreen* _splashScreen;

    ///We store here the file open request that was made on startup but that
    ///we couldn't handle at that time
    QString _openFileRequest;
    AppShortcuts _actionShortcuts;
    bool _shortcutsChangedVersion;
    QString _fontFamily;
    int _fontSize;
    NodeClipBoard _nodeCB;
    std::list<PythonUserCommand> pythonCommands;

    ///Used temporarily to store startup args while we load fonts
    CLArgs startupArgs;
    std::shared_ptr<QFutureWatcher<void> > fontconfigUpdateWatcher;
    QTimer updateSplashscreenTimer;
    // the appearance changes made since the last pass of the event loop (reloadStylesheets() and the others), applied
    // once by onAppearanceTimerTriggered()
    QTimer appearanceTimer;
    // the colour scheme of the operating system that the System theme was last given, and the timer that checks it
    // again once after the events that may change it (several come for one change)
    SystemColorScheme systemColorScheme = SystemColorScheme::Unknown;
    QTimer systemColorSchemeTimer;
    bool appearanceStylesheet;
    bool appearanceScriptEditor;
    bool appearanceRepaint;
    // the hidden OpenGL widgets of the last repaint: update() does nothing on a hidden widget, and an OpenGL widget
    // shows its last rendering again when it is shown, so they are repainted when they are shown (eventFilter(),
    // their event filter)
    QList<QPointer<QWidget>> staleOpenGLWidgets;
    // a button that opens a dialog and takes no focus (NATRON_KEEPS_FOCUS_ON_PRESS_PROPERTY), pressed: during the
    // press, its focus proxy is the widget that has the focus, so that the press leaves the focus there (eventFilter())
    QPointer<QWidget> pressedButton;
    int fontconfigMessageDots;
    PreviewThread previewRenderThread;
    int dpiX, dpiY;
    std::unique_ptr<DocumentationManager> documentation;


    GuiApplicationManagerPrivate(GuiApplicationManager* publicInterface);

    void createColorPickerCursor();

    void createLinkToCursor();

    void createLinkMultCursor();


    void addStandardKeybind(const std::string & grouping, const std::string & id,
                            const std::string & description, QKeySequence::StandardKey key,
                            const Qt::KeyboardModifiers & fallbackmodifiers, Qt::Key fallbacksymbol);

    void addKeybind(const std::string & grouping, const std::string & id,
                    const std::string & description,
                    const Qt::KeyboardModifiers & modifiers, Qt::Key symbol);

    void addKeybind(const std::string & grouping, const std::string & id,
                    const std::string & description,
                    const Qt::KeyboardModifiers & modifiers, Qt::Key symbol,
                    const Qt::KeyboardModifiers & modifiersMask);

    void addKeybind(const std::string & grouping, const std::string & id,
                    const std::string & description,
                    const Qt::KeyboardModifiers & modifiers1, Qt::Key symbol1,
                    const Qt::KeyboardModifiers & modifiers2, Qt::Key symbol2);

    void addKeybindInternal(const QString & grouping, const QString & id,
                            const QString & description,
                            const std::list<Qt::KeyboardModifiers>& modifiersList,
                            const std::list<Qt::Key>& symbolsList,
                            const Qt::KeyboardModifiers& modifiersMask);

    void removeKeybind(const QString& grouping, const QString& id);

    void addMouseShortcut(const std::string & grouping, const std::string & id,
                          const std::string & description,
                          const Qt::KeyboardModifiers & modifiers, Qt::MouseButton button);

    PluginGroupNodePtr  findPluginToolButtonInternal(const std::list<PluginGroupNodePtr>& children,
                                                                     const PluginGroupNodePtr& parent,
                                                                     const QStringList & grouping,
                                                                     const QString & name,
                                                                     const QStringList & groupingIcon,
                                                                     const QString & iconPath,
                                                                     int major,
                                                                     int minor,
                                                                     bool isUserCreatable);

    void updateFontConfigCache();
};

NATRON_NAMESPACE_EXIT

#endif // ifndef Gui_ApplicationManagerPrivate_h
