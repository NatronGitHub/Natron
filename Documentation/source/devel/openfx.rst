.. _devel-openfx:

Writing OpenFX plug-ins
=======================

Most Natron nodes are `OpenFX <https://openeffects.org>`_ (OFX) plug-ins: C or
C++ shared libraries that implement the OpenFX image-effect API. Natron is an
OpenFX *host*, like Nuke, DaVinci Resolve or Vegas, so a plug-in written for
OpenFX can run in Natron, and the plug-ins bundled with Natron (openfx-io,
openfx-misc, openfx-arena, openfx-gmic) can run in other hosts.

This part of the Developers Guide is for plug-in authors. It includes the
OpenFX Programming Guide and the OpenFX Reference from
`NatronGitHub/openfx <https://github.com/NatronGitHub/openfx>`_ (the
``libs/OpenFX`` submodule of Natron, at commit |openfx_commit| for this build).
That repository follows the OpenFX standard and adds the headers of the
extensions that Natron and other hosts implement.
How Natron implements the host side is described in the Maintainers Guide
(:ref:`maint-openfx`).

Natron and OpenFX
-----------------

OpenFX version
    Natron implements OpenFX 1.5, and declares it in ``kOfxPropAPIVersion``
    (its own version is in ``kOfxPropVersion``). The reference below describes
    OpenFX 1.5.1. Natron supports the 1.5 Draw suite, Bytes parameters and
    string choice parameters (which animate, with steps, if the plug-in sets
    ``kOfxParamPropAnimates``), and OpenGL, OpenCL, Metal and CUDA rendering
    (OpenCL buffers and images, and the OpenCL program suite; Metal buffers
    and textures, on macOS; CUDA with streams, on Linux and Windows) when a
    device can render. It doesn't support OpenFX color management. Check the
    host properties before using them, and keep a fallback. The Maintainers
    Guide's :ref:`ofx-host-conformance` chapter is the reference for what
    Natron supports.

Where Natron looks for plug-ins
    An OpenFX plug-in is a ``.ofx.bundle`` directory. Natron looks for them,
    in this order, in:

    #. the directories of the ``OFX_PLUGIN_PATH`` environment variable (see
       :doc:`/_environment`; the preferences can't change it);
    #. the standard OpenFX location: ``/usr/OFX/Plugins`` on Linux,
       ``/Library/OFX/Plugins`` on macOS, ``%CommonProgramFiles%\OFX\Plugins``
       (usually ``C:\Program Files\Common Files\OFX\Plugins``) on Windows;
    #. the host-specific locations, in the same parent directory:
       ``OFX/Natron``, then ``OFX/Nuke`` (most Nuke plug-ins work in Natron),
       e.g. ``/usr/OFX/Natron`` and ``/usr/OFX/Nuke`` on Linux;
    #. the directories of the **OpenFX plug-ins search path** preference;
    #. the plug-ins bundled with Natron (``Plugins/OFX/Natron`` in the
       installation), which come first instead if **Prefer bundled plug-ins
       over system-wide plug-ins** is checked.

    The standard and host-specific locations are used only if **Enable
    default OpenFX plugins location** is checked, and the bundled plug-ins only
    if **Use bundled plug-ins** is checked (**Plug-ins** tab of the
    :doc:`/_prefs`, which also lets you disable individual plug-ins). When the
    same plug-in identifier is found several times, the highest version wins;
    for equal versions, the first one found in this order.

Rebuilding a plug-in
    Restart Natron after rebuilding. The plug-in cache is keyed on the
    binary's time and size, so a rebuilt plug-in is described again; clear
    it (**Cache > Clear Plug-ins Load Cache**) only if a change isn't picked
    up.

Detecting Natron
    Natron sets ``kNatronOfxHostIsNatron`` to 1 on its host descriptor: test
    this property, not the host name. The host name (``kOfxPropName``) can be
    changed by the user (**Appear to plug-ins as** in the preferences), and
    Natron reports another host's name to some plug-ins known to accept only
    that host.

Default interpolation of keyframes
    A plug-in may set ``kOfxParamInterpType`` (``ConstantStep``, ``Linear``
    or ``Smooth``) on an integer or double parameter descriptor, of any
    dimension, or on a colour parameter descriptor (an extension of the
    ``NatronGitHub/openfx`` headers: OpenFX describes the property for 1D
    integer and double parameters). The keyframes that the plug-in, the user
    or Python add to that parameter then get this interpolation, in every
    dimension. Each keyframe keeps its own interpolation, which the user can
    still change in the Curve Editor and the Dope Sheet, and a new value at
    the time of a keyframe keeps it. Without the property, or with another
    value, the keyframes get Natron's default: Smooth, and Constant on an
    integer parameter; the parameter instance's ``kOfxParamInterpType`` then
    says which (``Smooth`` or ``ConstantStep``). The property is newer than
    OpenFX 1.5.1, so a host may not know it: set it with ``propSetString``
    and ignore a ``kOfxStatErrUnknown`` status (the Support library's
    ``setInterpType()`` returns false then). Python scripts read and change
    it with ``getDefaultInterpolation()`` and ``setDefaultInterpolation()``
    (``IntParam``, ``DoubleParam``, ``ColorParam``).

