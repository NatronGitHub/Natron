.. currentmodule:: NatronGui
.. _pyViewer:

PyViewer
************


Synopsis
-------------

A PyViewer is a wrapper around a Natron Viewer.
See :ref:`detailed<pyViewer.details>` description...

Functions
^^^^^^^^^

- def :meth:`seek<NatronGui.PyViewer.seek>` (frame)
- def :meth:`getCurrentFrame<NatronGui.PyViewer.getCurrentFrame>` ()
- def :meth:`startForward<NatronGui.PyViewer.startForward>` ()
- def :meth:`startBackward<NatronGui.PyViewer.startBackward>` ()
- def :meth:`pause<NatronGui.PyViewer.pause>` ()
- def :meth:`redraw<NatronGui.PyViewer.redraw>` ()
- def :meth:`renderCurrentFrame<NatronGui.PyViewer.renderCurrentFrame>` ([useCache=True])
- def :meth:`setFrameRange<NatronGui.PyViewer.setFrameRange>` (firstFrame,lastFrame)
- def :meth:`getFrameRange<NatronGui.PyViewer.getFrameRange>` ()
- def :meth:`setPlaybackMode<NatronGui.PyViewer.setPlaybackMode>` (mode)
- def :meth:`getPlaybackMode<NatronGui.PyViewer.getPlaybackMode>` ()
- def :meth:`getCompositingOperator<NatronGui.PyViewer.getCompositingOperator>` ()
- def :meth:`setCompositingOperator<NatronGui.PyViewer.setCompositingOperator>` (operator)
- def :meth:`getAInput<NatronGui.PyViewer.getAInput>` ()
- def :meth:`setAInput<NatronGui.PyViewer.setAInput>` (index)
- def :meth:`getBInput<NatronGui.PyViewer.getBInput>` ()
- def :meth:`setBInput<NatronGui.PyViewer.setBInput>` (index)
- def :meth:`setChannels<NatronGui.PyViewer.setChannels>` (channels)
- def :meth:`getChannels<NatronGui.PyViewer.getChannels>` ()
- def :meth:`setProxyModeEnabled<NatronGui.PyViewer.setProxyModeEnabled>` (enabled)
- def :meth:`isProxyModeEnabled<NatronGui.PyViewer.isProxyModeEnabled>` ()
- def :meth:`setProxyIndex<NatronGui.PyViewer.setProxyIndex>` (index)
- def :meth:`getProxyIndex<NatronGui.PyViewer.getProxyIndex>` ()
- def :meth:`setCurrentView<NatronGui.PyViewer.setCurrentView>` (viewIndex)
- def :meth:`getCurrentView<NatronGui.PyViewer.getCurrentView>` ()
- def :meth:`fit<NatronGui.PyViewer.fit>` ()
- def :meth:`getZoom<NatronGui.PyViewer.getZoom>` ()
- def :meth:`setZoom<NatronGui.PyViewer.setZoom>` (zoom)
- def :meth:`getCenter<NatronGui.PyViewer.getCenter>` ()
- def :meth:`setCenter<NatronGui.PyViewer.setCenter>` (x,y)
- def :meth:`canvasToWidget<NatronGui.PyViewer.canvasToWidget>` (x,y)
- def :meth:`widgetToCanvas<NatronGui.PyViewer.widgetToCanvas>` (x,y)
- def :meth:`getPixel<NatronGui.PyViewer.getPixel>` (x,y[,input=0])
- def :meth:`getImage<NatronGui.PyViewer.getImage>` ([input=0[, region]])
- def :meth:`getGain<NatronGui.PyViewer.getGain>` ()
- def :meth:`setGain<NatronGui.PyViewer.setGain>` (gain)
- def :meth:`getGamma<NatronGui.PyViewer.getGamma>` ()
- def :meth:`setGamma<NatronGui.PyViewer.setGamma>` (gamma)
- def :meth:`isAutoContrastEnabled<NatronGui.PyViewer.isAutoContrastEnabled>` ()
- def :meth:`setAutoContrastEnabled<NatronGui.PyViewer.setAutoContrastEnabled>` (enabled)
- def :meth:`getColorspace<NatronGui.PyViewer.getColorspace>` ()
- def :meth:`setColorspace<NatronGui.PyViewer.setColorspace>` (colorspace)
- def :meth:`getLayer<NatronGui.PyViewer.getLayer>` ()
- def :meth:`setLayer<NatronGui.PyViewer.setLayer>` (layer)
- def :meth:`getAlphaChannel<NatronGui.PyViewer.getAlphaChannel>` ()
- def :meth:`setAlphaChannel<NatronGui.PyViewer.setAlphaChannel>` (channel)
- def :meth:`isCheckerboardEnabled<NatronGui.PyViewer.isCheckerboardEnabled>` ()
- def :meth:`setCheckerboardEnabled<NatronGui.PyViewer.setCheckerboardEnabled>` (enabled)
- def :meth:`isUserRoIEnabled<NatronGui.PyViewer.isUserRoIEnabled>` ()
- def :meth:`setUserRoIEnabled<NatronGui.PyViewer.setUserRoIEnabled>` (enabled)
- def :meth:`getUserRoI<NatronGui.PyViewer.getUserRoI>` ()
- def :meth:`setUserRoI<NatronGui.PyViewer.setUserRoI>` (roi)
- def :meth:`isClipToProjectEnabled<NatronGui.PyViewer.isClipToProjectEnabled>` ()
- def :meth:`setClipToProjectEnabled<NatronGui.PyViewer.setClipToProjectEnabled>` (enabled)
- def :meth:`isFullFrameProcessingEnabled<NatronGui.PyViewer.isFullFrameProcessingEnabled>` ()
- def :meth:`setFullFrameProcessingEnabled<NatronGui.PyViewer.setFullFrameProcessingEnabled>` (enabled)
- def :meth:`getFps<NatronGui.PyViewer.getFps>` ()
- def :meth:`setFps<NatronGui.PyViewer.setFps>` (fps)
- def :meth:`isFpsLocked<NatronGui.PyViewer.isFpsLocked>` ()
- def :meth:`setFpsLocked<NatronGui.PyViewer.setFpsLocked>` (locked)
- def :meth:`isPaused<NatronGui.PyViewer.isPaused>` ([input=0])
- def :meth:`setPaused<NatronGui.PyViewer.setPaused>` (paused[, allInputs=True])
- def :meth:`isLeftToolbarVisible<NatronGui.PyViewer.isLeftToolbarVisible>` ()
- def :meth:`setLeftToolbarVisible<NatronGui.PyViewer.setLeftToolbarVisible>` (visible)
- def :meth:`isRightToolbarVisible<NatronGui.PyViewer.isRightToolbarVisible>` ()
- def :meth:`setRightToolbarVisible<NatronGui.PyViewer.setRightToolbarVisible>` (visible)
- def :meth:`isTopToolbarVisible<NatronGui.PyViewer.isTopToolbarVisible>` ()
- def :meth:`setTopToolbarVisible<NatronGui.PyViewer.setTopToolbarVisible>` (visible)
- def :meth:`isPlayerVisible<NatronGui.PyViewer.isPlayerVisible>` ()
- def :meth:`setPlayerVisible<NatronGui.PyViewer.setPlayerVisible>` (visible)
- def :meth:`isInfobarVisible<NatronGui.PyViewer.isInfobarVisible>` ()
- def :meth:`setInfobarVisible<NatronGui.PyViewer.setInfobarVisible>` (visible)
- def :meth:`isTimelineVisible<NatronGui.PyViewer.isTimelineVisible>` ()
- def :meth:`setTimelineVisible<NatronGui.PyViewer.setTimelineVisible>` (visible)

