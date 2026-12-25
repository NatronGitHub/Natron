.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _getstarted-faq-common:

Common questions
================

These are the questions that new users ask most often. Each answer is short
and links to the page that explains the topic in full.


The Viewer shows my image at the wrong size
-------------------------------------------

The Viewer shows the format of the node it is connected to, and each node
takes the format of its input: a Read node gives the size of its file, not the
size set in the project settings. The project format (press :kbd:`S` over the
Node Graph) is only the default for nodes without inputs, such as Constant or
Rectangle, and for Write nodes. To bring an image to another size, add a
**Reformat** node (**Transform > Reformat**). A Write node whose **Format
Type** is **Project Format** (the default) writes the pixels inside the
project format, without scaling them: a larger image is cropped, and around a
smaller one the frame is transparent black. See :doc:`compositing-reformat`.


Roto does not mask my image
---------------------------

Roto only draws into the alpha channel by default, so with the footage
connected to its **Bg** input, the colors come out unchanged: only the alpha
changes. To cut the footage out, either check **Premultiply** in the Roto node
(the color becomes black outside the shapes), or leave **Bg** empty and
connect the Roto node to the **Mask** input of the node to limit, or to the
**A** input of a Merge node set to **mask** or **stencil**. Paint strokes of
RotoPaint only last one frame by default: choose **All** in the **Life Time**
menu above the Viewer before painting them, or set the **Life Time** of a
stroke to **All** afterwards, to keep them. See :doc:`compositing-rotopaint`.


How do I render all the Write nodes at once?
--------------------------------------------

Use **Render > Render All Writers** (:kbd:`F5`; on macOS, :kbd:`Fn+F5` unless
the function keys are set as standard keys). It renders every Write node that
is not disabled, including the ones inside groups. **Render Selected
Writers** (:kbd:`F7`) renders only the selected ones. To render without the
interface, use ``NatronRenderer``. See :doc:`compositing-projects-render`.


"Could not find a decoder" or "No plugin capable of encoding"
-------------------------------------------------------------

The Read and Write nodes use file-format plug-ins, chosen from the extension
of the file name. These messages mean that no loaded plug-in handles that
extension: the extension is missing or unknown, or the plug-ins that read and
write files (the IO plug-ins, bundled with the packages of the Natron
developers) are not installed, failed to load, or are unchecked in
**Edit > Preferences > Plug-ins**. Clear the plug-in cache
(**Cache > Clear Plug-ins Load Cache**, or start Natron with
``--clear-openfx-cache``), restart Natron, and read the console, which prints
why a plug-in did not load: on Windows, **Display > Show/Hide Application
Console**; on macOS and Linux, start Natron from a terminal. See
:doc:`compositing-projects-readers` and :doc:`getstarted-troubleshooting`.


My render is black, or my video does not play
---------------------------------------------

- Look at the input of the Write node in the Viewer, and press :kbd:`A` to
  see its alpha (press :kbd:`A` again to go back to RGB). A Roto or keyer
  output with black colors and only an alpha, or an image that is fully
  transparent, looks black in most players, which ignore the alpha or show it
  over black.
- Most players, web browsers and phones only play H.264 and H.265 videos with
  4:2:0 chroma (one color sample for 2x2 pixels), and an even width and
  height. WriteFFmpeg's **Pref. Pixel Coding** is **YUV422** by default: set
  it to **YUV420** for such files.
- Since Natron 2.6, a render stops with an error when a node reports an
  error, most often a Read node whose file is missing, instead of writing
  black frames: check the Progress panel and
  **Display > Show Project Errors Log...**. To render black frames where the
  files are missing, set the Read node's **On Missing Frame** to **Black**.

See :doc:`tutorials-delivery` for the formats to choose, and
:ref:`render-failures`.


Should I use a video file or an image sequence?
-----------------------------------------------

Use image sequences (one file per frame) for footage and renders whenever you
can. Natron reads any frame of a sequence directly, a damaged frame only
affects itself, and a render that stops can be resumed. Most video codecs
compress frames together, which makes reading slow and seeking unreliable.
Convert videos to image sequences before compositing, and encode the final
video from the rendered sequence. See
:ref:`compositing-projects-readers-sequences-first` and
:doc:`tutorials-imagesequence`.


Where is the node I know from Nuke or After Effects?
----------------------------------------------------

Most Nuke nodes have the same name in Natron. A few have no direct
equivalent:

- **Exposure**: there is no Exposure node. Use a
  :ref:`Grade <net.sf.openfx.GradePlugin>` node and set its **Multiply** to
  2 to the power of the number of stops (2 for +1 stop, 0.5 for -1 stop).
- **3D**: there is no 3D scene, camera or renderer. The
  :ref:`Card3D <net.sf.openfx.Card3D>` node places a single image on a card
  in 3D space, seen by its own camera.
- **After Effects** layers are a chain of Merge nodes, track mattes are the
  **Mask** input of a node or a Merge set to **mask** or **stencil**, solids
  are :ref:`Constant <net.sf.openfx.ConstantPlugin>` nodes, and
  precompositions are Groups or Precomp nodes.

See :ref:`transition-from-nuke` for the names that differ and the features
that are missing.


Further reading
---------------

These threads on the `pixls.us Natron forum
<https://discuss.pixls.us/c/software/natron>`__ asked the questions above:

- `Viewer resolution and project resolution
  <https://discuss.pixls.us/t/i-have-a-extremly-problem-about-resolution/21096>`__,
  by comp_xk, and `resizing to the screen resolution
  <https://discuss.pixls.us/t/screen-resolution-resizing/27940>`__, by
  MKIcePlusFire.
- `Masking with Roto <https://discuss.pixls.us/t/roto-masking-help/34325>`__,
  by ddondman; `an alpha mask from a chroma key
  <https://discuss.pixls.us/t/get-alpha-mask-from-chroma-key/17015>`__, by
  sergiobd; `RotoPaint frame by frame
  <https://discuss.pixls.us/t/would-anyone-have-a-sample-node-graph-for-natron-to-allow-for-rotopaint-frame-by-frame/24343>`__,
  by TLTopaz.
- `Rendering all the Write nodes at once
  <https://discuss.pixls.us/t/solved-how-to-render-out-all-write-nodes-from-a-natron-project-at-once/22869>`__,
  by unfa.
- `An error when creating a Read node
  <https://discuss.pixls.us/t/read-node-creating-error/32153>`__, by
  dreamIIx; `rendering to MP4
  <https://discuss.pixls.us/t/not-able-to-render-in-mp4-format/31675>`__, by
  raj73; `render problems
  <https://discuss.pixls.us/t/issues-with-rendering/25075>`__, by ddondman.
- `Exposure in Natron <https://discuss.pixls.us/t/exposure-in-natron/18540>`__,
  by TamerGester.

See also
--------

- :doc:`getstarted-about-faq`: general questions about Natron.
- :doc:`getstarted-troubleshooting`: crashes, hangs and wrong renders, and
  how to report them.
