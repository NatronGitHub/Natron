.. _viewersInteraction:

Controlling the viewer
======================

Natron exposes what the user can do in a viewer to the Python API through the
:ref:`PyViewer<pyViewer>` class: the playback, the inputs A and B, the channels, the zoom and the
pan, the display settings, and the image that the viewer shows.

The viewers only exist in the user interface: in background mode (NatronRenderer, see
:ref:`pyplugWriting-background`), :func:`app.getViewer()<NatronGui.GuiApp.getViewer>` doesn't exist.
Test ``NatronEngine.natron.isBackground()`` first in code that also runs there.

Getting a viewer
----------------

Call :func:`getViewer(scriptName)<NatronGui.GuiApp.getViewer>`, passing it the *script-name* of a
Viewer node::

    viewer = app.getViewer("Viewer1")

The :ref:`auto-declared<autoVar>` variables of the panes also give it, e.g. ``app.pane2.Viewer1``. Natron
started with a script on the command line makes no viewer (see :ref:`guiTesting`): create one with
``app.createNode("fr.inria.built-in.Viewer")``, and connect its input as for any node.

Playback and frames
-------------------

:func:`seek(frame)<NatronGui.PyViewer.seek>` moves the timeline to *frame*, and
:func:`getCurrentFrame()<NatronGui.PyViewer.getCurrentFrame>` returns it.
:func:`startForward()<NatronGui.PyViewer.startForward>`,
:func:`startBackward()<NatronGui.PyViewer.startBackward>` and :func:`pause()<NatronGui.PyViewer.pause>`
control the playback, within the range of
:func:`setFrameRange(firstFrame, lastFrame)<NatronGui.PyViewer.setFrameRange>`, and
:func:`setPlaybackMode(mode)<NatronGui.PyViewer.setPlaybackMode>` chooses what happens at its end
(:attr:`PlaybackModeEnum<NatronEngine.Natron.PlaybackModeEnum>`: loop, bounce or play once)::

    viewer.setFrameRange(1, 24)
    viewer.setPlaybackMode(NatronEngine.Natron.PlaybackModeEnum.ePlaybackModeLoop)
    viewer.startForward()

:func:`renderCurrentFrame()<NatronGui.PyViewer.renderCurrentFrame>` renders the current frame again
(``renderCurrentFrame(False)`` without the cache), and :func:`redraw()<NatronGui.PyViewer.redraw>` only
redraws the viewer, e.g. after a change of an overlay.

Inputs, channels and display
----------------------------