.. _pyViewer.details:

Detailed Description
---------------------------

This class is a wrapper around a Natron Viewer, exposing all functionalities available as
user interaction to the Python API.


To get a :doc:`PyViewer` , use the :func:`getViewer(scriptName)<NatronGui.GuiApp.getViewer>` function,
passing it the *script-name* of a viewer node.

While the viewer node is deleted but kept for undo, the functions of its PyViewer do nothing. Once the node is
destroyed (freed, see :func:`Effect.destroy()<NatronEngine.Effect.destroy>`), they raise :class:`RuntimeError`
("The node was destroyed").

A PyViewer drives the user interface, which only the main thread may use: the functions that change the viewer
(the setters, :func:`seek()<NatronGui.PyViewer.seek>`, the playback functions,
:func:`redraw()<NatronGui.PyViewer.redraw>`, :func:`renderCurrentFrame()<NatronGui.PyViewer.renderCurrentFrame>`
and :func:`fit()<NatronGui.PyViewer.fit>`), :func:`getPixel()<NatronGui.PyViewer.getPixel>` and
:func:`getImage()<NatronGui.PyViewer.getImage>` raise :class:`RuntimeError` when not called from the main thread,
e.g. from a callback that runs in a render thread. The getters don't check the thread, but read the user interface
too: call them from the main thread as well.


Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: PyViewer.seek(frame)

    :param frame: :class:`int`

