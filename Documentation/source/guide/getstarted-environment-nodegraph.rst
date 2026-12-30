.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf
   
Navigating inside the Node Graph
================================

- Pan: drag with the middle mouse button.
- Zoom: turn the mouse wheel, or drag with :kbd:`Alt` and the middle mouse
  button.
- Frame the nodes: press :kbd:`F`. If nodes are selected, the view is framed
  on them, otherwise on all the nodes.
- Find a node by name: :kbd:`Ctrl+F`.
- Select all the nodes of the same kind as the selected ones (all the Blur
  nodes, for example): :menuselection:`Edit --> Select Similar Nodes` in the
  right-click menu. Give it a shortcut in the
  :ref:`Shortcut Editor <getstarted-environment-shortcut-editor>`.
- Add a node and all the nodes upstream of it, through all its inputs, masks
  included, to the selection: click it with :kbd:`Ctrl+Shift`
  (:kbd:`Cmd+Shift` on macOS). The same click on a selected node removes it and
  the nodes upstream of it from the selection. Then drag one of the selected
  nodes to move them all.
- Add to the selection all the nodes upstream of the selected nodes with
  :kbd:`Ctrl+Shift+Up`, all the nodes downstream of them with
  :kbd:`Ctrl+Shift+Down`, or all the nodes connected to them, the other
  branches of the graph included, with :kbd:`Ctrl+Alt+A` (:kbd:`Cmd+Shift+Up`,
  :kbd:`Cmd+Shift+Down` and :kbd:`Cmd+Option+A` on macOS). The same commands
  are in the right-click menu: :menuselection:`Edit --> Select All Upstream Nodes`,
  *Select All Downstream Nodes* and *Select Connected Nodes*. They follow the
  links, masks included, but not the expressions, and don't enter the Groups.
  The Viewers and Writers they reach are selected too, so check the selection
  before you delete it. :kbd:`Shift+Up` and :kbd:`Shift+Down` add only the next
  node.
- Upgrade the selected nodes to the newest installed version of their plug-in
  or PyPlug: :menuselection:`Edit --> Upgrade to Latest Version` in the
  right-click menu (see :ref:`compositing-projects-plugin-versions`).
- Open the settings panel of a node: double-click it, or click it with
  :kbd:`Ctrl` (:kbd:`Cmd` on macOS). With *Single click opens the settings
  panel* checked in :menuselection:`Edit --> Preferences --> Nodegraph`, a
  click opens it too.

.. image:: _images/Environment/environment-big-node-graph.gif

Navigator
   When some nodes are outside the view, a small view of the whole graph
   appears in the bottom right corner of the Node Graph. Click and drag in it
   to change the part of the graph that is displayed.

.. image:: _images/Environment/environment-mini-node-graph.gif

Connection hints and links
==========================

Drag a node with :kbd:`Ctrl` held (:kbd:`Cmd` on macOS) near another node or
onto a link: a green hint shows the connection that releasing it makes. With
:kbd:`Ctrl+Shift`, dropping it onto another node merges the two. With
*Connection hints without Ctrl* checked in :menuselection:`Edit -->
Preferences --> Nodegraph`, the connection hints show without :kbd:`Ctrl`.

The links (the arrows that connect the nodes) are drawn with the width set in
:menuselection:`Edit --> Preferences --> Appearance --> Node Graph`: *Link
thickness*, in pixels at zoom 1, scaled with the interface on high-DPI
screens, as the nodes are. Their color, *Link color* on the same page, is one
of the colors of the *Appearance* pages: it is used with the *Custom* theme
only, and the Dark, Light and System themes draw the links in their own color
(see :ref:`interface-colors`). Thicker links, or lighter ones with *Custom*,
are easier to see. Selected links are drawn in white (in black if the link
color is light), the connection hints in green and the links of a rendering
node in orange.




Node Graph Tidiness
===================

Rearrange Nodes
---------------
Select several nodes connected in a chain and press :kbd:`L`
(*Rearrange Nodes*). The nodes are aligned vertically above the last one,
which does not move.

.. image:: _images/Environment/environment-rearrange-node-graph.gif

Natron's Tidy Nodes
-------------------

A few nodes only exist to keep the graph readable.

Backdrop
::::::::

