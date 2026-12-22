.. _maintainers-guide:

Maintainer Guide
================

This guide is for **developers who want to contribute to Natron's own source
code** — fixing bugs, adding features, porting to new platforms or toolkits,
and maintaining the code base over time.

It is different from the :ref:`developers-guide`, which explains how to *use*
Natron through Python scripting and how to write plug-ins. If you want to write
a PyPlug, an OpenFX plug-in, or automate Natron with Python, read the
Developers Guide instead. If you want to understand and change the C++ code that
*is* Natron, you are in the right place.

The guide assumes you are comfortable with modern C++, have a working knowledge
of `Qt <https://www.qt.io/>`_, and understand the basics of image processing and
OpenGL. You do **not** need prior knowledge of the OpenFX standard — it is
introduced where needed.

.. rubric:: Your first week

A reading path for a new maintainer, from the big picture to one concrete
change:

1. :ref:`maint-overview` (the layers and the runtime objects), then the
   :ref:`maint-codebase-map`.
2. :ref:`maint-design`: the idioms every file uses.
3. :ref:`maint-rendering`, ending with the :ref:`worked example
   <maint-renderroi-example>` of one ``renderRoI`` call.
4. :ref:`maint-knobs`: how a parameter stores, animates and links its values.
5. :ref:`Build Natron <maint-building>` and run one test of the knob links:
   ``Tests --gtest_filter='KnobSlave*'`` (see :ref:`maint-tests`).

The :ref:`maint-glossary` defines the engine terms (RoD, RoI, render clone,
knobs age, request pass…) that these chapters use.

.. toctree::
    :maxdepth: 2
    :caption: Start here

    overview
    codebase-map
    building
    glossary

.. toctree::
    :maxdepth: 2
    :caption: Architecture

    engine
    lifecycle
    gui
    rendering
    threading
    openfx-host
    python-bindings
    subsystems

.. toctree::
    :maxdepth: 2
    :caption: Working on the code

    design-techniques
    contributing
    writing-documentation
    guidelines

.. toctree::
    :maxdepth: 2
    :caption: Build and release

    github-builds
    build-macos
    sdk-source-mirror
    qt6-migration

.. toctree::
    :maxdepth: 2
    :caption: Audits and snapshots

    ofx-host-conformance
    todo
    planned-features
    gpu-plugins
    issue-triage

.. toctree::
    :maxdepth: 2
    :caption: Potential evolutions

    evolutions