Seek the timeline to a particular frame. All other viewers in the project will be synchronized
to that frame.



.. method:: PyViewer.getCurrentFrame()

    :rtype: :class:`int`

Returns the current frame on the timeline.


.. method:: PyViewer.startForward()

Starts playback, playing the video normally.


.. method:: PyViewer.startBackward()

Starts playback backward, like a rewind.


.. method:: PyViewer.pause()

Pauses the viewer if the playback is ongoing.


.. method:: PyViewer.redraw()

Redraws the OpenGL widget without actually re-rendering the internal image. This is
provided for convenience as sometimes the viewer might need refreshing for OpenGL overlays.


.. method:: PyViewer.renderCurrentFrame([useCache=True])

    :param useCache: :class:`bool`

    Renders the current frame on the timeline. If *useCache* is False, the cache will not be used
    and the frame will be completely re-rendered. A viewer in a tab behind another tab
    of its pane doesn't render its current frame, and keeps its last image.


.. method:: PyViewer.setFrameRange(firstFrame,lastFrame)

        :param firstFrame: :class:`int`
        :param lastFrame: :class:`int`

Set the frame range on the Viewer to be \[*firstFrame* , *lastFrame*\] (included).


.. method:: PyViewer.getFrameRange()

    :rtype: :class:`Tuple`

Returns a 2-dimensional tuple of :class:`int` containing \[*firstFrame* , *lastFrame*\].


.. method:: PyViewer.setPlaybackMode(mode)

    :param mode: :class:`NatronEngine.Natron.PlaybackModeEnum`

Set the playback mode for the Viewer, it can be either **bouncing**, **looping** or
**playing once**.


.. method:: PyViewer.getPlaybackMode()

    :rtype: :class:`NatronEngine.Natron.PlaybackModeEnum`

Returns the playback mode for this Viewer.


.. method:: PyViewer.getCompositingOperator()

    :rtype: :class:`NatronEngine.Natron.ViewerCompositingOperatorEnum`

Returns the current compositing operator applied by the Viewer.


.. method:: PyViewer.setCompositingOperator(operator)

    :param operator: :class:`NatronEngine.Natron.ViewerCompositingOperatorEnum`

Set the current compositing operator applied by the Viewer.


.. method:: PyViewer.getAInput()

    :rtype: :class:`int`

Returns the **index** of the input (the same index used by :func:`getInput(index)<NatronEngine.Effect.getInput>`) used by
the **A** choice of the Viewer.


.. method:: PyViewer.setAInput(index)

    :param index: :class:`int`

