.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _getstarted-environment-panes:

Panes and panels
================

**TL;DR:** the Natron window is split into panes, and each pane holds panels
as tabs. The button at the top left of a pane opens its menu: split the pane,
float it in its own window, close it, or bring a panel into it. Drag a tab to
move its panel to another pane, and save the arrangement with
**Layout > Export Layout...**. This page also presents the panels that have
no page of their own: the Script Editor, the histogram, the Project Settings
and the Shortcut Editor.

Summary
-------

Everything in the Natron window, the Viewer, the Node Graph, the Properties
bin, the Curve Editor and the others, is a *panel*. Panels live in *panes*:
rectangular areas of the window, each with a row of tabs at its top, one per
panel. A pane can be split in two, either side by side or one above the
other, and each half is a pane of its own, so the window can be divided as
finely as needed. A pane can also float in a separate window, for example on
a second screen.

The arrangement of panes and panels is the *layout*. Natron saves it with
each project, and it can also be exported to a layout file and imported
again, or set as the layout of every new project in the Preferences.

The Script Editor runs Python commands and shows what Python prints; the
histogram shows the distribution of the values of the image in a Viewer;
the Project Settings panel holds the settings of the whole project; the
Shortcut Editor, in the Preferences, changes the keyboard shortcuts.

Introduction
------------

The first sections of this page describe how the window is organized: the
words *pane*, *tab* and *panel*, then the pane menu, then the ways to move,
split and float panels, and last how to save and load layouts. The other
sections each present one panel: the Script Editor, the histogram, the
Project Settings and the Shortcut Editor. The panels that have their own
page, such as the Viewer or the Node Graph, are listed in
:doc:`getstarted-environment`.

In the shortcuts below, **Ctrl** is the **Cmd** key on macOS, and **Alt** is
the **Option** key. These are the default shortcuts: the
:ref:`Shortcut Editor <getstarted-environment-shortcut-editor>` changes
them. Without a three-button mouse, a left click with :kbd:`Alt`
(:kbd:`Option` on macOS) is a middle click, and a left click with
:kbd:`Control` on macOS (the :kbd:`Meta` or Windows key on Linux and
Windows) is a right click.

Panes, tabs and panels
----------------------

A pane shows one panel at a time: click a tab to show its panel. The
default layout has three panes: the Viewer at the top; the Node Graph, the
Curve Editor and the Dope Sheet as three tabs of the pane below it; and the
Properties bin on the right.

.. mermaid::
   :alt: The Natron window is split into panes. A pane can be split again
         into two panes, or float in its own window. Each pane has tabs,
         and each tab shows one panel.
   :caption: How the window is organized.

   flowchart LR
       W["Natron window"] --> P1["Pane"]
       W --> S["Split pane"]
       S --> P2["Pane"]
       S --> P3["Pane"]
       F["Floating window"] --> P4["Pane"]
       P2 --> T1["Tab: Node Graph"]
       P2 --> T2["Tab: Curve Editor"]

One pane is the *anchor*: new Viewers are created in it, and the panels of
a pane that is closed move to it. In the default layout, it is the Viewer
pane. The last pane of the main window cannot be closed.

The pane menu
-------------

The button at the top left of each pane opens its menu:

Split vertical
  Split the pane in two, one part above the other. The new pane, at the
  bottom, is empty.
Split horizontal
  Split the pane in two, side by side. The new pane, on the right, is empty.
Float pane
  Move the pane to a window of its own. The **Float pane** button at the
  top right of the pane does the same. On the last pane of the main window,
  that button is disabled, and the menu entry moves only the current panel
  to the new window.
Close pane
  Close the pane. Its panels move to the anchor pane; when the closed pane
  is the anchor itself, its panels close. The **Close pane** button at the
  top right of the pane does the same, except on the last pane of the main
  window, where it is disabled.
Hide left toolbar / Show left toolbar
  Show the column of node menus on the left side of the window (see
  :doc:`getstarted-environment-toolbar`) only when the pointer is at the
  left edge of the window, or always.
