# This Source Code Form is subject to the terms of the Mozilla Public
# License, v. 2.0. If a copy of the MPL was not distributed with this
# file, You can obtain one at http://mozilla.org/MPL/2.0/.
# Created by Alexandre GAUTHIER-FOICHAT on 01/27/2015.
"""An example initGui.py: a player panel and an icon viewer.

Natron runs initGui.py at startup in GUI mode, before any project exists: the
script defines the panels and the functions that create them, and registers a
menu command. The player is made of user parameters, the icon viewer of Qt
widgets. Projects save the function names in their layout: keep them when you
change the functions.
"""

import __main__

# qtpy picks the Qt binding that Natron was built with: PySide2 (Qt 5) or
# PySide6 (Qt 6)
from qtpy import QtCore, QtGui, QtWidgets

import NatronEngine
import NatronGui

# The variable "natron" (a PyGuiApplication) gives access to the application
from NatronGui import natron


def myPlayerParamChangedCallback(paramName, app, userEdited):
    """Called by Natron when a parameter of the player changes.

    Args:
        paramName: the script-name of the parameter that changed.
        app: the application instance of the panel.
        userEdited: whether the user changed the value (rather than a script).
    """
    viewer = app.getViewer("Viewer1")
    if viewer is None:
        return
    if paramName == "previous":
        viewer.seek(viewer.getCurrentFrame() - 1)
    elif paramName == "backward":
        viewer.startBackward()
    elif paramName == "forward":
        viewer.startForward()
    elif paramName == "next":
        viewer.seek(viewer.getCurrentFrame() + 1)
    elif paramName == "stop":
        viewer.pause()


def createMyPlayer(app=None):
    """Creates the player panel of an application instance.

    Args:
        app: the application instance. Natron calls the function without it
            when it restores the layout of a project, once it has set the
            variable app of __main__ to the instance.
    """
    if app is None:
        app = __main__.app
    player = NatronGui.PyPanel("fr.inria.myplayer", "My Player", True, app)
    app.player = player
    player.previousFrameButton = player.createButtonParam("previous",
                                                          "Previous")
    player.previousFrameButton.setAddNewLine(False)

    player.playBackwardButton = player.createButtonParam("backward", "Rewind")
    player.playBackwardButton.setAddNewLine(False)

    player.stopButton = player.createButtonParam("stop", "Pause")
    player.stopButton.setAddNewLine(False)

    player.playForwardButton = player.createButtonParam("forward", "Play")
    player.playForwardButton.setAddNewLine(False)

    player.nextFrameButton = player.createButtonParam("next", "Next")

    player.helpLabel = player.createStringParam("help", "Help")
    player.helpLabel.setType(
        NatronEngine.StringParam.TypeEnum.eStringTypeLabel)
    player.helpLabel.set(
        "<br><b>Previous:</b> Seek the previous frame on the timeline</br>"
        "<br><b>Rewind:</b> Play backward</br>"
        "<br><b>Pause:</b> Pauses the playback</br>"
        "<br><b>Play:</b> Play forward</br>"
        "<br><b>Next:</b> Seek the next frame on the timeline</br>")

    player.refreshUserParamsGUI()
    player.setParamChangedCallback("myPlayerParamChangedCallback")

    # Add it to the "pane2" tab widget
    app.pane2.appendTab(player)

    # Register the tab to the application, so that it is saved into the layout
    # of the project and appears in the Panes sub-menu of the "Manage layout"
    # button (in the top left-hand corner of each tab widget)
    app.registerPythonPanel(player, "createMyPlayer")