Set the **index** of the input (the same index used by :func:`getInput(index)<NatronEngine.Effect.getInput>`) used by
the **A** choice of the Viewer.



.. method:: PyViewer.getBInput()

    :rtype: :class:`int`

Returns the **index** of the input (the same index used by :func:`getInput(index)<NatronEngine.Effect.getInput>`) used by
the **B** choice of the Viewer.


.. method:: PyViewer.setBInput(index)

    :param index: :class:`int`

Set the **index** of the input (the same index used by :func:`getInput(index)<NatronEngine.Effect.getInput>`) used by
the **B** choice of the Viewer.


.. method:: PyViewer.setChannels(channels)

    :param channels: :class:`NatronEngine.Natron.DisplayChannelsEnum`

Set the *channels* to be displayed on the Viewer.


.. method:: PyViewer.getChannels()

    :rtype: :class:`NatronEngine.Natron.DisplayChannelsEnum`

Returns the current *channels*  displayed on the Viewer.


.. method:: PyViewer.setProxyModeEnabled(enabled)

    :param enabled: :class:`bool`

Set the proxy mode *enabled*.

.. method:: PyViewer.isProxyModeEnabled()

    :rtype: :class:`bool`

Returns whether the proxy mode is *enabled*.


.. method:: PyViewer.setProxyIndex(index)

    :param index: :class:`int`

Set the *index* of the proxy to use. This is the index in the combobox on the graphical
user interface, e.g.  *index = 0* will be *2*

.. method:: PyViewer.getProxyIndex()

    :rtype: :class:`int`

Returns the *index* of the proxy in use. This is the index in the combobox on the graphical
user interface, e.g.  *index = 0* will be *2*


.. method:: PyViewer.setCurrentView(viewIndex)

    :param viewIndex: :class:`int`

Set the view to display the given *viewIndex*. This is the index in the multi-view combobox
visible when the number of views in the project settings has been set to a value greater than 1.

.. method:: PyViewer.getCurrentView()

    :rtype: :class:`int`

Returns the currently  displayed view index. This is the index in the multi-view combobox
visible when the number of views in the project settings has been set to a value greater than 1.

.. method:: PyViewer.fit()

    Fits the image to the viewer, as the *F* key does. Raises :class:`RuntimeError` when not called from
    the main thread.

    .. versionadded:: 2.6

.. method:: PyViewer.getZoom()

    :rtype: :class:`float`

    Returns the zoom factor of the viewer: 1 shows one image pixel per screen pixel (100%).

    .. versionadded:: 2.6

.. method:: PyViewer.setZoom(zoom)

    :param zoom: :class:`float`

    Sets the zoom factor of the viewer (see :meth:`getZoom()<NatronGui.PyViewer.getZoom>`), keeping the
    point at the centre of the viewport fixed, as the zoom menu of the viewer does. Raises
    :class:`ValueError` if *zoom* is not positive, and :class:`RuntimeError` when not called from the main
    thread.

    .. versionadded:: 2.6

.. method:: PyViewer.getCenter()

    :rtype: :class:`Double2DTuple<NatronEngine.Double2DTuple>`

    Returns the canvas coordinates of the centre of the viewport. The canvas coordinates are the
    coordinates of the image and of the overlays: the origin is the bottom-left corner of the project
    format, *y* points up, and the pixel aspect ratio is included.

    .. versionadded:: 2.6

.. method:: PyViewer.setCenter(x, y)

    :param x: :class:`float`
    :param y: :class:`float`

    Pans the viewer so that the canvas point (*x*, *y*) is at the centre of the viewport. Raises
    :class:`RuntimeError` when not called from the main thread.

    .. versionadded:: 2.6

