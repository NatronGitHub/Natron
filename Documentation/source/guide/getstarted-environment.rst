.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Environment
===========

The Natron window is made of several panels. The image below shows the default layout.

.. image:: _images/interface_full_03.jpg
 :width: 600px


Natron processes images with nodes. Each node applies one effect, and the
nodes are connected in a graph that defines the order of the processing. Each
node has parameters that control its effect. See
:doc:`Main concepts <getstarted-about-mainconcepts>` for an introduction.


The Toolbar
###########
.. image:: _images/toolbar_02.jpg
 :width: 600px

The column of icons on the left side of the window. Each icon opens a menu
with one category of nodes. See :doc:`getstarted-environment-toolbar`.


The Menu bar
############
.. image:: _images/menubar_01.jpg
 :width: 600px

At the top of the window (at the top of the screen on macOS). It holds the
commands that act on the whole project, such as saving and rendering. See
:doc:`getstarted-environment-menus`.


The Viewer panel
################
.. image:: _images/viewer_01.png
 :width: 600px


Shows the result of the processing. Each Viewer panel belongs to a Viewer
node in the Node Graph, and you choose what it shows by connecting that node
to any point of the graph. See :doc:`getstarted-environment-viewer`.

The Properties editor
#####################
.. image:: _images/properties_01.png
 :width: 300px

Shows the parameters of one or several nodes. See
:doc:`getstarted-environment-proppanels`.

The Node Graph
##############
.. image:: _images/nodegraph_01.png
 :width: 600px

Where you create nodes and connect them. See
:doc:`getstarted-environment-nodes` and
:doc:`getstarted-environment-nodegraph`.

The Curve Editor
################
.. image:: _images/curve_editor_01.png
 :width: 600px

Shows the animation curves of the parameters, that is how their values
change over time, and lets you edit them. See
:doc:`getstarted-environment-anim`.

The Dope Sheet
##############
.. image:: _images/dopesheet_01.png
 :width: 600px

Shows the keyframes of the nodes over time, without their values, so that
you can change the timing of an animation. Each small box is a keyframe.
See :doc:`getstarted-environment-anim`.

Panes and panels
################

Each panel is a tab of a pane, and the panes can be split, moved and
floated in their own windows. The Script Editor, the histogram, the Project
Settings and the Shortcut Editor are presented there too. See
:doc:`getstarted-environment-panes`.

The File Browser
################
.. image:: _images/compositing-Read_node02.png
 :width: 600px

The dialog where you choose the files to read or write. It opens from the
properties of a Read or Write node. See
:doc:`getstarted-environment-fileselect`.

.. _interface-colors:

Colors of the interface
#######################

The interface has light text on dark backgrounds by default. The *Theme*
setting in :menuselection:`Edit --> Preferences --> Appearance` chooses its
colors:

- *Dark*: light text on dark backgrounds, the colors shipped with Natron
  (the default);
- *Light*: dark text on light backgrounds, also shipped with Natron;
- *System*: Dark or Light, as the operating system is in dark or light
  mode, also when that mode changes while Natron runs. It follows the
  mode of Windows and macOS. On Linux, the builds of Natron with Qt 5
  don't read the desktop's mode and always give Dark;
- *Custom*: the colors set in the *Appearance* pages.

The colors of the *Appearance* pages can be changed only with *Custom*.
With the other themes they are disabled and keep their values, so that
choosing *Custom* again gives them back. *Custom* starts from them: the
default colors, those of Dark, until they are changed. The *Start from
Dark* and *Start from Light* buttons, next to *Theme*, copy the colors of
that theme to the *Appearance* pages and select *Custom*, to make a theme
from one of the shipped ones; with *Custom* already selected, they replace
its colors (*Discard* gives the earlier colors back until the preferences
are saved). A Python script
that sets one of them while the theme is Dark, Light or System selects
*Custom*, with the other colors as they were stored. The preferences of
Natron 2.5 open with Dark, or with Custom if their colors are not the
default ones.

The icons drawn in light grays for the dark backgrounds are drawn in dark
grays when the text is darker than the background (the Light theme, System
in light mode, or such Custom colors): those of the toolbar on the left
change at once, the others in the windows and panels opened afterwards,
and all of them at the next launch. See :doc:`/_prefs` for the other
preferences of the *Appearance* pages.

The widgets are drawn with Qt's Fusion style on every platform, which
takes all its colors from the theme, so that the interface looks the same
on Linux, macOS and Windows. Another style can be chosen with the
``-style <name>`` option on the command line (e.g. ``-style windows``) or the
``QT_STYLE_OVERRIDE`` environment variable; it may not follow the theme.

.. toctree::
   :maxdepth: 1

   getstarted-environment-panes
   getstarted-environment-menus
   getstarted-environment-toolbar
   getstarted-environment-nodes
   getstarted-environment-nodegraph
   getstarted-environment-proppanels
   getstarted-environment-color
   getstarted-environment-presets
   getstarted-environment-anim
   getstarted-environment-viewer
   getstarted-environment-fileselect
   getstarted-environment-undoredo
   getstarted-environment-progressbar
