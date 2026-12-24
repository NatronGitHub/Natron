.. _getSelectedNodesLabel:

Get selected nodes label
========================

::

  import __main__


  def getSelectedNodesLabel(app=None):
      """Prints the label of each selected node.

      Args:
          app: the project. By default, the one that Natron set before it
              ran the menu command.
      """
      if app is None:
          app = __main__.app

      for node in app.getSelectedNodes():
          print(node.getLabel())

To run it from a menu, save the script as *getSelectedNodesLabel.py* next to *initGui.py*, and register
the function with :func:`addMenuCommand(grouping,function)<NatronGui.PyGuiApplication.addMenuCommand>`
in *initGui.py*::

  from NatronGui import natron

  import getSelectedNodesLabel

  natron.addMenuCommand("Scripts/Print selected nodes label",
                        "getSelectedNodesLabel.getSelectedNodesLabel")

The menu command calls the function without an argument, after it sets ``app`` in ``__main__`` to
the project of the window (see :ref:`natronObjects`).

It can also be run directly in the *Script Editor* of Natron, by adding at the end of the script::

  getSelectedNodesLabel(app1)
