.. currentmodule:: NatronEngine
.. _Tracker:

Tracker
*******

Synopsis
--------

This class is a container for :doc:`tracks<Track>`
See :ref:`detailed<tracker.details>` description below.

Functions
^^^^^^^^^

- def :meth:`createTrack<NatronEngine.Tracker.createTrack>` ([usePatternMatching])
- def :meth:`getTrackByName<NatronEngine.Tracker.getTrackByName>` (scriptName)
- def :meth:`getAllTracks<NatronEngine.Tracker.getAllTracks>` ()
- def :meth:`getSelectedTracks<NatronEngine.Tracker.getSelectedTracks>` ()
- def :meth:`startTracking<NatronEngine.Tracker.startTracking>` (tracks, start, end, forward)
- def :meth:`stopTracking<NatronEngine.Tracker.stopTracking>` ()
- def :meth:`isTracking<NatronEngine.Tracker.isTracking>` ()

.. _tracker.details:

Detailed Description
--------------------

The Tracker is a special class attached to :doc:`effects<Effect>` that needs
tracking capabilities. It contains all :doc:`tracks<Track>` for this node
and also allows one to start and stop tracking from a Python script.

.. _tracker.mainThread:

:func:`createTrack()<NatronEngine.Tracker.createTrack>`, :func:`startTracking()<NatronEngine.Tracker.startTracking>`
and the functions that edit a track, :func:`Track.setScriptName()<NatronEngine.Track.setScriptName>`,
:func:`Track.setLabel()<NatronEngine.Track.setLabel>`, :func:`Track.setUserKeyframe()<NatronEngine.Track.setUserKeyframe>`,
:func:`Track.removeUserKeyframe()<NatronEngine.Track.removeUserKeyframe>` and
:func:`Track.reset()<NatronEngine.Track.reset>`, must be called from the main thread: in a render callback
(*beforeFrameRender*, *afterFrameRender*...) or a Python thread, they raise :class:`RuntimeError` ("... must be called
from the main thread"). Create, edit and track the tracks on the main thread instead, before or between the calls to
:func:`App.render()<NatronEngine.App.render>`. The values of the parameters of a track
(:func:`Track.getParam()<NatronEngine.Track.getParam>`) can be set on any thread, and
:func:`stopTracking()<NatronEngine.Tracker.stopTracking>` can be called on any thread: it only asks the tracking to
stop, as the *Stop* button does.

.. versionchanged:: 2.6
   :func:`createTrack()<NatronEngine.Tracker.createTrack>`, :func:`startTracking()<NatronEngine.Tracker.startTracking>`,
   :func:`Track.setScriptName()<NatronEngine.Track.setScriptName>` and :func:`Track.reset()<NatronEngine.Track.reset>`
   raise :class:`RuntimeError` off the main thread. Before, they edited the tracks, or started the tracking, on the
   calling thread. (The other functions of this list are new in 2.6.)

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: Tracker.createTrack([usePatternMatching])

    :param usePatternMatching: :class:`bool`
    :rtype: :class:`Track<NatronEngine.Track>`

    Creates a new track in the tracker with default values. It uses pattern matching (the
    TrackerPM plug-in of openfx-misc) if *usePatternMatching* is True, and not if it is False;
    without *usePatternMatching*, as the *Use Pattern Matching* parameter of the node says.
    Returns None, and prints why, if the track cannot be created (a pattern-matching track
    without the TrackerPM plug-in).

    .. versionchanged:: 2.6
       The *usePatternMatching* argument. None if the track cannot be created.


.. method:: Tracker.getTrackByName(scriptName)

    :rtype: :class:`Track<NatronEngine.Track>`

    Returns a track matching the given *scriptName* if any



.. method:: Tracker.getAllTracks()

    :rtype: :class:`sequence`

    Returns all the tracks in this Tracker.

.. method:: Tracker.getSelectedTracks()

    :rtype: :class:`sequence`

    Returns the user selected tracks

.. method:: Tracker.startTracking(tracks, start, end, forward)

    Start tracking the given *tracks* from *start* frame to *end* frame (*end* frame will
    not be tracked) in the direction given by *forward*.
    If *forward* is **False**, then *end* is expected to be lesser than *start*.
    The tracking runs in the background: this function returns at once, and
    :meth:`isTracking()<NatronEngine.Tracker.isTracking>` is True until the tracking ends.

.. method:: Tracker.stopTracking()

    Stop any ongoing tracking for this Tracker, also one that
    :meth:`startTracking<NatronEngine.Tracker.startTracking>` asked for and that
    did not start yet.


.. method:: Tracker.isTracking()

    :rtype: :class:`bool`

    Returns True while a tracking of this Tracker is not finished: from
    :meth:`startTracking()<NatronEngine.Tracker.startTracking>` (also before the tracking
    thread starts), or from one of the tracking buttons of the node, until the last frame is
    tracked, all the tracks are lost, or :meth:`stopTracking()<NatronEngine.Tracker.stopTracking>`
    stops it.
    When the node computes a transform from the tracks (its *Motion Type* is not *None*), the
    solve runs on the main thread after the tracking: process the events, e.g. with
    :meth:`app.waitForRenders()<NatronEngine.App.waitForRenders>`, to get its result::

        import time

        tracker.startTracking(tracks, 1, 11, True)
        deadline = time.time() + 600
        while tracker.isTracking() and time.time() < deadline:
            time.sleep(0.1)
        if tracker.isTracking():
            tracker.stopTracking()  # too long
        app.waitForRenders()  # the transform solved from the tracks

    In the GUI (the Script Editor, a callback), the interface does not respond while such a
    loop waits: see :ref:`runTracking`.

    .. versionadded:: 2.6