A Backdrop is a colored rectangle placed behind a group of nodes, to make a
complex graph easier to read. Drag its title bar to move it together with all
the nodes on it. Drag its bottom right corner to resize it.

.. image:: _images/Environment/environment-nodegraph-backdrop.gif

To create a Backdrop, choose :menuselection:`Other --> Backdrop` in the
toolbar, or press :kbd:`Tab` in the Node Graph, type ``bac`` and choose
*Backdrop* in the list.

Give backdrops colors by content, for example gray for mattes, blue for CG
elements and green for live-action footage.

.. note:: A Backdrop can also hold notes: type the text in the *Label*
   parameter of its *Controls* tab.

Dot
:::

A Dot is a small node that only passes its input through. Use Dots to bend
the connections, so that they run vertically or horizontally instead of
diagonally. To add a Dot on a connection, hold :kbd:`Ctrl` (:kbd:`Cmd` on
macOS): a handle appears in the middle of each connection. Click a handle to
insert a Dot there. You can also create a Dot with the :kbd:`.` key. Set the
size of the Dots with *Dot diameter* in :menuselection:`Edit --> Preferences
--> Appearance --> Node Graph`. A change of diameter never moves the centre of
a Dot, so the links that were straight stay straight, and a project shows its
Dots at the same places whatever the diameter.

.. image:: _images/Environment/environment-dot-drag.gif

Group
:::::

Select nodes and press :kbd:`Ctrl+G` to replace them by a single Group node
that contains them. The nodes inside the group are shown in their own Node
Graph tab. To open this tab again later, click the button at the top of the
Group's properties panel (tooltip: *Pressing this button will show the
underlying node graph...*). To put the nodes back in the main graph, select
the Group and press :kbd:`Ctrl+Alt+G` (*Expand group*).

.. image:: _images/Environment/environment-nodes-group-opengraph.gif 

Nodes properties
----------------

Nodes naming
::::::::::::

Name your nodes so that the graph explains itself. To rename a node, select it
and press :kbd:`N` in the Node Graph, or edit the name at the top of its
properties panel. Renaming a node also changes its script name, the name that
expressions and Python scripts use to refer to it. To add a description
without renaming the node, type it in the *Label* parameter of the *Node* tab:
it is shown under the node name.

.. image:: _images/Environment/environment-nodes-rename.gif

Previews
::::::::

A node can show a thumbnail of its output: check *Preview* in its *Node* tab,
or select the node and press :kbd:`Alt+P`. An OpenFX plug-in may draw a simpler
image in its preview than in its output.


.. image:: _images/Environment/environment-nodes-preview.gif

.. note:: If a node graph has many previews it can slow down the display. You can disable the auto refresh of these previews unchecking *Auto Previews* in the project settings (:kbd:`S`). Press :kbd:`Shift+P` to refresh the previews of the selected nodes
   
   .. image:: _images/Environment/environment-nodes-autopreview.gif


Hide input
::::::::::

Long connections make the graph hard to read. To hide the input connections
of a node, check *Hide inputs* in its *Node* tab, or choose *Hide inputs* in
the context menu of the Node Graph. The connections are still shown while the
node is selected. Give such nodes a clear label, or turn on their preview, so
that it is clear where their input comes from.

.. image:: _images/Environment/environment-nodes-hide_input.gif

Nodes placement convention
--------------------------

Lay out the graph in a consistent way, so that you and others can read it
easily.

A common  convention is:

- The main input comes from the top: for a Merge, this is the B input, which
  is passed through when the node is disabled.
- Masks come from the right.
- Secondary image inputs, such as the A input of a Merge, come from the left.
- Use vertical connections for the main branches: the node names do not
  overlap, and the graph takes less room. *Rearrange Nodes* (:kbd:`L`) lays
  out nodes this way.
- Connect branches with horizontal connections rather than diagonal ones,
  using Dots.
- Put related nodes on Backdrops, which also makes it easy to move them
  together.
- Label everything: Backdrops, previews and node labels.
- Name the nodes before you write expressions that refer to them, since
  expressions use the script names. Two nodes cannot have the same script
  name, so Natron gives a new name to the nodes you copy.

For more about nodes, see :doc:`getstarted-environment-nodes`.

See also
--------

- :ref:`evaluating-script-structure`: common bad practices that make a project
  hard to read, fix or hand over.