:func:`setAInput(index)<NatronGui.PyViewer.setAInput>` and
:func:`setBInput(index)<NatronGui.PyViewer.setBInput>` choose the inputs of the A and B menus, by the
index of the input of the Viewer node, and
:func:`setCompositingOperator(operator)<NatronGui.PyViewer.setCompositingOperator>` how the two are shown
together (:attr:`ViewerCompositingOperatorEnum<NatronEngine.Natron.ViewerCompositingOperatorEnum>`:
none, or under, over, minus and onion skin, each as a wipe or stacked, as in the viewer's menu)::

    viewer.setAInput(0)
    viewer.setBInput(1)
    viewer.setCompositingOperator(NatronEngine.Natron.ViewerCompositingOperatorEnum.eViewerCompositingOperatorWipeOver)

:func:`setChannels(channels)<NatronGui.PyViewer.setChannels>` chooses the displayed channels
(:attr:`DisplayChannelsEnum<NatronEngine.Natron.DisplayChannelsEnum>`: RGB, R, G, B, A, the luminance Y
or the matte), and :func:`setLayer()<NatronGui.PyViewer.setLayer>` and
:func:`setAlphaChannel()<NatronGui.PyViewer.setAlphaChannel>` the layer and the alpha channel.
:func:`setGain()<NatronGui.PyViewer.setGain>`, :func:`setGamma()<NatronGui.PyViewer.setGamma>`,
:func:`setColorspace()<NatronGui.PyViewer.setColorspace>`, the checkerboard, the region of interest, the
proxy mode, the frame rate and the toolbars have their own functions: see the
:ref:`PyViewer<pyViewer>` reference.

Zoom, pan and coordinates
-------------------------

The *canvas coordinates* are those of the image and of the overlays: the origin is the bottom-left
corner of the project format, *y* points up, and the pixel aspect ratio is included.

- :func:`fit()<NatronGui.PyViewer.fit>` fits the image to the viewer, as the *F* key does;
- :func:`getZoom()<NatronGui.PyViewer.getZoom>` and :func:`setZoom(zoom)<NatronGui.PyViewer.setZoom>`
  read and set the zoom factor (1 shows one image pixel per screen pixel), keeping the centre of the
  viewport in place;
- :func:`getCenter()<NatronGui.PyViewer.getCenter>` and
  :func:`setCenter(x, y)<NatronGui.PyViewer.setCenter>` read and set the canvas point at the centre of
  the viewport;
- :func:`canvasToWidget(x, y)<NatronGui.PyViewer.canvasToWidget>` and
  :func:`widgetToCanvas(x, y)<NatronGui.PyViewer.widgetToCanvas>` convert between the canvas coordinates
  and those of the viewer widget (Qt logical pixels, from its top-left corner), e.g. to place a PySide
  widget over a point of the image.

A review tool can show the same part of the image in two viewers. A new viewer opens as a tab in
front of the first one, which then doesn't render its current frame: give it a pane of its own with
:meth:`app.moveTab()<NatronGui.GuiApp.moveTab>`, e.g. in a new pane next to the first one::

    app.moveTab("Viewer2", app.getTabWidget("pane1").splitVertically())
    a = app.getViewer("Viewer1")
    b = app.getViewer("Viewer2")
    b.setZoom(a.getZoom())
    centre = a.getCenter()
    b.setCenter(centre.x, centre.y)

.. _viewersInteraction-image:

Reading the displayed image
---------------------------

:func:`getPixel(x, y)<NatronGui.PyViewer.getPixel>` returns the linear RGBA colour of the image at a
canvas point, before the display LUT (the value of the colour picker), and
:func:`getImage()<NatronGui.PyViewer.getImage>` the whole image, or a region of it, as 32-bit floats,
e.g. for a custom scope: ``bounds, data = viewer.getImage(); pixels = array.array('f', data)``. Both read
the last rendered image of the input A (0, the default) or B (1). Call
:meth:`app.waitForRenders()<NatronEngine.App.waitForRenders>` first: it returns when no render runs any
more and its result is shown; during a render, they read the previous image. A viewer in a tab behind
another tab of its pane doesn't render its current frame (after
:func:`renderCurrentFrame()<NatronGui.PyViewer.renderCurrentFrame>`, :func:`seek()<NatronGui.PyViewer.seek>`
or a parameter change), and keeps its last image.

A PyPlug button that renders and reads the result back, e.g. to "bake" a measured colour into a
parameter, calls a helper from the :ref:`param changed callback<pyplugWriting-ext>` of the PyPlug::

    import NatronEngine

    def paramChanged(thisParam, thisNode, thisGroup, app, userEdited):
        if thisParam.getScriptName() == "bake":
            bakeMeasuredColor(thisNode, app)

    def bakeMeasuredColor(thisNode, app):
        # the viewer functions only exist in the user interface
        if NatronEngine.natron.isBackground():
            return
        viewer = app.getViewer("Viewer1")
        viewer.fit()  # as the F key
        viewer.renderCurrentFrame()
        if not app.waitForRenders(30):
            return  # timeout
        rod = thisNode.getRegionOfDefinition(app.timelineGetTime(), 0)
        c = viewer.getPixel((rod.left() + rod.right()) / 2, (rod.bottom() + rod.top()) / 2)
        thisNode.getParam("measured").set(c.r, c.g, c.b, c.a)

Threads
-------

Call the viewer functions from the main thread: from a script, a button or a param changed
callback, a menu command or a timer. The functions that change the viewer (the setters,
:func:`seek()<NatronGui.PyViewer.seek>`, the playback functions, :func:`fit()<NatronGui.PyViewer.fit>`,
:func:`redraw()<NatronGui.PyViewer.redraw>` and
:func:`renderCurrentFrame()<NatronGui.PyViewer.renderCurrentFrame>`),
:func:`getPixel()<NatronGui.PyViewer.getPixel>`, :func:`getImage()<NatronGui.PyViewer.getImage>` and
:meth:`app.waitForRenders()<NatronEngine.App.waitForRenders>` raise :class:`RuntimeError` in a render
thread, e.g. in an *afterFrameRender* callback, and in a Python thread (see :ref:`callbacks-threads`).
The getters don't check the thread, but read the user interface too.