Hide tabs header / Show tabs header
  Hide or show the row of tabs at the top of the pane, to give more room to
  its panel.
New viewer
  Create a Viewer node and show its Viewer in this pane.
New histogram
  Show a new histogram in this pane (see `The histogram`_).
*Panel* here
  **Node graph here**, **Curve Editor here**, **Dope Sheet Editor here**,
  **Properties bin here**, **Script editor here** and **Progress Panel
  here** move that panel into this pane, from wherever it is.
User panels
  The same for the panels that Python scripts add to Natron (see
  :ref:`pysideExample` in the Developers Guide). This entry is only there
  when such panels exist.
Set this as anchor
  Make this pane the anchor pane.

Moving, splitting and floating panels
-------------------------------------

**Drag a tab** to move its panel:

- Drop it on the tabs of another pane, or in the middle of that pane, to add
  it there as a new tab.
- Drop it near an edge of a pane to split that pane, and to put the panel
  in the new half, on that side. A frame shows where the panel will go
  before you drop it. A pane that has no panel is not split: the panel
  goes into it wherever you drop it.
- Drop it outside any pane, even outside the Natron window, to float it in a
  new window.

A floating window holds panes like the main window: split them, and drag
tabs to them and from them. Closing a floating window closes its panes, and
their panels move to the anchor pane.

These shortcuts act on the pane under the mouse pointer:

- :kbd:`Space`: enlarge the pane to the whole main window, hiding the
  other panes (except the Properties bin, when the pane holds the Node Graph
  or the Curve Editor), and press :kbd:`Space` again to go back (**Show
  Pane Full Screen**). Panes in floating windows don't change.
- :kbd:`Ctrl+T`: show the next tab (**Next Tab**), and
  :kbd:`Ctrl+Shift+T` the previous one (**Previous Tab**).
- :kbd:`Shift+Esc`: close the current tab (**Close Tab**).

The last three are also in the **Layout** menu.

Saving and loading layouts
--------------------------

The **Layout** menu (see :doc:`getstarted-environment-menus`) saves and
loads layouts:

- **Export Layout...** saves the current layout to a layout file, with the
  ``.nl`` extension.
- **Import Layout...** replaces the current layout with that of a layout
  file.
- **Restore Default Layout** goes back to the default layout.

Two preferences, on the **User Interface** page of **Edit > Preferences**,
choose the layout that a project opens with:

- **Default layout file**: the layout file of new projects. When it is
  empty, new projects have the default layout.
- **Load workspace embedded within projects**: a project file also stores
  the layout that it was saved with. When this is checked, opening a project
  also restores that layout; otherwise, the current layout stays. It is
  unchecked by default.

Keep a layout file for each kind of task, for example one with a bigger
Curve Editor to animate and one with a bigger Viewer for rotoscoping, or
one with floating windows for two screens.

The Script Editor
-----------------

