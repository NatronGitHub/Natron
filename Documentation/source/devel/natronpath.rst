.. _natronPath:

Natron plug-in paths
=====================

When looking for startup scripts (:ref:`init.py and initGui.py<startupScripts>`) and
PyPlugs (Python group plug-ins and toolsets), Natron looks into the following search paths, in this order:

1. The bundled PyPlugs, in ``Plugins/PyPlugs`` next to the ``bin`` directory of your Natron installation
   (``Natron.app/Contents/Plugins/PyPlugs`` on macOS), but only if both "Use bundled plug-ins" and
   "Prefer bundled plug-ins over system-wide plug-ins" are checked in the *Plug-ins* tab of the
   Preferences (both are checked by default).

2. The standard user location: the directory ``.Natron`` in your home directory. Natron creates it
   if it doesn't exist.

   Windows::

       C:\Users\<username>\.Natron

   macOS and Linux::

       ~/.Natron

3. The standard system location:

   Windows::

       C:\Program Files\Common Files\Natron\Plugins

   macOS::

       /Library/Application Support/Natron/Plugins

   Linux::

       /usr/share/Natron/Plugins

4. All the directories listed in the **NATRON_PLUGIN_PATH** environment variable. The directories
   are separated by ``;`` on Windows and by ``:`` on macOS and Linux, as in ``PATH``:

   Windows::

       C:\NatronPluginsA;D:\Studio\NatronPluginsB

   macOS and Linux::

       /home/<username>/NatronPluginsA:/studio/NatronPluginsB

5. The directories of the "PyPlugs search path" setting in the *Plug-ins* tab of the Preferences.

6. The bundled PyPlugs (see 1.), if "Use bundled plug-ins" is checked and
   "Prefer bundled plug-ins over system-wide plug-ins" is not.

7. The PyPlugs that ship with OpenFX plug-ins: the ``Contents/Resources/PyPlugs`` directory of each
   OpenFX plug-in bundle that Natron loaded (for example
   ``Misc.ofx.bundle/Contents/Resources/PyPlugs``, which has PIKColor, and
   ``CImg.ofx.bundle/Contents/Resources/PyPlugs``, which has EdgeBlur), in the order of the OpenFX
   plug-in search path. These come last, so that a copy of one of these PyPlugs in any of the
   directories above overrides it: for example an old ``PIKColor.py`` left in ``~/.Natron`` hides
   the one of openfx-misc. A directory that is already in the list above is not added again. Like
   the other search paths, these directories may have startup scripts (``init.py`` and
   ``initGui.py``), which run at every startup.

If "Use bundled plug-ins" is unchecked, Natron loads no bundled PyPlugs at all. It doesn't load its
bundled OpenFX plug-ins either (``Plugins/OFX/Natron``), so their PyPlugs, such as PIKColor and
EdgeBlur in openfx-misc's bundles, aren't loaded. The PyPlugs of the other OpenFX plug-in bundles
are loaded if their OpenFX plug-ins are.

A PyPlug whose file name was already loaded from an earlier directory is skipped, whatever its ID
and version (see below): Python imports only one module of each name. The error log (its window in
the GUI, the output of NatronRenderer) names the skipped file and the one that hides it; rename
one of the two to use both. Among PyPlugs with different file names, when two have the same ID and
version, the first one found wins. A PyPlug with a higher version is also loaded, and new nodes
use the highest version.

