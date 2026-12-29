.. _projectSettings:

Project settings, formats, views and layers
===========================================

The *Project Settings* panel (:kbd:`S`) is a set of parameters, which a script
reads and changes like the parameters of a node.

Project settings
----------------

:func:`app.getProjectParam(name)<NatronEngine.App.getProjectParam>` returns a parameter of the
project settings from its script name, or ``None`` if there is none::

    app.getProjectParam("frameRange").set(1, 100)
    app.getProjectParam("frameRate").set(25.0)
    print(app.getProjectParam("frameRange").get()[1])   # 100

The script names of the project settings, by tab of the panel:

- *Settings*: ``projectPaths``, ``outputFormat``, ``newFormat``, ``autoPreviews``, ``frameRange``,
  ``lockRange``, ``frameRate``, ``gpuRendering``;
- *Views*: ``viewsList``, ``setupForStereo``;
- *Layers*: ``defaultLayers``, a :doc:`string parameter<PythonReference/NatronEngine/StringParamBase>`
  whose value is the table of the layers, encoded as the project saves it: add a layer with
  ``app.addProjectLayer()`` (see :ref:`projectSettings-layers`);
- *LUT*: ``defaultColorSpace8u``, ``defaultColorSpace16u``, ``defaultColorSpace32f``, ``ocioConfig``
  (the OpenColorIO configuration of the project, which it saves: a bundled configuration by name, a
  ``config.ocio`` path, saved as ``[Project]/...`` when the file is in the project's folder, or an ``ocio://``
  URI, see :ref:`ocio-project-config`) and ``ocioConfigOverride`` (read-only: the ``OCIO`` environment variable
  when Natron started, which overrides it; saved, as ``ocioConfig``, only when it names a file in the project's
  folder);
- *Info*: ``projectName``, ``projectPath``, ``softwareVersion``, ``originalAuthor``, ``lastAuthor``,
  ``creationDate``, ``lastSaveDate``, ``comments``;
- *Python*: the project callbacks, ``afterProjectLoad``, ``beforeProjectSave``,
  ``beforeProjectClose``, ``afterNodeCreated`` and ``beforeNodeRemoval`` (see :ref:`callbacks`).

The setting ``natron25AlphaToColor`` (:ref:`Natron 2.5 Alpha to Color <project-natron25-alpha-to-color>`)
is on in a project saved by Natron 2.5 or earlier, and off in a new project; a script turns it on with
``app.getProjectParam("natron25AlphaToColor").set(True)``, and the project saves it while it is on.
The panel shows it only in a project that opened with it on (saved by Natron 2.5 or earlier, or
saved by Natron 2.6 while it was on), until the project is closed or reset;
``app.getProjectParam("natron25AlphaToColor").getIsVisible()`` tells whether it is shown.

A project doesn't save whether a project setting is shown (``Param.setVisible()``): a script that
hides one hides it again after each load, from a callback such as ``afterProjectLoad``; resetting
the value of a setting keeps it shown or hidden.

The tooltip of each parameter in the panel shows its script name. The project settings are also
declared as attributes of the project, e.g. ``app.frameRange``.

Formats
-------

The *Output Format* (``outputFormat``) is a :doc:`choice parameter<PythonReference/NatronEngine/ChoiceParam>`:
the size of the images of the nodes without input, such as a Constant. Choose a format by its
name, and add a format of your own with :func:`app.addFormat(spec)<NatronEngine.App.addFormat>`,
whose *spec* is the name, the size and the pixel aspect ratio, separated by spaces::

    app.addFormat("Banner 1000x500 1")
    fmt = app.getProjectParam("outputFormat")
    fmt.set("Banner")
    print(fmt.getOption(fmt.get()))   # Banner

    constant = app.createNode("net.sf.openfx.ConstantPlugin")
    rod = constant.getRegionOfDefinition(1, 0)
    print(rod.x2, rod.y2)             # 1000.0 500.0

A format with the size and aspect ratio of an existing one (e.g. ``2K_Square 2048x2048 1``) is not
added again. An invalid *spec* adds no format, and a message in the Script Editor says why, e.g.
``app.addFormat(): invalid format spec "Banner 1000x": no height after the x; expected "name
widthxheight [pixel aspect ratio]", e.g. "HD 1920x1080 1"``.
``init.py`` runs before any project exists: to add formats to every project, call
``app.addFormat()`` in a :ref:`project created callback<callbacks>`, as the
:ref:`init.py example<initExample>` does. Don't confuse the image format with
:func:`app.getProjectFormat()<NatronEngine.App.getProjectFormat>`, which is the format of the
project *file* (text, binary or Python).

.. _projectSettings-views:

Views
-----

A project has one view, ``Main``, until more views are set up in the *Views* tab. The
*Setup views for stereo* button makes two views, ``Left`` and ``Right``;
:func:`app.getViewNames()<NatronEngine.App.getViewNames>` returns their names::

    app.getProjectParam("setupForStereo").trigger()
    print(app.getViewNames())   # ['Left', 'Right']

The functions that take a *view* argument, such as
:func:`Effect.getRegionOfDefinition(time, view)<NatronEngine.Effect.getRegionOfDefinition>`,
take its index in this list.

.. _projectSettings-layers:

Layers
------

An image can have other layers (planes) than the color one, e.g. the motion vectors or the
passes of a multi-layer EXR file. A layer is an :doc:`ImageLayer<PythonReference/NatronEngine/ImageLayer>`:
a name and the names of its channels.
:func:`Effect.getAvailableLayers(inputNb)<NatronEngine.Effect.getAvailableLayers>` returns the
layers of an input of a node (or of its output, with -1), and
:func:`app.addProjectLayer(layer)<NatronEngine.App.addProjectLayer>` adds a layer to the layer
menus of all the nodes of the project (the *Default Layers* of the *Layers* tab)::

    constant = app.createNode("net.sf.openfx.ConstantPlugin")
    app.addProjectLayer(NatronEngine.ImageLayer("Mask", "Mask", ["A"]))
    for layer in constant.getAvailableLayers(-1):
        print(layer.getLayerName(), layer.getComponentsNames())
    # Color ['R', 'G', 'B', 'A'], then the default layers (DisparityLeft, ..., Forward), then Mask ['A']

The layer menus of the existing nodes show a new layer once they are refreshed, e.g. when their
inputs change.