.. method:: PyViewer.canvasToWidget(x, y)

    :rtype: :class:`Double2DTuple<NatronEngine.Double2DTuple>`

    Converts the canvas coordinates (*x*, *y*) to the coordinates of the viewer widget, in Qt logical
    pixels with the origin at the top-left corner, e.g. to place a PySide widget over the viewer.

    .. versionadded:: 2.6

.. method:: PyViewer.widgetToCanvas(x, y)

    :rtype: :class:`Double2DTuple<NatronEngine.Double2DTuple>`

    Converts the coordinates of the viewer widget to canvas coordinates
    (the inverse of :meth:`canvasToWidget()<NatronGui.PyViewer.canvasToWidget>`).

    .. versionadded:: 2.6

.. method:: PyViewer.getPixel(x, y[, input=0])

    :param input: :class:`int`
    :rtype: :class:`ColorTuple<NatronEngine.ColorTuple>`

    Returns the linear RGBA value of the last rendered image at the canvas point (*x*, *y*) for the input
    A (0) or B (1), before the display LUT: the value of the colour picker. Call
    :meth:`App.waitForRenders()<NatronEngine.App.waitForRenders>` first: during a render, it is the value
    of the previous image. Raises :class:`ValueError` if there is no image at that point, and
    :class:`RuntimeError` when not called from the main thread.

    .. versionadded:: 2.6

.. method:: PyViewer.getImage([input=0[, region]])

    :param input: :class:`int`
    :param region: :class:`RectD<NatronEngine.RectD>`
    :rtype: :class:`tuple`

    Returns the linear RGBA image of the last render for the input A (0) or B (1), before the display
    LUT, within *region* (canvas coordinates; the whole image if omitted or *None*), as a tuple
    ``(bounds, pixels)``. *bounds* is a :class:`RectD<NatronEngine.RectD>` with the area of the returned
    pixels in canvas coordinates. *pixels* is a :class:`bytes` object holding four 32-bit floats (R, G, B,
    A) per pixel, row by row from the bottom row: read it with ``array.array('f', pixels)`` or
    ``numpy.frombuffer(pixels, numpy.float32)``. The image is at the mipmap level that the viewer
    rendered for its zoom (1 image pixel per 2\ :sup:`level` canvas units; the bounds tell the size), or
    the closest level rendered. Call :meth:`App.waitForRenders()<NatronEngine.App.waitForRenders>` first:
    during a render, it is the previous image. Raises :class:`ValueError` if the viewer shows no image
    (in that region), and :class:`RuntimeError` when not called from the main thread.

    .. versionadded:: 2.6

.. method:: PyViewer.getGain()

    :rtype: :class:`float`

    Returns the gain of the viewer, a factor: the viewer shows it in f-stops, 2 to the power of the
    f-stops is the factor (1 for 0 f-stop).

    .. versionadded:: 2.6

.. method:: PyViewer.setGain(gain)

    :param gain: :class:`float`

    Sets the gain of the viewer (see :meth:`getGain()<NatronGui.PyViewer.getGain>`). Raises
    :class:`ValueError` if *gain* is not positive.

    .. versionadded:: 2.6

.. method:: PyViewer.getGamma()

    :rtype: :class:`float`

    Returns the gamma of the viewer (1 by default).

    .. versionadded:: 2.6

.. method:: PyViewer.setGamma(gamma)

    :param gamma: :class:`float`

    Sets the gamma of the viewer. Raises :class:`ValueError` if *gamma* is not positive.

    .. versionadded:: 2.6

.. method:: PyViewer.isAutoContrastEnabled()

    :rtype: :class:`bool`

    Returns whether the auto-contrast of the viewer is on: the displayed values are stretched between the
    minimum and the maximum of the image.

    .. versionadded:: 2.6

.. method:: PyViewer.setAutoContrastEnabled(enabled)

    :param enabled: :class:`bool`

    Turns the auto-contrast of the viewer on or off.

    .. versionadded:: 2.6

