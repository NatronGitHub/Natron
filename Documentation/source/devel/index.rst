.. _developers-guide:

Developers Guide
================

This guide is for people who automate or extend Natron without changing its C++ code:

- Python script authors, who automate tasks, set up projects, or add menu commands and panels;
- PyPlug authors, who package node graphs as reusable nodes;
- pipeline TDs, who render projects from the command line or on a render farm;
- OpenFX plug-in authors, who write new nodes in C or C++ as OpenFX plug-ins.

To change Natron itself, read the :ref:`maintainers-guide`. To use Natron, read the :ref:`user-guide`.

Natron 2.6 embeds Python 3: the version comes with your Natron build, and you can check it with
``import sys; print(sys.version)`` in the *Script Editor*. The Qt bindings are PySide2 in Qt 5 builds
of Natron and PySide6 in Qt 6 builds. Write your Qt code against
`qtpy <https://github.com/spyder-ide/qtpy>`_ (``from qtpy import QtCore, QtGui, QtWidgets``), which
Natron bundles and loads at startup, so that it works with both.

The chapters follow a learning path. If you are new to Python scripting in Natron, start with the
:ref:`quickstart`, which takes you to a running script in three steps.

1. :ref:`devel-gettingStarted`: the quickstart, the objects that Natron gives to your scripts
   (``natron``, ``app1``, nodes, parameters), the Script Editor and debugging, the startup
   scripts and the preferences.
2. :ref:`devel-scriptingProject`: nodes, parameters, expressions, project settings, rendering,
   Roto and Tracker.
3. :ref:`callbacks`: functions that Natron calls when a parameter, an input or the project changes,
   and around a render.
4. :ref:`pyplugs`: turn a Group into a reusable node.
5. :ref:`python-gui`: menu commands, dialogs, panels and the viewer.
6. :ref:`natronExec` and :ref:`pythonProjects`: render from the command line with NatronRenderer,
   and save projects as Python scripts.
7. :ref:`guiTesting`: drive and test the user interface from scripts.
8. :ref:`devel-openfx`: for authors of OpenFX plug-ins (C or C++).
9. :ref:`tutorials` and :ref:`devel-faq`: short scripts for common tasks.
10. The :ref:`apiReference` lists all the classes and functions, and says what is part of the API.

.. toctree::
    :maxdepth: 2

    introduction
    gettingstarted
    callbacks
    pyplugs
    python-gui
    commandline
    python-projects
    guitesting
    openfx
    tutorials
    devel-faq
    APIReference