Change reasons
    Natron reports every change that the plug-in doesn't make itself with
    ``kOfxChangeUserEdited`` in ``kOfxActionInstanceChanged``: edits in the
    GUI, undo and redo, **Restore Defaults**, the values that Python sets
    (``setValue()``, ``resetToDefault()``) outside the creation of a PyPlug,
    an exported group or a toolset (below), the refresh of a linked
    parameter, and the keyframes that Natron deletes. OpenFX counts
    "undo/redos, resets and loading values from files or presets" as user
    edits. A script sets its values one at a time, in the order in which the
    plug-in defined its parameters, each as a user edit. A plug-in that
    changes other parameters when the user edits one (a gang, for example)
    then changes them on a reset or a reload too, and an exported group or a
    PyPlug can come back with other values than those it saved: keep such a
    coupling off by default, as openfx-misc's Exposure does with its **Gang**
    option. The values of a saved project are set before
    ``kOfxActionCreateInstance`` and get no InstanceChanged. The nodes that
    the script of a PyPlug or a toolset creates get the script's values
    after their ``kOfxActionCreateInstance``, and when a project loads, the
    nodes inside a PyPlug get the values saved in the project after it too.
    For most plug-ins, neither comes with an InstanceChanged: don't derive
    state from the parameter values in CreateInstance only. The decoder of a
    Read node and the encoder of a Write node are told of these values, as
    they are when a node preset is loaded, or undone or redone, once the
    script of the outermost PyPlug or toolset has finished, also within a
    Python project's script or a script that Natron runs (or once the node's
    saved values are loaded). A new file name, then a new decoder choice,
    come first, each as the user's edit of it: the decoder is never
    recreated while the file and the decoder choice stay the same, and a
    change of them may replace it, as a hand edit of the file does. The
    values that the plug-in resets for the new file are then given back (but
    not the hidden and disabled states that it sets for the file), and the
    decoder gets one ``kOfxActionBeginInstanceChanged`` and
    ``kOfxActionEndInstanceChanged`` bracket, with a
    ``kOfxActionInstanceChanged`` of reason ``kOfxChangeUserEdited`` for
    each other parameter whose value changed (for a script, in the order in
    which it set them, not those that the plug-in set itself; for a preset
    or a project, in the order of the parameters). Handle the values there
    as you handle a user's edit. A preset whose decoder choice is the
    default one tells the decoder of its file on each load, as before, and a
    preset with another file tells it once more, before the bracket. The
    Python ``onParamChanged`` callback of the Read or Write node runs for
    these values too, with ``userEdited`` set to ``True``, also when the
    script set them.

Natron extensions
    ``ofxNatron.h`` defines Natron's extensions to OpenFX: multi-plane images
    and channel selectors, transform and distortion concatenation, host
    masking and mixing, in-viewer parameters and toolbars, dynamic choice
    menus, Markdown descriptions, and others. As for every extension, check
    that the host supports it (through the host property that the header
    documents) and keep a fallback for other hosts. The
    :doc:`openfx/Reference/ofxForkExtensions` page of the reference lists
    these extensions and those of the other hosts; the header itself
    documents each property.

View parameters (Nuke extension)
    Natron supports the two parameter types of ``nuke/fnOfxExtensions.h`` that
    the host draws: ``kFnOfxParamTypeViewChooser``, a 1D int parameter whose
    value is a view, and ``kFnOfxParamTypeViewPair``, a 2D int parameter whose
    values are two views. Natron shows a view chooser as a menu of the
    project's views, and a view pair as two such menus. The plug-in reads and
    sets the view index with the int calls of the parameter suite
    (``paramGetValue(param, &view)``, ``paramGetValue(param, &view1,
    &view2)``); the value is saved, animated and driven by expressions like a
    choice parameter's. The menus follow the views of the project (**Views**
    tab of the project settings, see :doc:`/guide/compositing-stereo`): a
    chosen view keeps its index when it is renamed and gets its new index
    when other views are added, removed or moved; a chosen view that is
    removed is replaced by the main view (index 0), with a warning in the log.
    The keyframes of an animated parameter follow their views in the same
    way, each keyframe its own view, and undoing the change of the views
    gives them their views back, also the keyframes of a view that was
    removed. A parameter driven by an expression or linked to another one
    keeps its indices when the views change: an expression computes an index,
    not a view. An index that is not a view of the
    project, e.g. a default of 1 in a single-view project, is kept (Python's
    ``getValue()`` returns it), and the plug-in reads it, and the menu shows
    it, as the main view. A project saves the name and the index of the
    chosen view, and loads them back as it loads an ordinary menu: the view
    of that name, wherever it is in the project's views (e.g. a node pasted
    into a project whose views are in another order), else the saved index;
    a project saved before the names were saved gets the saved index,
    except for a view parameter exposed on a group in an ``.ntp`` project,
    which finds the views that it was saved with by name. The plug-in still
    reads the view index. Hosts that don't support these types refuse them
    with ``kOfxStatErrUnknown``, and Natron 2.5 and older crash on a
    parameter type they don't know: define an int parameter (int 2D for a
    view pair) of the same name instead, whose value is the view index. A project saved
    with that int parameter, or with a choice parameter of the same name whose
    option index is the view index (as in Natron 2.5), loads its value as the
    view index. The C++ support library's
    ``OFX::ParamSetDescriptor::defineViewChooserParam()`` and
    ``defineViewPairParam()`` return ``NULL`` on such hosts (without calling
    ``paramDefine`` on Natron 2.5), so that the plug-in can define its
    fallback.

Examples
    The plug-ins of `openfx-misc <https://github.com/NatronGitHub/openfx-misc>`_
    are complete, maintained examples. They use the C++ support library of
    ``libs/OpenFX/Support`` and the helpers of
    `openfx-supportext <https://github.com/NatronGitHub/openfx-supportext>`_.

The OpenFX documentation
------------------------

.. toctree::
    :maxdepth: 1

    openfx/Guide/index
    openfx/Reference/index
    openfx/ReleaseNotes/index