.. method:: PyViewer.getColorspace()

    :rtype: :class:`str`

    Returns the colorspace in which the viewer displays the image, as its menu names it: "Linear(None)",
    "sRGB" or "Rec.709".

    .. versionadded:: 2.6

.. method:: PyViewer.setColorspace(colorspace)

    :param colorspace: :class:`str`

    Sets the colorspace of the display (see :meth:`getColorspace()<NatronGui.PyViewer.getColorspace>`).
    Raises :class:`ValueError` if the menu has no such colorspace.

    .. versionadded:: 2.6

.. method:: PyViewer.getLayer()

    :rtype: :class:`str`

    Returns the layer that the viewer displays, as its layer menu names it (e.g. "Color.RGBA"), or "-"
    when it displays none.

    .. versionadded:: 2.6

.. method:: PyViewer.setLayer(layer)

    :param layer: :class:`str`

    Sets the layer that the viewer displays (see :meth:`getLayer()<NatronGui.PyViewer.getLayer>`). If
    the input has no such layer, the viewer keeps the layer that it displays.

    .. versionadded:: 2.6

.. method:: PyViewer.getAlphaChannel()

    :rtype: :class:`str`

    Returns the channel that the viewer uses as alpha, as its alpha channel menu names it (e.g.
    "Color.A"), or "-" when it uses none.

    .. versionadded:: 2.6

.. method:: PyViewer.setAlphaChannel(channel)

    :param channel: :class:`str`

    Sets the channel that the viewer uses as alpha (see
    :meth:`getAlphaChannel()<NatronGui.PyViewer.getAlphaChannel>`), kept as the layer is by
    :meth:`setLayer()<NatronGui.PyViewer.setLayer>`.

    .. versionadded:: 2.6

.. method:: PyViewer.isCheckerboardEnabled()

    :rtype: :class:`bool`

    Returns whether the viewer shows a checkerboard behind the transparent parts of the image.

    .. versionadded:: 2.6

.. method:: PyViewer.setCheckerboardEnabled(enabled)

    :param enabled: :class:`bool`

    Shows or hides the checkerboard behind the transparent parts of the image.

    .. versionadded:: 2.6

.. method:: PyViewer.isUserRoIEnabled()

    :rtype: :class:`bool`

    Returns whether the user region of interest is on: the viewer renders only inside it.

    .. versionadded:: 2.6

.. method:: PyViewer.setUserRoIEnabled(enabled)

    :param enabled: :class:`bool`

    Turns the user region of interest on or off.

    .. versionadded:: 2.6

.. method:: PyViewer.getUserRoI()

    :rtype: :class:`RectD<NatronEngine.RectD>`

    Returns the user region of interest, in canonical coordinates (the canvas coordinates of
    :meth:`getCenter()<NatronGui.PyViewer.getCenter>`), also while it is off.

    .. versionadded:: 2.6

.. method:: PyViewer.setUserRoI(roi)

    :param roi: :class:`RectD<NatronEngine.RectD>`

    Sets the user region of interest (see :meth:`getUserRoI()<NatronGui.PyViewer.getUserRoI>`); it is
    used once it is on. Raises :class:`ValueError` if *roi* is empty.

    .. versionadded:: 2.6

.. method:: PyViewer.isClipToProjectEnabled()

    :rtype: :class:`bool`

    Returns whether the viewer shows only the part of the image inside the project format.

    .. versionadded:: 2.6

.. method:: PyViewer.setClipToProjectEnabled(enabled)

    :param enabled: :class:`bool`

    Turns the clipping to the project format on or off.

    .. versionadded:: 2.6

.. method:: PyViewer.isFullFrameProcessingEnabled()

    :rtype: :class:`bool`

    Returns whether the viewer renders the whole image, instead of only its visible part.

    .. versionadded:: 2.6

.. method:: PyViewer.setFullFrameProcessingEnabled(enabled)

    :param enabled: :class:`bool`

    Turns the full-frame processing on or off.

    .. versionadded:: 2.6