A project stores the path of the file of each PyPlug it uses, on the computer that saved it. When
a project is opened, Natron looks for the PyPlug's file by its file name, in this order: the file of
a PyPlug that this Natron loaded at startup; the saved path, if it is absolute and exists; a file of
the same name in these search paths, in the same order and recursively, the OpenFX plug-in bundles
included. So a project saved with another installation of Natron uses the PyPlugs of this one, and a project saved
when PIKColor was in Natron's ``Plugins/PyPlugs`` (it now ships in ``Misc.ofx.bundle``) finds it.
If a file is found and the *Load PyPlugs in projects from .py if possible* preference is checked,
Natron compares its version with the one saved in the project. When they are the same, the node is
created from the PyPlug of that ID that Natron loaded at startup, in that version (by the rules
above, it can come from another file). When they differ, a project saved by Natron 2.6 or later
keeps the saved version: the node is loaded from the content saved in the project, with the saved
PyPlug ID and version, so that the project renders as it did when it was saved, and is saved again
with that version. The same holds for a PyPlug node with a PyPlug inside it of another version than
the saved one. A project saved by an older version of Natron, which didn't save the whole content
of its PyPlug nodes, uses the version of the file found, as that version of Natron did; the project
is then marked modified, and saving it keeps that version. A file found that is another PyPlug, with
another ID than the saved one (for example one that hides the saved PyPlug, as above), is not used:
the saved PyPlug is not installed. When no file is found, the file can't be
imported, or the preference is unchecked, the node is loaded from the content saved in the project,
with the saved PyPlug ID and version (see :ref:`pyplugWriting-update`); the callbacks of a node loaded
this way are those of the installed version of the PyPlug, if one is installed. The GUI, NatronRenderer and
Python scripts load a project in the same way, and the Script Editor (the output of NatronRenderer)
lists the PyPlug nodes whose saved version is not the installed one, or that are not installed. The
GUI also shows these nodes in one *Plug-in versions and color spaces* window at the end of each
load that has any, together with the nodes whose plug-in has a newer major version installed and the
nodes whose OpenColorIO color space is not in their configuration. Each line names a node as **Find**
in the Node Graph finds it: its label, followed by the labels of the groups whose graph has it
(``Transform1 in Group1``), and its script name when it is not the same
(``Soft blur in Group1, script name Group1.Blur1``), or, for a node inside a PyPlug, the PyPlug
(``Blur1 in the PyPlug MyPlug1``), then its plug-in or PyPlug (label and ID), its version and the
installed one. The window is not modal, so it stays open while the nodes are found and replaced; its
text can be selected and copied (**Copy** copies all of it), and the Script Editor gets the same
text. With ``--no-dialogs``, the text is printed instead of the window. Its **Upgrade All Nodes**
button upgrades the nodes to the installed versions, as :func:`app.upgradeAllNodes()<NatronEngine.App.upgradeAllNodes>`
does, in one step that :menuselection:`Edit --> Undo` in the Node Graph undoes (see
:ref:`compositing-projects-plugin-versions`).

.. mermaid::
   :alt: The search order is: the bundled PyPlugs if "Use bundled plug-ins" and "Prefer
         bundled plug-ins" are both checked; ~/.Natron; the system location; the directories of
         NATRON_PLUGIN_PATH; the "PyPlugs search path" preference; the bundled PyPlugs
         if "Use bundled plug-ins" is checked but "Prefer bundled plug-ins" is not; and last the
         PyPlugs of the OpenFX plug-in bundles.
   :caption: Order of the PyPlug search paths. The bundled PyPlugs are searched first or after the
             preferences, depending on the preferences, or not at all; the PyPlugs of the OpenFX
             plug-in bundles always come last.

   flowchart LR
       b1["Bundled PyPlugs<br/>(if Use bundled and<br/>Prefer bundled)"] --> user["~/.Natron"]
       user --> sys["System location"]
       sys --> env["NATRON_PLUGIN_PATH<br/>(; on Windows, : elsewhere)"]
       env --> pref["Preferences:<br/>PyPlugs search path"]
       pref --> b2["Bundled PyPlugs<br/>(if Use bundled and<br/>not Prefer bundled)"]
       b2 --> ofx["OpenFX plug-in bundles:<br/>Contents/Resources/PyPlugs"]


Each of these directories is searched **recursively**: Natron also looks into all its sub-directories.
Every directory and sub-directory is also added to the Python path (``sys.path``), so that your
scripts can import the Python modules that are stored next to them. Because of this, a PyPlug is
imported by its file name alone: two PyPlugs with the same file name, in different directories,
can't both be loaded (see :ref:`pyplugWriting-pitfalls`, and :ref:`pyplugWriting-distribute` to
install PyPlugs).

A startup script can add a directory with
:func:`natron.appendToNatronPath(path)<NatronEngine.PyCoreApplication.appendToNatronPath>`.
This adds the directory to the PyPlug search paths for this session, after all the other search
paths: once the startup scripts have run, it is added to the Python path and its PyPlugs are loaded
(its own ``init.py`` is not run). The directory is not saved in the Preferences. The directories
that this function saved in Natron 2.5 and earlier stay in the "PyPlugs search path" preference:
remove them there if they are no longer needed.

OpenFX plug-ins have their own search paths, and they are set with the ``OFX_PLUGIN_PATH``
environment variable (see :doc:`../_environment`) and in the *Plug-ins* tab of the Preferences.