The Script Editor runs Python commands in the current project. Open it with
**Script editor here** in a pane menu. Its lower area is the *input* area,
where you type a script, and its upper area is the *output* area, where
Natron shows each script that ran, followed by what it printed (after a
``#Result:`` line); for a script that fails, it shows what the script
printed, then the error, and the script is not added to the history. The
Python API is described in the
:ref:`developers-guide`.

The buttons above the areas are, from left to right:

Previous Script (:kbd:`Ctrl+[`) and Next Script (:kbd:`Ctrl+]`)
  Show the previous or the next script of the history in the input area.
  Each script that ran without error goes into the history. Moving in the
  history does not run the scripts again.
Clear History
  Empty the history and the input area.
Open and execute a script
  Choose a Python file and run it.
Open a script without executing it
  Load a Python file into the input area.
Save the current script
  Save the input area to a Python file.
Execute the current script (:kbd:`Ctrl+Return`)
  Run the selected text of the input area, or all of it if nothing is
  selected. The input area keeps the script, so that you can change it and
  run it again.
Show/Hide the output area
  Hide or show the output area.
Clear the output area (:kbd:`Ctrl+Backspace`)
  Empty the output area.
Auto-declared variables
  When it is checked, the output area also shows, in gray, the Python
  variables that Natron declares for the nodes and parameters of the
  project, such as ``app1.Read1``.

.. _paste-python:

Python can also come from the clipboard or from a drop. When you press
:kbd:`Ctrl+V` (:kbd:`Cmd+V` on macOS) in a Viewer, or in the Node Graph when
the clipboard holds no copied nodes:

- text that is the name of an existing ``.py`` file shows a dialog with
  the file's path and its text, and **OK** runs the text shown; **Cancel**
  runs nothing;
- text that is the name of a project saved as Python with another
  extension, such as ``.ntp``, adds the project's text to the input area,
  after what it already holds, for you to read and run: nothing runs;
- text that is the name of any other existing file opens it, as a drop
  would: a project opens, an image gets a Read node;
- any other text runs as Python in the current project, but only after the
  same dialog has shown it and you have pressed **OK** (a copy of nodes
  never runs).

A ``.py`` file dropped onto Natron's window runs at once, without a dialog,
and a project saved as Python opens as a project.

Every Python script that runs in Natron's interface, not only those of the
Script Editor, prints to the output area, callbacks and PyPlugs included.
Natron's other messages go to the terminal that started it, on Linux and
macOS, and to the console window on Windows (**Display > Show/Hide
Application Console**). When Natron renders from the command line (see
:doc:`compositing-projects-render`), Python prints to the terminal.

The histogram
-------------

A histogram shows how many pixels of the image in a Viewer have each value.
Open one with **New histogram** in a pane menu; a project can have several.
Its right-click menu chooses the Viewer and the input (A or B) it reads, the
channels it shows, whether it uses the visible part of the image or the full
image, and how much the curves are smoothed. See
:doc:`compositing-evaluating-color` for how to read it.

The Project Settings
--------------------

The Project Settings panel holds the settings of the whole project. Its
**Settings** tab has the project paths, the project format, the frame range
and the frame rate, the **Auto Previews** of the Node Graph and **GPU
Rendering**; the **Views** tab, the views
of a stereo or multi-view project; the **Layers** tab, the default layers;
the **LUT** tab, the color spaces of 8-bit, 16-bit and floating-point
images; the **Info** tab, information about the project file (its name,
path, authors and dates, and comments); and the **Python** tab, the
project's Python callbacks. Open it with **Display > Show Project
Settings...**, or press :kbd:`S` with the mouse over the Node Graph: it opens
in the Properties bin, like the properties of a node. A project that opens
with :ref:`Natron 2.5 Alpha to Color <project-natron25-alpha-to-color>` on,
such as a project from Natron 2.5, also shows that setting in the Settings
tab.

The settings are described in :ref:`compositing-projects-setup`, the views
in :doc:`compositing-stereo`, and the callbacks in :ref:`callbacks` in the
Developers Guide.

.. _getstarted-environment-shortcut-editor:

The Shortcut Editor
-------------------

The Shortcut Editor is in the Preferences, under **User Interface**:
**Edit > Preferences > User Interface > Shortcut Editor** (on macOS, the
Preferences are in the **Natron** menu). It lists every command that can
have a shortcut, grouped by the panel it acts in, with its **Shortcut** and
its **Alt. Shortcut** (an alternative shortcut). Some entries are mouse
actions: the list shows them, but they can't be changed.

To change a shortcut:

1. Select the command in the list.
2. Click the **Sequence** field and press the new keys (the **Alternative
   Sequence** field sets the alternative shortcut).
3. Click **Validate**.

**Clear** removes the shortcut of the selected command, **Reset** gives it
back its default, and **Restore Default Shortcuts** restores the defaults of
all the commands. Click **Save** to keep the changes, or **Discard** to
close the Preferences without them.