.. method:: PyViewer.getFps()

    :rtype: :class:`float`

    Returns the playback frame rate of the viewer, used while it is not locked to the frame rate of the
    project (see :meth:`isFpsLocked()<NatronGui.PyViewer.isFpsLocked>`).

    .. versionadded:: 2.6

.. method:: PyViewer.setFps(fps)

    :param fps: :class:`float`

    Sets the playback frame rate of the viewer. Raises :class:`ValueError` if *fps* is not positive.

    .. versionadded:: 2.6

.. method:: PyViewer.isFpsLocked()

    :rtype: :class:`bool`

    Returns whether the playback frame rate of the viewer follows the frame rate of the project.

    .. versionadded:: 2.6

.. method:: PyViewer.setFpsLocked(locked)

    :param locked: :class:`bool`

    Locks the playback frame rate of the viewer to the frame rate of the project, or unlocks it.

    .. versionadded:: 2.6

.. method:: PyViewer.isPaused([input=0])

    :param input: :class:`int`
    :rtype: :class:`bool`

    Returns whether the viewer is paused (it doesn't render) for the input A (0) or B (1). Raises
    :class:`ValueError` for another input.

    .. versionadded:: 2.6

.. method:: PyViewer.setPaused(paused[, allInputs=True])

    :param paused: :class:`bool`
    :param allInputs: :class:`bool`

    Pauses or resumes the viewer for the input A, and for the input B too if *allInputs*, as the pause
    button does (with *Shift* for the input A only).

    .. versionadded:: 2.6

.. method:: PyViewer.isLeftToolbarVisible()

    :rtype: :class:`bool`

    Returns whether the left toolbar (the tools of the node being edited) of the viewer is shown.

    .. versionadded:: 2.6

.. method:: PyViewer.setLeftToolbarVisible(visible)

    :param visible: :class:`bool`

    Shows or hides the left toolbar (the tools of the node being edited) of the viewer.

    .. versionadded:: 2.6

.. method:: PyViewer.isRightToolbarVisible()

    :rtype: :class:`bool`

    Returns whether the right toolbar of the viewer is shown.

    .. versionadded:: 2.6

.. method:: PyViewer.setRightToolbarVisible(visible)

    :param visible: :class:`bool`

    Shows or hides the right toolbar of the viewer.

    .. versionadded:: 2.6

.. method:: PyViewer.isTopToolbarVisible()

    :rtype: :class:`bool`

    Returns whether the top toolbar (the settings of the viewer) of the viewer is shown.

    .. versionadded:: 2.6

.. method:: PyViewer.setTopToolbarVisible(visible)

    :param visible: :class:`bool`

    Shows or hides the top toolbar (the settings of the viewer) of the viewer.

    .. versionadded:: 2.6

.. method:: PyViewer.isPlayerVisible()

    :rtype: :class:`bool`

    Returns whether the player (the playback controls) of the viewer is shown.

    .. versionadded:: 2.6

.. method:: PyViewer.setPlayerVisible(visible)

    :param visible: :class:`bool`

    Shows or hides the player (the playback controls) of the viewer.

    .. versionadded:: 2.6

.. method:: PyViewer.isInfobarVisible()

    :rtype: :class:`bool`

    Returns whether the information bar (the format, the colour under the pointer) of the viewer is shown.

    .. versionadded:: 2.6

.. method:: PyViewer.setInfobarVisible(visible)

    :param visible: :class:`bool`

    Shows or hides the information bar (the format, the colour under the pointer) of the viewer.

    .. versionadded:: 2.6

.. method:: PyViewer.isTimelineVisible()

    :rtype: :class:`bool`

    Returns whether the timeline of the viewer is shown.

    .. versionadded:: 2.6

.. method:: PyViewer.setTimelineVisible(visible)

    :param visible: :class:`bool`

    Shows or hides the timeline of the viewer.

    .. versionadded:: 2.6
