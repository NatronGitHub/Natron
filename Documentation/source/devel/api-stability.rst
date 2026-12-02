.. _apiStability:

API stability and versions
==========================

What is public
--------------

The Python API of Natron is what this reference documents in the
:ref:`NatronEngine<NatronEngine>` and :ref:`NatronGui<NatronGui>` modules: their classes, functions
and arguments, the variables that Natron declares for your scripts (``app1``, the nodes and their
parameters, see :ref:`autovar`), the callbacks and their signatures (see :ref:`callbacks`), and
the functions that a PyPlug defines (see :ref:`pyplugWriting-file`). Natron keeps it backward
compatible: what an official release documents keeps working in the later versions, which add
functions and optional arguments. A change of behaviour is made only to fix a bug, and is
described in the reference, e.g. with the version that made it.

The rest is not part of the API, and may change in any version:

- the ``NatronGuiTest`` module, which only exists in Natron's test mode (:option:`--test`) and
  drives the user interface for the tests of Natron (see :ref:`guiTesting`);
- what the reference doesn't document, such as the attributes that ``dir()`` lists on a Natron
  object but that have no entry here;
- the layout of the files that Natron writes (projects, exported PyPlugs, preferences): read and
  write them with the functions of the API, e.g.
  :func:`App.saveProjectAsPython()<NatronEngine.App.saveProjectAsPython>`;
- the bundled Python, PySide and qtpy, which follow their own versions (see :ref:`pythonEnvironment`).

The entries of the reference marked *Added in version 2.6* are new in Natron 2.6: a script
that uses them doesn't run in older versions.

Checking the version of Natron
------------------------------

A script that must also run in older versions of Natron can check the version, with
:func:`natron.getNatronVersionEncoded()<NatronEngine.PyCoreApplication.getNatronVersionEncoded>`
(10000 × major + 100 × minor + revision) or its parts
(:func:`getNatronVersionMajor()<NatronEngine.PyCoreApplication.getNatronVersionMajor>`,
:func:`getNatronVersionMinor()<NatronEngine.PyCoreApplication.getNatronVersionMinor>`,
:func:`getNatronVersionRevision()<NatronEngine.PyCoreApplication.getNatronVersionRevision>`), or
check that the function it needs exists, which also works in a development version::

    from NatronEngine import natron

    if natron.getNatronVersionEncoded() >= 20600:
        print("Natron", natron.getNatronVersionString(), "has undo groups")

    if hasattr(app, "undoGroup"):
        with app.undoGroup("Add a blur"):
            app.createNode("net.sf.cimg.CImgBlur")
    else:
        app.createNode("net.sf.cimg.CImgBlur")

:func:`getNatronDevelopmentStatus()<NatronEngine.PyCoreApplication.getNatronDevelopmentStatus>`
tells a release (``Release``) from an alpha, beta, release candidate or snapshot build, or from a
build made without a release configuration (``Devel``), e.g. from the sources. To print the
versions of Python and Qt as well, see :ref:`debuggingPython-versions`.
