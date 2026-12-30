.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Windows
=======

This chapter explains how to install, update and uninstall Natron on Windows.

Requirements
------------

Natron needs Windows 10 or later, 64-bit, on an
:ref:`x86-64 processor with SSE4.2 <check-processor>` (most processors since
2009–2011), or Windows 11 on an ARM64 processor (a preview, see below), and a
graphics card with OpenGL 2.0. See :ref:`system-requirements` for the details.

Download
--------

Go to https://natrongithub.github.io/#download and download the latest version
for Windows. There are two downloads; choose one:

- **Installer (Setup.exe):** ``Natron-<version>-Windows-x86_64-Setup.exe``.
  It installs Natron, adds it to the Start menu, makes it open Natron project
  files (``.ntp``), and can uninstall it. Choose this one if you are not sure.
- **Portable zip:** ``Natron-<version>-Windows-x86_64.zip``. You unzip it and
  run Natron where it is, without installing anything: to try a new version
  next to the installed one, or on a computer where you can't install
  software.

The ARM64 files (``Natron-<version>-Windows-arm64-Setup.exe`` and
``Natron-<version>-Windows-arm64.zip``), for Windows 11 on Arm, are a preview.

Windows may show a *Windows protected your PC* warning the first time you start
``Setup.exe`` or Natron, because the Natron programs are not signed. Click
*More info*, then *Run anyway*.

Natron and its plug-ins are licensed under the GNU GPL version 2 or later.
Help → About lists the licenses of all the components included in Natron.

Installer (Setup.exe)
---------------------

Install
~~~~~~~

Double-click the downloaded ``Setup.exe``. The installer asks a few questions:

#. **For all users or only for you.** Installing for all users needs
   administrator rights, and Natron goes to ``C:\Program Files\Natron``.
   Installing only for you puts Natron in your user folder
   (``%LOCALAPPDATA%\Programs\Natron``).
#. **The license.**
#. **The installation folder.** Keep the default.
#. **The components.** Natron and the OpenFX IO and Misc plug-ins are always
   installed. The PyPlugs, the OpenColorIO configurations, and the CImg,
   Shadertoy, Arena and G'MIC plug-ins are selected by default. Keep
   *OpenColorIO Configs* selected: Natron's default color management
   configuration is in it. Leave *OpenGL Software Renderer (FOR LEGACY
   HARDWARE ONLY)* unselected, unless your graphics driver doesn't work with
   Natron (see `Software OpenGL`_).
#. **The Start menu folder,** and whether to add a desktop icon.

The installer also makes Natron open Natron project files (``.ntp``), with
Natron's project icon. At the end, it can start Natron. Later, start Natron
from the Start menu, or from the desktop icon. You can delete ``Setup.exe``
once Natron is installed.

Update
~~~~~~

To update Natron, run ``Setup.exe`` of the new version in the same way. If
Natron is already installed, the installer doesn't ask for a folder: it
installs into the folder of the current installation and replaces Natron's
files. It remembers one folder for "all users" and one for "only for you": if
you choose the other mode, you get a second installation. The new version
uses the settings of the old one.

Natron 2.5 and older used another installer, which put each version in its own
folder (for example ``C:\Program Files\INRIA\Natron-2.5.0``). These versions
stay installed next to Natron 2.6. When ``Setup.exe`` finds one, it lists it
on an *Older versions of Natron* page (only on the first installation, not on
updates). It never installs Natron 2.6 into the folder of an older version:
if you choose one of these folders, it asks you to choose another one.

To remove an older version, open *Settings → Apps → Installed apps* (*Apps &
features* on Windows 10), select the Natron published by INRIA, and select
*Uninstall*. Until you remove it, double-clicking a ``.ntp`` file may still
open the older version. To open ``.ntp`` files with Natron 2.6, right-click
one, select *Open with → Choose another app*, select Natron, then select
*Always*.

Uninstall
~~~~~~~~~

To uninstall Natron, open *Settings → Apps → Installed apps* (*Apps &
features* on Windows 10), select Natron, and select *Uninstall*. You can also
use the *Uninstall Natron* shortcut in the Natron folder of the Start menu.
Then delete the Natron folder, if it is still there.

Portable zip
------------

Run
~~~

#. Extract the ZIP file: right-click it in File Explorer and select *Extract
   All…*. This creates one folder, named after the ZIP file
   (``Natron-<version>-Windows-x86_64``): that folder is Natron. Always
   extract the ZIP file first: Natron doesn't run from inside it.

   If *Extract All* reports that a path is too long, extract to a short
   folder instead, such as ``C:\Natron`` (choose it in the *Extract All*
   dialog): Windows limits paths to 260 characters.
#. Move that folder where you want to keep Natron, for example to
   ``C:\Users\<username>\Natron``.
#. Start Natron: double-click ``bin\Natron.exe`` in that folder.

