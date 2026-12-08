.. _quickstart:

Quickstart: a first script
==========================

This page goes from a first line of Python in the user interface to a script that runs without
it, in three steps. Each step links to the chapter that explains it in detail.

1. Build a node graph in the Script Editor
------------------------------------------

Open the *Script Editor*: click the button at the top left of a pane, e.g. the *Node Graph* (its
tooltip is *Manage the layouts for this pane*), and choose *Script editor here*. Type this code in
its input area, then click *Execute the current script* (:kbd:`Ctrl+Return`, :kbd:`Cmd+Return`
on macOS)::

    constant = app1.createNode("net.sf.openfx.ConstantPlugin")
    blur = app1.createNode("net.sf.cimg.CImgBlur")
    blur.connectInput(0, constant)
    blur.getParam("size").set(10, 10)
    print(constant.getScriptName(), "->", blur.getScriptName())

A Constant and a Blur node appear in the node graph, connected, and the output area prints
``Constant1 -> Blur1``. What the code uses:

- ``app1`` is the first open project, and ``natron`` (``NatronEngine.natron``) the application:
  see :ref:`natronObjects`;
- ``"net.sf.cimg.CImgBlur"`` is the plug-in ID of the Blur node:
  ``NatronEngine.natron.getPluginIDs()`` lists them all, and :ref:`creatingNode` explains how to
  create, connect and find nodes;
- ``Blur1`` and ``size`` are *script names*, not the labels of the user interface: see
  :ref:`autovar`, and :ref:`controlParams` for reading and setting parameters. Natron also declares
  the node as ``app1.Blur1``, and its parameter as ``app1.Blur1.size``.

What the code prints, and its errors, appear in the output area: see :ref:`debuggingPython`.

2. Keep it in init.py
---------------------

The Script Editor forgets the code when Natron quits. To have it at each start, make it a
function and save it in a file named ``init.py`` in the ``.Natron`` directory of your home
directory (``~/.Natron/init.py`` on Linux and macOS, ``C:\Users\<username>\.Natron\init.py`` on
Windows)::

    # init.py
    def blurredConstant(app, size=10):
        """Creates a Constant and a Blur connected to it.

        Args:
            app: the project.
            size: the size of the blur.

        Returns:
            The Blur node.
        """
        constant = app.createNode("net.sf.openfx.ConstantPlugin")
        blur = app.createNode("net.sf.cimg.CImgBlur")
        blur.connectInput(0, constant)
        blur.getParam("size").set(size, size)
        return blur

Natron runs ``init.py`` at startup, before any project exists, in the user interface and in
background mode alike: the function must receive the project (``app``) as an argument instead of
using ``app1``. After a restart, ``blurredConstant(app1)`` in the Script Editor builds the graph.
:ref:`startupScripts` explains the startup scripts, and :ref:`natronPath` the other directories
where Natron looks for them (e.g. the ``NATRON_PLUGIN_PATH`` environment variable).

3. Run it without the user interface
------------------------------------

NatronRenderer, installed next to Natron, runs Python scripts without the user interface, e.g. on
a render farm. Save this script as ``build.py``::

    # build.py
    from NatronEngine import natron

    blur = blurredConstant(app)
    print(blur.getScriptName(), blur.getParam("size").getValue(0))
    natron.quit(0)

and run it in a terminal, from the directory of ``build.py``::

    NatronRenderer -t build.py

NatronRenderer is in the ``bin`` directory of the Natron installation on Linux and Windows
(``NatronRenderer.exe``), and in ``Natron.app/Contents/MacOS`` on macOS: type its full path if that
directory is not in your ``PATH`` (see :ref:`natronExec`).

It prints ``Blur1 10.0`` among the startup messages. In a script run by NatronRenderer,
``app`` is the project, as ``app1``. ``-t`` runs the script, then reads Python commands from the
terminal: without the ``natron.quit(0)`` line, you get a prompt where you can inspect the nodes,
e.g. ``app.Blur1.size.getValue(1)``. To render, add a Write node: see
:ref:`renderingWriteNode`, and :ref:`natronExec` for all the options of NatronRenderer.

Where to go next
----------------

- :ref:`devel-scriptingProject`: the nodes, their parameters and expressions, rendering, Roto
  and Tracker from Python.
- :ref:`callbacks`: run code when a parameter, an input or the project changes, or around a render.
- :ref:`pyplugs`: package a node graph as a node of its own.
- :ref:`python-gui`: menu commands, dialogs and panels.
- :ref:`devel-faq` and the :ref:`tutorials`: short scripts for common tasks.
- The :ref:`apiReference`: every class and function.
