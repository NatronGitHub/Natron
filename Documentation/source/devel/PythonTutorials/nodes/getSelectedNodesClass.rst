.. _getSelectedNodesClass:

Get selected nodes class
========================

::

  import __main__


  def getSelectedNodesClass(app=None):
      """Prints the plug-in ID (the class) of each selected node.

      Args:
          app: the project. By default, the one that Natron set before it
              ran the menu command.
      """
      if app is None:
          app = __main__.app

      for node in app.getSelectedNodes():
          print(node.getPluginID())

To run it from a menu, save the script as *getSelectedNodesClass.py* next to *initGui.py*, and register
the function with :func:`addMenuCommand(grouping,function)<NatronGui.PyGuiApplication.addMenuCommand>`
in *initGui.py*::

  from NatronGui import natron

  import getSelectedNodesClass

  natron.addMenuCommand("Scripts/Print selected nodes class",
                        "getSelectedNodesClass.getSelectedNodesClass")

The menu command calls the function without an argument, after it sets ``app`` in ``__main__`` to
the project of the window (see :ref:`natronObjects`).

It can also be run directly in the *Script Editor* of Natron, by adding at the end of the script::

  getSelectedNodesClass(app1)
