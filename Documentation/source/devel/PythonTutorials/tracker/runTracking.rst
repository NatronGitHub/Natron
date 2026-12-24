.. _runTracking:

Run the tracking
================

:func:`startTracking(tracks, start, end, forward)<NatronEngine.Tracker.startTracking>`
tracks the given tracks from frame *start* to frame *end*, *end* excluded.
It returns as soon as the tracking has started: the tracking itself runs in a
separate thread, and writes a keyframe on the ``centerPoint`` parameter of each
track at each tracked frame.

:func:`isTracking()<NatronEngine.Tracker.isTracking>` is True until the tracking is
finished, so a script that needs the result waits for it. The ``trackRange``
function below starts the tracking, waits for its end, and then tells the tracks
that have a keyframe on the last frame from those that failed. To know whether
and where a track failed, the script turns on the
*Animate Enabled* (``autoKeyEnabled``) parameter of the Tracker node: Natron then
sets a keyframe with the value *False* on the ``enabled`` parameter of the track
at the frame where it failed. The tracking stops when all the tracks have failed.

::

    import time

    def hasFailed(track, first, last):
        # True if the "enabled" parameter of the track was set to False by
        # the tracking at a frame between first and last
        enabled = track.getParam("enabled")
        for k in range(enabled.getNumKeys(0)):
            ok, frame = enabled.getKeyTime(k, 0)
            if ok and first < frame <= last and not enabled.getValueAtTime(frame):
                return True
        return False

    def trackRange(trackerNode, tracks, first, last, timeout=600):

        tracker = trackerNode.getTrackerContext()

        # set a keyframe on "enabled" where a track fails
        # (the previous setting is restored at the end)
        autoKey = trackerNode.getParam("autoKeyEnabled")
        autoKeyWasOn = autoKey.get()
        autoKey.set(True)

        # track from first to last (included)
        tracker.startTracking(tracks, first, last + 1, True)

        # wait until the tracking is finished
        startTime = time.time()
        while tracker.isTracking() and time.time() - startTime < timeout:
            time.sleep(0.1)
        if tracker.isTracking():
            # timeout: stop the tracking
            tracker.stopTracking()

        autoKey.set(autoKeyWasOn)

        # let Natron process its events: with a Motion Type, it solves the
        # transform after the tracking
        app.waitForRenders()

        # return the tracks that were tracked up to the last frame
        return [t for t in tracks
                if t.getParam("centerPoint").getKeyIndex(last, 0) >= 0
                and not hasFailed(t, first, last)]

    trackerNode = app.Tracker1
    tracks = trackerNode.getTrackerContext().getAllTracks()
    good = trackRange(trackerNode, tracks, 1, 10)
    print("tracked:", [t.getScriptName() for t in good])
    print("failed:", [t.getScriptName() for t in tracks if t not in good])

Notes:

- The *enabled* keyframes set by a failed track stay after the tracking: the
  track is disabled from the frame where it failed on (until its next keyframe),
  so it is not used by the transform computed by the Tracker node at those
  frames. A later ``startTracking`` with *Animate Enabled* on sets a *True*
  keyframe at its start frame.
- The tracking parameters of the Tracker node apply to all tracks. Set them before
  calling ``startTracking``:

  - ``trackRed``, ``trackGreen``, ``trackBlue``: the channels used for tracking.
  - ``maxError`` (*Max. Error*): the largest error (1 minus the normalized
    cross-correlation between the pattern and the tracked patch) for which the
    tracking of a frame is a success.
  - ``maxIterations`` (*Maximum Iterations*): the maximum number of iterations of
    the minimization at each frame before the tracker gives up.
  - ``bruteForcePretTrack`` (*Use Brute-Force Pre-track*): search the translation
    by brute force before refining it.
  - ``normalizeIntensities`` (*Normalize Intensities*): normalize the patches by
    their mean before comparing them (slower).
  - ``preBlurSigma`` (*Pre-blur Sigma*): the size in pixels of the blur applied to
    the image before tracking.
- Keyframes that are already set on ``centerPoint`` before the start frame are used
  to predict the motion of the track.
- :func:`stopTracking()<NatronEngine.Tracker.stopTracking>` stops the tracking.
- When the Tracker node's *Motion Type* is not *None*, the transform (or CornerPin)
  parameters are solved after the tracking, on the main thread, when Natron
  processes its events. A script that waits with ``time.sleep()`` does not let it
  run: once the tracking is finished, call ``app.waitForRenders()``, which processes
  the events, before reading these parameters, or solve them with
  ``trackerNode.getParam("computeTransform").trigger()`` (the *Compute* button), which
  sets them before it returns in ``NatronRenderer``.
- The ``time.sleep()`` wait of ``trackRange`` is for scripts run by
  ``NatronRenderer``. In the Natron interface (the Script Editor, a callback or a
  menu command), the script runs in the main thread, and the interface does not
  respond while it waits: there, call ``startTracking`` alone, and read the result
  in a second script once the tracking is finished.
- To track backward, pass ``forward=False`` and an *end* frame lower than
  *start*: ``tracker.startTracking(tracks, last, first - 1, False)`` tracks
  from *last* down to *first*.

.. warning::

   Up to Natron 2.5, ``startTracking`` with
   ``forward=False`` does not track anything. To track backward with these versions, use the
   *Track Backward* button of the Tracker node.
