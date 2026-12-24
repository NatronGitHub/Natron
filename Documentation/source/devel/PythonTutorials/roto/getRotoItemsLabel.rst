.. _getRotoItemsLabel:

Get items label in a Roto node
==============================

::

  import __main__


  def getRotoItemsLabel(app=None):
      """Prints the labels of the items of the selected Roto and RotoPaint nodes.

      Only the items in the base layer of each node are printed.

      Args:
          app: the project. By default, the one that Natron set before it
              ran the menu command.
      """
      if app is None:
          app = __main__.app

      for node in app.getSelectedNodes():
          # a Roto or a RotoPaint node
          if node.getPluginID() in ("fr.inria.built-in.Roto",
                                    "fr.inria.built-in.RotoPaint"):
              # the base (root) layer of the node, and the items in it
              baseLayer = node.getRotoContext().getBaseLayer()
              for item in baseLayer.getChildren():
                  print(item.getLabel())

To run it from a menu, save the script as *getRotoItemsLabel.py* next to *initGui.py*, and register
the function with :func:`addMenuCommand(grouping,function)<NatronGui.PyGuiApplication.addMenuCommand>`
in *initGui.py*::

  from NatronGui import natron

  import getRotoItemsLabel

  natron.addMenuCommand("Scripts/Print Roto items label",
                        "getRotoItemsLabel.getRotoItemsLabel")

The menu command calls the function without an argument, after it sets ``app`` in ``__main__`` to
the project of the window (see :ref:`natronObjects`).

It can also be run directly in the *Script Editor* of Natron, by adding at the end of the script::

  getRotoItemsLabel(app1)
