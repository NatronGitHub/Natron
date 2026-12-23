.. currentmodule:: NatronGuiRecorder
.. _ViewerRecorder:

ViewerRecorder
**************

.. versionadded:: 2.6

Synopsis
--------

Records the settings of a Viewer: :meth:`ProjectGuiRecorder.viewer()<NatronGuiRecorder.ProjectGuiRecorder.viewer>`
returns it. Its functions have the names of the setters of :doc:`../NatronGui/PyViewer`, and record the same
settings; those that it doesn't record keep the values of a new Viewer.

Functions
^^^^^^^^^

- def :meth:`setProjection<NatronGuiRecorder.ViewerRecorder.setProjection>` (left,bottom,zoom)
- def :meth:`setZoomedOrPannedSinceFit<NatronGuiRecorder.ViewerRecorder.setZoomedOrPannedSinceFit>` (zoomedOrPanned)
- def :meth:`setGain<NatronGuiRecorder.ViewerRecorder.setGain>` (gain)
- def :meth:`setGamma<NatronGuiRecorder.ViewerRecorder.setGamma>` (gamma)
- def :meth:`setAutoContrastEnabled<NatronGuiRecorder.ViewerRecorder.setAutoContrastEnabled>` (enabled)
- def :meth:`setColorspace<NatronGuiRecorder.ViewerRecorder.setColorspace>` (colorspace)
- def :meth:`setChannels<NatronGuiRecorder.ViewerRecorder.setChannels>` (channels)
- def :meth:`setLayer<NatronGuiRecorder.ViewerRecorder.setLayer>` (layer)
- def :meth:`setAlphaChannel<NatronGuiRecorder.ViewerRecorder.setAlphaChannel>` (channel)
- def :meth:`setCompositingOperator<NatronGuiRecorder.ViewerRecorder.setCompositingOperator>` (operator)
- def :meth:`setAInput<NatronGuiRecorder.ViewerRecorder.setAInput>` (index)
- def :meth:`setBInput<NatronGuiRecorder.ViewerRecorder.setBInput>` (index)
- def :meth:`setProxyModeEnabled<NatronGuiRecorder.ViewerRecorder.setProxyModeEnabled>` (enabled)
- def :meth:`setProxyIndex<NatronGuiRecorder.ViewerRecorder.setProxyIndex>` (index)
- def :meth:`setCheckerboardEnabled<NatronGuiRecorder.ViewerRecorder.setCheckerboardEnabled>` (enabled)
- def :meth:`setUserRoIEnabled<NatronGuiRecorder.ViewerRecorder.setUserRoIEnabled>` (enabled)
- def :meth:`setUserRoI<NatronGuiRecorder.ViewerRecorder.setUserRoI>` (roi)
- def :meth:`setClipToProjectEnabled<NatronGuiRecorder.ViewerRecorder.setClipToProjectEnabled>` (enabled)
- def :meth:`setFullFrameProcessingEnabled<NatronGuiRecorder.ViewerRecorder.setFullFrameProcessingEnabled>` (enabled)
- def :meth:`setFps<NatronGuiRecorder.ViewerRecorder.setFps>` (fps)
- def :meth:`setFpsLocked<NatronGuiRecorder.ViewerRecorder.setFpsLocked>` (locked)
- def :meth:`setPaused<NatronGuiRecorder.ViewerRecorder.setPaused>` (paused[,allInputs=True])
- def :meth:`setFrameRange<NatronGuiRecorder.ViewerRecorder.setFrameRange>` (firstFrame,lastFrame)
- def :meth:`setLeftToolbarVisible<NatronGuiRecorder.ViewerRecorder.setLeftToolbarVisible>` (visible)
- def :meth:`setRightToolbarVisible<NatronGuiRecorder.ViewerRecorder.setRightToolbarVisible>` (visible)
- def :meth:`setTopToolbarVisible<NatronGuiRecorder.ViewerRecorder.setTopToolbarVisible>` (visible)
- def :meth:`setPlayerVisible<NatronGuiRecorder.ViewerRecorder.setPlayerVisible>` (visible)
- def :meth:`setInfobarVisible<NatronGuiRecorder.ViewerRecorder.setInfobarVisible>` (visible)
- def :meth:`setTimelineVisible<NatronGuiRecorder.ViewerRecorder.setTimelineVisible>` (visible)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: NatronGuiRecorder.ViewerRecorder.setProjection(left, bottom, zoom)

    Records the canvas point at the bottom-left corner of the viewport, and the zoom factor (1: one image pixel per screen pixel). Raises :class:`ValueError` if *zoom* is not positive.

.. method:: NatronGuiRecorder.ViewerRecorder.setZoomedOrPannedSinceFit(zoomedOrPanned)

    Records whether the user zoomed or panned since the image was fitted: if not, the Viewer fits the image again when it is shown (False for a new Viewer).

