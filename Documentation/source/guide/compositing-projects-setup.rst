.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf


.. _compositing-projects-setup:


Project setup
=============

To open the Project Settings, choose **Display > Show Project Settings...**, or
press :kbd:`S` with the mouse over the Node Graph.

.. image:: _images/project_setup_Settings.png
 :width: 600px

The settings are on the **Settings**, **Views**, **Layers**, **LUT**, **Info**
and **Python** tabs. This page covers the **Settings**, **LUT**, **Info** and
**Python** tabs. See :doc:`compositing-stereo` for the **Views** tab. The
project file format (binary, text or Python) is not a project setting: it is
chosen when the project is saved (see :doc:`compositing-projects-saving`).

Natron fills in some settings from the first media you read, with a Read node
or by dragging files onto the Node Graph:

- the **Project Format** is set to the format of the first image or video read,
  if **First image read set project format** is checked in
  **Preferences > Project Setup** (the default);
- the **Frame Range** is set to the range of the first sequence or video, and
  then grows to include the range of each new Read node, unless **Lock Range**
  is checked.

.. _project-paths:

Project Paths
~~~~~~~~~~~~~

**Project Paths** lists named folders that file paths can use between
brackets, for example ``[Project]/plates/shot010.####.exr``. Natron sets
``[Project]`` to the folder of the project file when the project is saved or
opened, and ``[OCIO]`` to the folder of the OpenColorIO configuration. Click
**Add...** to add your own path, and **Edit...** to change where it points;
a path can use another one, for example ``[Shots]`` set to
``[Project]/shots``. A relative file path is relative to ``[Project]``. When
the project is saved, a file path written as a full path in the folder of a
project path is saved through that project path, for example
``[Project]/plates/shot010.####.exr``, and shows that way once the project is
opened again; ``[OCIO]`` is not used for this, since it follows the
OpenColorIO configuration of each session. With these paths, a project and its
files can be moved to another folder or another computer without breaking the
file paths: see :doc:`getstarted-environment-fileselect`.

Project Format
~~~~~~~~~~~~~~

The project format is the default size of the viewers, of the generators (for
example Constant or CheckerBoard) and of the Write nodes. It should usually
match the resolution of your plates. Choose it from the **Project Format**
menu.

If the format you need is not in the menu:

1. Click **New Format...**.
2. Either choose a viewer and click **Copy from** to copy the format of the
   image it shows, or type the width and height in the **w** and **h** fields,
   and the **pixel aspect** ratio.
3. Type a **Name** for the format.
4. Click **OK**. The new format is selected, and is added to the
   **Project Format** menu.

In the screenshot above, taken with an older version of Natron, this menu is
labelled **Output Format**.

Auto Previews
~~~~~~~~~~~~~

When **Auto Previews** is checked, the preview images of the nodes in the Node
Graph are refreshed automatically when the graph changes. Uncheck it to make
Natron faster on heavy projects. Its default for new projects is set in
**Edit > Preferences > Project Setup**.

Frame Range and Frame Rate
~~~~~~~~~~~~~~~~~~~~~~~~~~

- **Frame Range** sets the first and last frames of the project. New viewers
  use this range, and it is the default range of the Write nodes. Check
  **Lock Range** to stop Read nodes from changing it. See
  :doc:`compositing-projects-framerange`.
- **Frame Rate** is the default frame rate, in frames per second, of the
  nodes that do not get one from their inputs (generators, for example).

GPU Rendering
~~~~~~~~~~~~~

**GPU Rendering** sets when plug-ins that support it may render on the GPU
(with Metal, CUDA, OpenCL or OpenGL):

- **Enabled**: when the plug-in supports it and the GPU resources are
  available.
- **Disabled**: never.
- **Disabled if background**: not when rendering from the command line with
  NatronRenderer, but enabled in the GUI.

A GPU API whose rendering is disabled in **Preferences > GPU Rendering**
(**OpenGL Rendering**, **OpenCL Rendering**, ...) is never used, whatever this
setting.

