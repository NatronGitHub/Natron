.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf
   
macOS
=====

This chapter explains how to install, update and uninstall Natron on macOS.

Requirements
------------

Natron 2.6 needs macOS 14 (Sonoma) or later, on a Mac with Apple Silicon
(arm64) or an Intel processor (x86-64). Download the DMG for your Mac: the
file name contains ``arm64`` for Apple Silicon and ``x86_64`` for Intel (the
Apple menu → About This Mac shows which one you have). Every Mac that runs
macOS 14 has a GPU with the OpenGL features Natron needs. See
:ref:`system-requirements`.

Download
--------

Go to https://natrongithub.github.io/#download and download Natron 2.6 or
later, the DMG for your Mac (see `Requirements`_).

.. image:: _images/mac_install_01.png
   :width: 40%

Install
-------

Double-click the DMG file and drag Natron to the Applications folder, or to
any other folder.

.. image:: _images/mac_install_02.png
   :width: 40%

Natron opens Natron project files (``.ntp``) when you double-click them. If
you keep several copies of Natron, choose the one that opens them: select a
``.ntp`` file in the Finder, choose File → Get Info, select Natron under
*Open with*, and click *Change All…*.

Run
---

The Natron application is not notarized by Apple, so the first time you open
it, macOS says that it cannot check Natron for malicious software and refuses
to open it. To allow Natron to run:

#. Try to open Natron once, and close the warning.
#. Open System Settings → Privacy & Security. Near the bottom of the page, a
   message says that Natron was blocked. Click "Open Anyway", and confirm with
   your password.

macOS remembers this choice, so you only need to do it once for each
installed copy of Natron.

Alternatively, remove the quarantine attribute that macOS adds to downloaded
files, from the Terminal:

.. code-block:: bash

   xattr -dr com.apple.quarantine /Applications/Natron.app

Your files
----------

Natron keeps your files outside ``Natron.app``, and all the copies of Natron
that you run share them:

* the settings, in ``~/Library/Preferences/com.inria.Natron.plist``, and the
  list of recent projects, in ``~/Library/Preferences/fr.inria.Natron.plist``;
* the disk cache, in ``~/Library/Caches/INRIA/Natron``, unless you chose
  another folder in Natron → Preferences → Caching;
* its data, in ``~/Library/Application Support/INRIA/Natron``: the
  auto-saved projects, in its ``Autosaves`` folder;
* your Python scripts and PyPlugs, in ``~/.Natron`` (see :ref:`natronPath`).

The Finder hides the ``Library`` folder of your home folder and the folders
whose name starts with a dot: open them with Go → Go to Folder…, or from
the Terminal. macOS keeps the settings in memory, so delete them from the
Terminal, with Natron closed:

.. code-block:: bash

   defaults delete com.inria.Natron
   defaults delete fr.inria.Natron

Update
------

To update Natron, quit it, download the DMG of the new version and drag
Natron to the Applications folder again: the Finder asks whether to replace
the Natron that is there. To keep the old version too, for example to open
old projects, rename it first (for example to ``Natron 2.5``), or put the new
version in another folder. The new version is a new download: allow it to run
once, as explained in `Run`_. It uses the settings of the old one.

Keep the OpenFX plug-ins that you add yourself outside ``Natron.app``, so
that they stay when you update: put them in ``/Library/OFX/Plugins``, or add
their folder in Natron → Preferences → Plug-ins → *OpenFX plug-ins search
path*.

Uninstall
---------

Quit Natron and move ``Natron.app`` to the Trash. This doesn't remove your
files (see `Your files`_): delete them too if you don't need them any more.
