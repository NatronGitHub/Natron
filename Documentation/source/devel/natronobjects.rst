.. _natronObjects:

Objects hierarchy Overview
==========================

When running Natron, several important objects are created automatically and interact at
different levels of the application.

Natron is separated in 2 internal modules:

:ref:`NatronEngine<NatronEngine>` and :ref:`NatronGui<NatronGui>`.

The latter is only available in **GUI** mode. You may access *globally* to the Natron
process with either **NatronEngine.natron** or **NatronGui.natron**

NatronEngine.natron is of type :doc:`PyCoreApplication<PythonReference/NatronEngine/PyCoreApplication>` and
NatronGui.natron is of type :doc:`PyGuiApplication<PythonReference/NatronGui/PyGuiApplication>`.
This is a singleton and there is only a **single** instance of that variable living throughout the
execution of the Natron process.

When using with **NatronGui.natron** you get access to GUI functionalities in addition
to the internal functionalities exposed by :doc:`PyCoreApplication<PythonReference/NatronEngine/PyCoreApplication>`

Basically if using Natron in command-line you may only use **NatronEngine.natron**.


It handles all *application-wide* information about plug-ins, environment,
:doc:`application settings<PythonReference/NatronEngine/AppSettings>`...
but also can hold one or multiple :doc:`application instance<PythonReference/NatronEngine/App>`
which are made available to the global variables via the following variables::

    app1 # References the first instance of the application (the first opened project)
    app2 # The second project
    ...

Note that in background command-line mode, there would always be a single opened project
so Natron does the following assignment for you::

    app = app1

.. warning::

    In GUI mode, don't rely on the *app* variable in the *Script Editor*. Natron sets it
    before running a callback, a menu command or a loaded script, so it may exist, but it then
    points to whichever project instance ran that code last. Use *app1*, *app2*... (or
    :func:`natron.getGuiInstance(index)<NatronGui.PyGuiApplication.getGuiInstance>`) instead.


The :doc:`PythonReference/NatronEngine/App` object is responsible for managing all information
relative to a project. This includes all the :doc:`nodes<PythonReference/NatronEngine/Effect>`,
project settings and render controls. See :ref:`this section <creatingNode>` to create
and control nodes.

Each node can have :doc:`parameters<PythonReference/NatronEngine/Param>` which are the controls
found in the settings panel of the node.

The same :doc:`PythonReference/NatronEngine/Param` class is also used for the project settings
and the application settings (preferences).

.. _mainModule:

What a script finds already imported
------------------------------------

The script given on the command line and the *Script Editor* run in the ``__main__`` module of
Python, where Natron has already imported:

- ``sys``, and the functions and constants of ``math`` (as with ``from math import *``);
- the ``NatronEngine`` module, and in GUI mode the ``NatronGui`` module;
- ``qtpy`` and its ``QtCore`` module, and in GUI mode its ``QtGui`` module;
- the PyPlugs that it loaded, each under its module name;
- the application instances, *app1*, *app2*... and *app* (see above).

The startup scripts (*init.py* and *initGui.py*) run in ``__main__`` too, but earlier: before
Natron loads the PyPlugs and before any project exists, so these two are not there yet. The
functions that they define and that Natron calls later (menu commands, panels, callbacks) get the
project as their *app* argument, or read ``__main__.app``, which Natron sets before it calls them.

The **natron** variable is not among them: import it with ``from NatronEngine import natron``, or
``from NatronGui import natron`` for the GUI functions. Import only one of the two: both are named
**natron**, and the second import hides the first.

A PyPlug, like any other module that a script imports, has a namespace of its own, where Natron
imports nothing: the module imports what it uses (at least ``import NatronEngine``, and
``from NatronEngine import natron`` if it uses **natron**), and gets the application instance as
the *app* argument of its functions (``createInstance(app, group)``, the callbacks). See
:ref:`pyplugWriting`.

Overview of the classes
-----------------------

The two diagrams below show the main classes of the API. Arrows with a hollow head point from
a class to the class it inherits from. Plain arrows show which object gives access to which.

.. mermaid::
   :alt: PyGuiApplication inherits PyCoreApplication, which gives access to the App instances
         (app1, app2...) and to the AppSettings. GuiApp inherits App, and App inherits Group.
         Effect inherits Group and UserParamHolder. A Group contains Effects, and an Effect has
         Params, and may have a Roto context (Layers and BezierCurves, which inherit ItemBase)
         and a Tracker context (Tracks). GuiApp gives access to PyViewer, PyTabWidget and
         PyPanel; PyPanel and PyModalDialog inherit UserParamHolder.
   :caption: Applications, projects and nodes.

   classDiagram
       direction TB
       PyCoreApplication <|-- PyGuiApplication
       Group <|-- App
       App <|-- GuiApp
       Group <|-- Effect
       UserParamHolder <|-- Effect
       UserParamHolder <|-- PyPanel
       UserParamHolder <|-- PyModalDialog
       ItemBase <|-- Layer
       ItemBase <|-- BezierCurve
       PyCoreApplication --> "*" App : getInstance()
       PyCoreApplication --> AppSettings : getSettings()
       Group --> "*" Effect : getChildren()
       Effect --> "*" Param : getParams()
       Effect --> Roto : getRotoContext()
       Effect --> Tracker : getTrackerContext()
       Roto --> Layer : getBaseLayer()
       Layer --> "*" ItemBase : getChildren()
       Tracker --> "*" Track : getAllTracks()
       GuiApp --> PyViewer : getViewer()
       GuiApp --> PyTabWidget : getTabWidget()
       GuiApp --> PyPanel : getUserPanel()

.. mermaid::
   :alt: Param is the base class of all parameters. AnimatedParam, ButtonParam,
         SeparatorParam, GroupParam, PageParam, ParametricParam and BytesParam
         inherit Param. IntParam,
         DoubleParam, ColorParam, ChoiceParam, BooleanParam and StringParamBase inherit
         AnimatedParam. Int2DParam inherits IntParam and Int3DParam inherits Int2DParam;
         Double2DParam inherits DoubleParam and Double3DParam inherits Double2DParam.
         StringParam, FileParam, OutputFileParam and PathParam inherit StringParamBase.
   :caption: The parameter classes.

   classDiagram
       direction TB
       Param <|-- AnimatedParam
       Param <|-- ButtonParam
       Param <|-- SeparatorParam
       Param <|-- GroupParam
       Param <|-- PageParam
       Param <|-- ParametricParam
       Param <|-- BytesParam
       AnimatedParam <|-- IntParam
       AnimatedParam <|-- DoubleParam
       AnimatedParam <|-- ColorParam
       AnimatedParam <|-- ChoiceParam
       AnimatedParam <|-- BooleanParam
       AnimatedParam <|-- StringParamBase
       IntParam <|-- Int2DParam
       Int2DParam <|-- Int3DParam
       DoubleParam <|-- Double2DParam
       Double2DParam <|-- Double3DParam
       StringParamBase <|-- StringParam
       StringParamBase <|-- FileParam
       StringParamBase <|-- OutputFileParam
       StringParamBase <|-- PathParam