.. _project-natron25-alpha-to-color:

Natron 2.5 Alpha to Color
~~~~~~~~~~~~~~~~~~~~~~~~~

When a node gets an alpha-only image (a matte) where it needs color, for
example as the A input of a Merge, the background of a Roto, or the input of
a Write node that writes RGB, the image gets black red, green and blue
channels, with the matte in the alpha channel. Natron 2.5 and earlier copied
the matte into red, green and blue instead, which made it grey, and white
where it is opaque. A one-channel layer that is not an alpha, such as a
depth pass, goes to red, green, blue and alpha in every project (see
:ref:`channels-layer-conversion`).

The **Natron 2.5 Alpha to Color** project setting gives the conversion of
Natron 2.5, which copies any one-channel image or layer into red, green, blue
and alpha. It is turned on automatically when a project saved by Natron 2.5
or earlier opens, so that the project keeps its look, and the project saves
it while it is on. It is off in new projects. It applies to every node of the
project, including the nodes added to it, the nodes pasted into it from another
project and the nodes inside the PyPlugs that come with Natron. With it on, a
Merge, KeyMix or AddMix also gets an alpha-only A input as grey, and a Roto
that draws only the alpha, without a color input, outputs RGBA instead of an
alpha-only image, as in Natron 2.5. A Roto or RotoPaint that doesn't draw red,
over an alpha-only background, has the background's alpha in red (green and
blue are black), as in Natron 2.5; without the setting, the red, green and
blue that it doesn't draw are black there. Other nodes get their inputs with
the components that they ask for, as Natron 2.5 gave them.

The Project Settings panel shows it only in a project that opens with it on:
a project saved by Natron 2.5 or earlier, or saved by Natron 2.6 while it was
on. Uncheck it there to compare the renders with those of Natron 2.6, and
check it again to go back; it stays in the panel until the project is closed
or a new project starts. A project saved while it is off doesn't keep it, and
opens without it in the panel. It is not in the panel of a new project, even
when a script turns it on. The **Restore Defaults** button of the Project
Settings panel leaves it as it is.

To turn it on or off from a script, or in a project whose panel doesn't show
it, use its script name,
``natron25AlphaToColor``, in the **Script Editor**:

.. code-block:: python

    app1.getProjectParam("natron25AlphaToColor").set(True)   # False to turn it off
    print(app1.getProjectParam("natron25AlphaToColor").get())

LUT
~~~

Most nodes process 32-bit floating-point images. When an image is converted to
another bit depth inside the graph, for example for a node that can only
process 8-bit or 16-bit images, these LUTs give the colorspace of each bit
depth: the **8-Bit LUT** for 8-bit images (sRGB by default), the **16-Bit
LUT** for 16-bit images (Rec.709 by default), and the **32-Bit Floating Point
LUT** for floating-point images (Linear by default). These LUTs are not the
color management of the project, which is done by the Read, Write and OCIO
nodes (see :doc:`compositing-color-management`). Since Natron 2.6, the
**BT1886** choice really uses BT.1886 (it used to behave as **Linear**), so a
project that uses it may render differently.

The **OpenColorIO Configuration** is the configuration of the Read, Write and
OCIO nodes of the project, which the project saves and uses when it is opened
again: a new project gets the one of the preferences. **OCIO Environment
Variable** is shown, and the configuration can't be edited, when the ``OCIO``
environment variable was set when Natron started: it overrides the
configuration of the project, which saves the variable only when it names a
file in the project's folder. See :ref:`ocio-project-config`.

Info
~~~~

The **Info** tab shows the project name and path, the version of Natron that
last saved the project (**Saved With**), the original and last authors, and
the creation and last save dates. Use **Comments** for notes about the
project, such as its authors or its license.

Python
~~~~~~

The **Python** tab sets the Python functions that Natron calls after the
project is loaded, before it is saved, and at other moments. See
:ref:`callbacks` in the Developers Guide.