class IconViewer(NatronGui.PyPanel):
    """A small panel to load and view icons and images."""

    # A custom signal
    userFileChanged = QtCore.Signal()

    # Slots are decorated:
    # https://doc.qt.io/qtforpython-6/tutorials/basictutorial/signals_and_slots.html

    @QtCore.Slot()
    def onButtonClicked(self):
        """Called when the user clicks the button."""
        location = self.currentApp.getFilenameDialog(
            ("jpg", "png", "bmp", "tif"))
        if location:
            self.locationEdit.setText(location)

            # Save the file
            self.onUserDataChanged()

        self.userFileChanged.emit()

    @QtCore.Slot()
    def onLocationEditEditingFinished(self):
        """Called when the user finishes editing the line edit.

        That is, when Return is pressed or the line edit loses the focus.
        """
        # Save the file
        self.onUserDataChanged()
        self.userFileChanged.emit()

    @QtCore.Slot()
    def onFileChanged(self):
        """Called when the custom userFileChanged signal is emitted."""
        self.label.setPixmap(QtGui.QPixmap(self.locationEdit.text()))

    def __init__(self, scriptName, label, app):
        # Initialize the base class first, or signals and slots don't work
        NatronGui.PyPanel.__init__(self, scriptName, label, False, app)

        # Store the application instance: the variable app may point to
        # another one when a slot is called later on
        self.currentApp = app

        # Set the layout
        self.setLayout(QtWidgets.QVBoxLayout())

        # Create a widget container for the line edit and the button
        fileContainer = QtWidgets.QWidget(self)
        fileLayout = QtWidgets.QHBoxLayout()
        fileContainer.setLayout(fileLayout)

        # Create the line edit, make it expand horizontally
        policy = QtWidgets.QSizePolicy.Policy
        self.locationEdit = QtWidgets.QLineEdit(fileContainer)
        self.locationEdit.setSizePolicy(policy.Expanding, policy.Preferred)

        # Create a push button
        self.button = QtWidgets.QPushButton(fileContainer)
        # Decorate it with the open-file pixmap built into Natron
        pixmaps = NatronEngine.Natron.PixmapEnum
        buttonPixmap = natron.getIcon(pixmaps.NATRON_PIXMAP_OPEN_FILE)
        self.button.setIcon(QtGui.QIcon(buttonPixmap))

        # Add the widgets to the layout
        fileLayout.addWidget(self.locationEdit)
        fileLayout.addWidget(self.button)

        # Use a QLabel to display the images
        self.label = QtWidgets.QLabel(self)

        # Initialize the label with the icon of Natron
        natronPixmap = natron.getIcon(pixmaps.NATRON_PIXMAP_APP_ICON)
        self.label.setPixmap(natronPixmap)
        # The built-in icons of Natron are in its resources
        self.locationEdit.setText(
            ":/Resources/Images/natronIcon256_linux.png")

        # Make it expand in both directions, so that it takes all the space
        self.label.setSizePolicy(policy.Expanding, policy.Expanding)

        # Add the widgets to the layout
        self.layout().addWidget(fileContainer)
        self.layout().addWidget(self.label)

        # Make the signal/slot connections
        self.button.clicked.connect(self.onButtonClicked)
        self.locationEdit.editingFinished.connect(
            self.onLocationEditEditingFinished)
        self.userFileChanged.connect(self.onFileChanged)

    def save(self):
        """Overrides PyPanel.save(): saves the file name."""
        return self.locationEdit.text()

    def restore(self, data):
        """Overrides PyPanel.restore(): restores the current image."""
        self.locationEdit.setText(data)
        self.label.setPixmap(QtGui.QPixmap(data))


def createIconViewer(app=None):
    """Creates the icon viewer panel of an application instance, once.

    Args:
        app: the application instance. Natron calls the function without it
            from the menu command and when it restores the layout of a
            project, once it has set the variable app of __main__ to the
            instance. From the Script Editor, pass it (app1).
    """
    if app is None:
        app = __main__.app
    if hasattr(app, "p"):
        # The icon viewer already exists: setting app.p again would destroy
        # the previous widget and create a new one, which isn't needed. The
        # message is shown in the Script Editor.
        print("The icon viewer already exists")
        return

    # Create the icon viewer
    app.p = IconViewer("fr.inria.iconViewer", "Icon viewer", app)

    # Add it to the "pane2" tab widget
    app.pane2.appendTab(app.p)

    # Register the tab to the application, so that it is saved into the layout
    # of the project and appears in the Panes sub-menu of the "Manage layout"
    # button (in the top left-hand corner of each tab widget)
    app.registerPythonPanel(app.p, "createIconViewer")


def onProjectCreatedCallback(app):
    """Creates the panels of each new project.

    Set it in the "After project created" parameter of the Python tab of the
    Preferences.

    Args:
        app: the application instance of the new project.
    """
    createIconViewer(app)
    createMyPlayer(app)


# Add a custom menu entry with a shortcut to create the icon viewer
natron.addMenuCommand("Inria/Scripts/IconViewer", "createIconViewer",
                      QtCore.Qt.Key.Key_L,
                      QtCore.Qt.KeyboardModifier.ShiftModifier)
