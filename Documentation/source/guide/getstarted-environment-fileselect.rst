.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf
   
Using the file browser
======================

The file browser opens when you click the folder button of a file parameter,
for example the *File* parameter of a Read or Write node, and for **File >
Open Project...** and **File > Save Project As..**.

Opening and saving projects
---------------------------

*Open Project...* shows the three kinds of project files: ``.ntp`` files
(binary or text) and ``.py`` projects saved as Python scripts. *Save Project
As..* has a *File format* menu: *Binary*, *Text (XML)* or *Python
script*. It starts with the format of the project, or, for a new
project, with the one set by the *Save projects as binary by default*
preference. The extension of the chosen format (``.ntp`` or ``.py``) is added
to the file name. See :doc:`compositing-projects-saving` for the formats.

Typing a file name
------------------

- A file name typed without a folder goes in the folder shown by the dialog.
- Typing the name of a subfolder, then :kbd:`Return`, opens that subfolder. A
  folder typed with a project path, such as ``[Project]/plates``, also works.
- In a save dialog, the extension selected in the dialog is added, unless the
  name already ends with it: ``comp.v003`` gives ``comp.v003.ntp``.
- A dialog that has no folder to remember yet (for example the first time
  after installing Natron) opens in your home folder.

Relative paths
--------------

A path can be relative to a *project path*, so that you can move a project
and its files, or open it on another computer with a different folder layout,
without breaking the paths.

Paths relative to the project file
::::::::::::::::::::::::::::::::::

1. Save the project in a folder that also contains your images, or a parent
   folder of them. Natron then sets the ``[Project]`` project path to the
   folder of the project file.
2. In the file browser of a Read or Write node, choose ``Project`` in the
   *Relative to:* menu.

.. image:: _images/File_Browser-Project_Path.gif

Your own project paths
::::::::::::::::::::::

First create a project path:

.. image:: _images/Project_Settings-Project_Path.jpg

1. Open the project settings (:kbd:`S`).
2. Under *Project Paths*, click *Add...* and choose a folder.
3. Click the name of the new path to rename it.

Then use it in the file browser:

.. image:: _images/File_Browser-Relative_Paths.jpg

1. Open the file browser from the Read or Write node.
2. Go to your file.
3. Choose the name of your project path in the *Relative to:* menu.

The path is now relative. If you move the files, select the project path in
the project settings, click *Edit...* and choose the new folder.

A path chosen without a project path, but in the folder of the project file or
of one of your project paths, is saved through it too (through the project
path of the longest folder that contains it), and shows that way once the
project is opened again. Before the match, ``.`` is removed from the path, and
on Windows ``\`` becomes ``/``. A path with ``..`` is saved as it is written,
and no path is saved through a project path, or the folder of a project, that
is written with ``..``: on macOS and Linux, after a symbolic link to a folder,
``..`` is the parent of the folder the link points to, which the system finds.
A path in such a folder as written stays as written, even through a symbolic
link (a link to a version folder, such as ``[Project]/latest/a.exr``, or to a
folder outside the project). A path that is not in the folder as written, but
is in it once the symbolic links of both are followed (the folder of the
project reached through a link, and a path chosen through the folder the link
points to, or the other way round), is saved through the project path too,
written after the folder as it was chosen. **Make absolute** keeps the
symbolic links of the path as written, so **Make relative to project** gives
it back. On Windows, symbolic links to folders (``mklink /D``) are followed,
but junctions (``mklink /J``) are not: a path through a junction is saved
through a project path only as written. A path written with another letter
case than the folder stays a full path on Linux and Windows; on macOS, whose
disks ignore letter case by default, it is saved through the project path when
the folder exists.

Favorites
---------

Favorites give quick access to the folders you use often.

.. image:: _images/File_Browser-Favorites.jpg

Click ``+`` to add the current folder to the favorites, and ``-`` to remove
the selected favorite.

.. tip::
   Keep your layout files (``.nl``) in one folder and add it to the favorites.

Image sequences
---------------

In Natron, a clip can be a sequence of numbered image files instead of a
single video file::

   image.0001.jpg
   image.0002.jpg
   image.0003.jpg
   ...

.. tip::
   Natron works better with image sequences than with video files (QuickTime,
   MP4, ...): reading them is faster and more reliable, and you can render
   again only part of a sequence. See
   :doc:`tutorials-imagesequence`.

.. warning::
   All the images of a sequence should have the same size.

The file browser groups the numbered files and shows them as a single
sequence, for example ``image.####.jpg 1-3``. To see and pick the individual
files, switch the menu next to the file name from *Sequence:* to *File:*.

In the file name, the number of ``#`` characters, or the ``%04d`` notation,
tells Natron how many digits the frame number has (the *padding*).
``image.####.jpg`` and ``image.%04d.jpg`` both mean four digits, as in
``image.0001.jpg``.

.. tip::
   Put the frame number between two dots, as in ``image.0001.jpg``.

Slash and backslash
-------------------

Linux and macOS separate folders with ``/`` (slash), and Windows with ``\``
(backslash). Natron accepts both in the file browser.