Everything Natron needs is in its folder: its plug-ins, Python, the PyPlugs and
the OpenColorIO configurations. Nothing is written to the registry or to
``PATH`` when you unzip it, so you can keep several versions side by side,
each in its own folder, next to an installed Natron.

What the installer does that the zip doesn't
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Unzipping Natron adds no Start menu entry, no desktop icon and no uninstall
entry, and double-clicking a Natron project file (``.ntp``) doesn't start this
copy of Natron. Project files also keep the generic file icon, even after you
make them open with it, and you can't leave out a set of plug-ins (all the
bundled OpenFX plug-ins, PyPlugs and OpenColorIO configurations are always
there). To set up the rest by hand:

- **Start menu or taskbar:** right-click ``bin\Natron.exe``, then select *Pin
  to Start* or *Pin to taskbar* (on Windows 11, first *Show more options*).
- **Desktop icon:** right-click ``bin\Natron.exe``, select *Send to → Desktop
  (create shortcut)* (on Windows 11, first *Show more options*).
- **Open ``.ntp`` files with this Natron:** right-click a ``.ntp`` file, select
  *Open with → Choose another app*, then *Choose an app on your PC* (or *More
  apps → Look for another app on this PC*), select ``bin\Natron.exe``, and
  select *Always*.

If you move the Natron folder, or replace it with a new version in another
folder, do these again.

Update and remove
~~~~~~~~~~~~~~~~~

To update, extract the ZIP file of the new version, and either keep it next to
the old one or delete the old Natron folder and put the new one in its place
(quit Natron first). Don't extract a new version over an old one: files of the
old version would stay behind. The new version uses the settings of the old
one.

To remove it, quit Natron and delete its folder, then remove any shortcut you
made to it.

Your files
----------

Natron keeps your files outside its installation folder, and all the copies of
Natron that you run, installed or unzipped, share them:

* the settings, in the registry key ``HKEY_CURRENT_USER\Software\INRIA\Natron``;
* the disk cache, in ``%LOCALAPPDATA%\INRIA\Natron\cache``, unless you chose
  another folder in Edit → Preferences → Caching;
* the auto-saved projects, in ``%LOCALAPPDATA%\INRIA\Natron\Autosaves``;
* your Python scripts and PyPlugs, in ``C:\Users\<username>\.Natron`` (see
  :ref:`natronPath`).

Uninstalling Natron or deleting its folder doesn't remove them: delete them
too if you don't need them any more.

Keep the OpenFX plug-ins that you add yourself outside the Natron folder: put
them in ``C:\Program Files\Common Files\OFX\Plugins``, or add their folder in
Edit → Preferences → Plug-ins → *OpenFX plug-ins search path*.

.. _windows-software-opengl:

Software OpenGL
---------------

Natron comes with a software OpenGL renderer, in ``bin\mesa\``, for computers
whose graphics driver doesn't provide the OpenGL features that Natron needs. It
runs on the CPU (Mesa's llvmpipe) and is much slower than a graphics card.

As it starts, Natron checks the system's OpenGL, in a separate process, and
uses the software renderer when the system's can't run the viewer: when it has
no graphics driver (in a virtual machine, on a remote desktop, or with
Windows' basic display driver), an OpenGL older than 2.0 or without the
extensions that the viewer needs, or a driver that crashes. Otherwise it uses
the graphics card. The check takes a moment at each start. If it doesn't end
within 10 seconds, or if another program injects its own OpenGL into it (an
overlay or a capture tool), Natron keeps the system's OpenGL: set
``NATRON_OPENGL=software`` (below) if that one doesn't work. The *About*
window (in its libraries tab) and the console window, if you enabled it, say
which OpenGL Natron chose and why.

The software renderer is always used when its DLLs are in ``bin\``, whatever
``NATRON_OPENGL`` says:

- If you installed Natron: run ``Setup.exe`` again and select the *OpenGL
  Software Renderer (FOR LEGACY HARDWARE ONLY)* component. To use the graphics
  card again, run it again without that component.
- With the portable zip: copy the DLLs of ``bin\mesa\``, ``opengl32.dll``
  and ``libgallium_wgl.dll``, to ``bin\`` in the Natron folder. To use the
  graphics card again, delete them from ``bin\``.

Otherwise, to choose yourself, set the environment variable ``NATRON_OPENGL``
before starting Natron:

- ``NATRON_OPENGL=software``: the software renderer;
- ``NATRON_OPENGL=system``: the system's OpenGL, without the check.

``Natron.exe -b`` (background renders) doesn't run the check: it uses the
DLLs in ``bin\``, else what ``NATRON_OPENGL`` says, else the system's OpenGL.
``NatronRenderer.exe`` uses the software renderer for its OpenGL renders only
when its DLLs are in ``bin\``. Both render on the CPU when the OpenGL that
they use is not good enough.