.. method:: NatronGuiRecorder.ViewerRecorder.setGain(gain)

    Records the gain, a factor (see :meth:`PyViewer.getGain()<NatronGui.PyViewer.getGain>`). Raises :class:`ValueError` if it is not positive.

.. method:: NatronGuiRecorder.ViewerRecorder.setGamma(gamma)

    Records the gamma. Raises :class:`ValueError` if it is not positive.

.. method:: NatronGuiRecorder.ViewerRecorder.setAutoContrastEnabled(enabled)

    Records the auto-contrast.

.. method:: NatronGuiRecorder.ViewerRecorder.setColorspace(colorspace)

    Records the colorspace of the display, as the menu of the Viewer names it ("Linear(None)", "sRGB" or "Rec.709").

.. method:: NatronGuiRecorder.ViewerRecorder.setChannels(channels)

    Records the displayed channels (:class:`NatronEngine.Natron.DisplayChannelsEnum`).

.. method:: NatronGuiRecorder.ViewerRecorder.setLayer(layer)

    Records the displayed layer (see :meth:`PyViewer.getLayer()<NatronGui.PyViewer.getLayer>`).

.. method:: NatronGuiRecorder.ViewerRecorder.setAlphaChannel(channel)

    Records the channel used as alpha (see :meth:`PyViewer.getAlphaChannel()<NatronGui.PyViewer.getAlphaChannel>`).

.. method:: NatronGuiRecorder.ViewerRecorder.setCompositingOperator(operator)

    Records the compositing operator of the inputs A and B (:class:`NatronEngine.Natron.ViewerCompositingOperatorEnum`).

.. method:: NatronGuiRecorder.ViewerRecorder.setAInput(index)

    Records the index of the input of the Viewer node displayed as A.

.. method:: NatronGuiRecorder.ViewerRecorder.setBInput(index)

    Records the index of the input of the Viewer node displayed as B.

.. method:: NatronGuiRecorder.ViewerRecorder.setProxyModeEnabled(enabled)

    Records the proxy mode.

.. method:: NatronGuiRecorder.ViewerRecorder.setProxyIndex(index)

    Records the proxy level, as :meth:`PyViewer.setProxyIndex()<NatronGui.PyViewer.setProxyIndex>` gives it. Raises :class:`ValueError` if it is negative.

.. method:: NatronGuiRecorder.ViewerRecorder.setCheckerboardEnabled(enabled)

    Records the checkerboard behind the transparent parts of the image.

.. method:: NatronGuiRecorder.ViewerRecorder.setUserRoIEnabled(enabled)

    Records the user region of interest.

.. method:: NatronGuiRecorder.ViewerRecorder.setUserRoI(roi)

    Records the user region of interest (:class:`RectD<NatronEngine.RectD>`, canonical coordinates). Raises :class:`ValueError` if it is empty.

.. method:: NatronGuiRecorder.ViewerRecorder.setClipToProjectEnabled(enabled)

    Records the clipping to the project format.

.. method:: NatronGuiRecorder.ViewerRecorder.setFullFrameProcessingEnabled(enabled)

    Records the full-frame processing.

.. method:: NatronGuiRecorder.ViewerRecorder.setFps(fps)

    Records the playback frame rate, used while it is not locked to the project's. Raises :class:`ValueError` if it is not positive.

.. method:: NatronGuiRecorder.ViewerRecorder.setFpsLocked(locked)

    Records whether the playback frame rate follows the project's.

.. method:: NatronGuiRecorder.ViewerRecorder.setPaused(paused[, allInputs=True])

    Records whether the Viewer is paused, for the input A, and for the input B too if *allInputs*.

.. method:: NatronGuiRecorder.ViewerRecorder.setFrameRange(firstFrame, lastFrame)

    Records the frame range of the timeline of the Viewer. Raises :class:`ValueError` if *firstFrame* is after *lastFrame*.
    A Viewer whose frame range is not recorded gets the frame range of the project when the data are applied,
    as a new Viewer.

.. method:: NatronGuiRecorder.ViewerRecorder.setLeftToolbarVisible(visible)

    Records whether the left toolbar is shown.

.. method:: NatronGuiRecorder.ViewerRecorder.setRightToolbarVisible(visible)

    Records whether the right toolbar is shown.

.. method:: NatronGuiRecorder.ViewerRecorder.setTopToolbarVisible(visible)

    Records whether the top toolbar is shown.

.. method:: NatronGuiRecorder.ViewerRecorder.setPlayerVisible(visible)

    Records whether the player is shown.

.. method:: NatronGuiRecorder.ViewerRecorder.setInfobarVisible(visible)

    Records whether the information bar is shown.

.. method:: NatronGuiRecorder.ViewerRecorder.setTimelineVisible(visible)

    Records whether the timeline is shown.
