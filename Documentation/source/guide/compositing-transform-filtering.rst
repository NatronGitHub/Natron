.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

.. _compositing-transform-filtering:

Filtering in the transform nodes
================================

TL;DR
#####

The **Filter** sets how source pixels are interpolated: keep the default,
Cubic, for smooth results, pick Keys, Lanczos4 or Lanczos6 for sharper
details with a slight halo, and Impulse for ID passes, whose values must not
be mixed. **Downscale Filtering** sets how a shrunk image is averaged: keep
the default, Exact, and pick Feline for perspectives and strong skews. Turn
**Black outside** on to get a transparent, antialiased border. To remove the
halos of the sharp filters, turn **Deringing** on in version 2 of Transform
and TransformMasked (the version a new node uses), and **Clamp** in the other
nodes and in version 1. In version 2, Clamp instead sets the negative values
to 0, for mattes and images that must not go negative.

Summary
#######

**Filters.** A transform node computes each output pixel from one position in
its source, where the inverse of the transform maps the output pixel's centre.
That position usually falls between source pixels, and the filter interpolates
them. The thirteen filters range from Impulse, the nearest pixel, to Sinc4,
the sharpest. The interpolating ones give back the source unchanged where the
image moves by whole pixels. The sharp ones give some pixels negative weights:
near a hard edge they overshoot, which shows as a halo (this is called
ringing). Mitchell, Parzen and Notch are not interpolating: they blur
slightly, even where the image moves by whole pixels. Where the node doesn't
transform the image at all, the source passes through, unless Clamp is on in
version 1 of Transform and TransformMasked or in another transform node.

**Downscale filtering.** Where the transform shrinks the image, one output
pixel covers many source pixels; the area it covers in the source is its
footprint. A single sample then picks one of these pixels almost at random, so
fine details flicker and fine patterns turn into moiré: this is aliasing.
Downscale Filtering averages the source over the footprint instead. Exact
widens the filter along the source's axes, which is exact for scales and for
rotations with a uniform scale. Feline follows the footprint's own directions,
which suits perspectives. Supersampling averages a grid of samples, as Natron
2.5 did; and Rows filters along the output rows, as some other compositing
applications do. Rows (compat) also reproduces their known artifacts, to
match their renders. None takes a single sample.

**Edges.** With Black outside, the source is surrounded by transparent black,
so the edges of a moved, rotated or shrunk image fade to transparent, and the
output grows to contain the fade. Without it, the edge pixels repeat beyond
the edges, which stay hard; Extend Edges then also fills the area of the
source with these repeated pixels.

**Clamp and Deringing.** In version 1 of Transform and TransformMasked and in
the other nodes, Clamp limits the result of the sharp filters to the range of
the source pixels they read, so that a halo can't go beyond the values on
either side of an edge. Version 2 of Transform and TransformMasked splits this
in two: Clamp sets the negative output values to 0, and Deringing limits the
halos of the sharp filters to the range of the nearby source values.

Introduction
############

This page explains each of these options in plain words and with the formulas
it uses. It applies to the nodes of the Transform group that share this code:

- :ref:`Transform <net.sf.openfx.TransformPlugin>` and TransformMasked;
- :ref:`CornerPin <net.sf.openfx.CornerPinPlugin>` and CornerPinMasked;
- :ref:`Card3D <net.sf.openfx.Card3D>`;
- :ref:`Reformat <net.sf.openfx.Reformat>`, which offers only the Supersampling
  and Exact downscale filtering (its transform is a scale, a translation,
  flips and quarter turns, for which Exact is exact);
- :ref:`GodRays <net.sf.openfx.GodRays>`, which has the filters from Impulse
  to Notch, Clamp and Black outside, but no Downscale Filtering: it always
  supersamples where it scales down.

The page starts with the `Notation`_ that the formulas use: the source
position of an output pixel, its derivative :math:`J`, and its footprint.
`Interpolation filters`_ then describes each filter, with its kernel, what it
is good for, and a plot. `Downscale Filtering`_ says which option to choose,
then describes each one in plain words ("What it does"), as a picture of the
source pixels it reads, and in maths ("The maths"); the plain-word paragraphs
can be read on their own. `Edges`_ covers Black outside, the edges of a shrunk
image and Extend Edges, and `Clamp and Deringing`_ the limits on overshoot.
Beyond this page, :doc:`compositing-transform` shows how to use the transform
nodes, and :doc:`compositing-reformat` how to change the size of an image.

Notation
########

Coordinates are in pixels, and the centre of the pixel :math:`(i, j)` is at
:math:`(i + \tfrac12, j + \tfrac12)`. The output pixel :math:`(x, y)` takes
its value from the source position :math:`(f_x, f_y)`, the image of its
centre by the inverse of the transform. Its derivative is the matrix

.. math::

   J = \begin{pmatrix} J_{xx} & J_{xy} \\ J_{yx} & J_{yy} \end{pmatrix}
     = \begin{pmatrix} \partial f_x / \partial x & \partial f_x / \partial y \\
                       \partial f_y / \partial x & \partial f_y / \partial y \end{pmatrix},

in source pixels per output pixel. One step along an output row moves the
sample by the first column of :math:`J`, one step to the next row by the
second. The output pixel, mapped into the source, is the parallelogram
spanned by these two columns: its **footprint**. The matrix
:math:`J J^\mathsf{T}` (the covariance of the footprint) describes the
ellipse that best fits it. The half-axes of that ellipse are :math:`s_1 \ge
s_2`, the singular values of :math:`J`: the image is scaled down by
:math:`s_1` along its most shrunk direction and by :math:`s_2` across it. The
transform scales the image down where :math:`s_1 > 1`. For an affine
transform (Transform, Reformat) :math:`J` is the same at every pixel; for a
perspective (CornerPin, Card3D) it changes across the image.

.. _compositing-transform-filtering-filters:

Interpolation filters
#####################

The **Filter** parameter chooses the kernel :math:`k` that interpolates the
source. Every filter is separable: the value at :math:`(f_x, f_y)` is

.. math::

   I(f_x, f_y) = \sum_j \sum_i k\bigl(f_x - (i + \tfrac12)\bigr)\,
                               k\bigl(f_y - (j + \tfrac12)\bigr)\, p_{i,j},

where :math:`p_{i,j}` is the source pixel :math:`(i, j)`, and the sum covers
the :math:`2R \times 2R` pixels within the kernel's radius :math:`R` of the
sample. The weights of each axis sum to 1, so a flat image stays flat.

.. figure:: _images/compositing-transform-filtering-kernels.svg
   :alt: The 1D kernel of each filter, from -3 to 3 pixels. Impulse is a box
         of width 1, Box is not a fixed kernel, Bilinear is a triangle, Cubic
         a smooth bump of radius 1; Keys, Simon and Rifman dip below 0
         between 1 and 2 pixels, more and more; Mitchell dips slightly;
         Parzen and Notch are wide nonnegative bumps; Lanczos4, Lanczos6 and
         Sinc4 have negative lobes, Sinc4 the deepest.
   :width: 100%

   The kernel :math:`k(x)` of each filter, for :math:`x` from -3 to 3 pixels.
   The dashed line is 1. Box averages the footprint: it is drawn for a
   footprint of one pixel.

A filter is **interpolating** if :math:`k(0) = 1` and :math:`k(n) = 0` at the
other integers: it gives back a source pixel's value at its centre, so an
image that is only moved by whole pixels is not changed. A filter whose kernel
has **negative lobes** sharpens, and it **rings**: near a sharp edge it
overshoots, which shows as a dark or bright halo, and it can give values below
0 or above 1. A filter that is not interpolating **blurs**, even where the
image moves by whole pixels. The tooltips of the Filter menu mark the filters
that can overshoot with (*), and the ones that change the image even without
movement with (+). Where the node doesn't transform the image at all (the
identity, without motion blur), the source passes through unfiltered, whatever
the filter, unless Clamp is on in version 1 of Transform and TransformMasked
or in another transform node (see `Clamp and Deringing`_).

.. list-table::
   :header-rows: 1
   :widths: 14 12 12 16 46

   * - Filter
     - Radius
     - Interpolating
     - Lowest value of :math:`k`
     - Use
   * - Impulse
     - ½ (1 pixel)
     - yes
     - 0
     - ID passes, whose values must not be mixed. Blocky when enlarging,
       aliased when shrinking. Draft renders (made while a slider is dragged)
       use it.
   * - Box
     - the footprint
     - —
     - 0
     - Shrinking by a large amount. Soft.
   * - Bilinear
     - 1
     - yes
     - 0
     - Fast and soft.
   * - Cubic
     - 1
     - yes
     - 0
     - The default: smooth, no ringing.
   * - Keys
     - 2
     - yes
     - :math:`-0.074`
     - Sharper than Cubic, with a slight halo (Catmull–Rom).
   * - Simon
     - 2
     - yes
     - :math:`-0.111`
     - Sharper, with a visible halo.
   * - Rifman
     - 2
     - yes
     - :math:`-0.148`
     - Sharper still, with a strong halo.
   * - Mitchell
     - 2
     - no
     - :math:`-0.036`
     - A soft filter that hides pixelation when enlarging, with a faint halo.
   * - Parzen
     - 2
     - no
     - 0
     - The softest (cubic B-spline): hides pixelation and noise.
   * - Notch
     - 2
     - no
     - 0
     - Soft, and removes the finest pattern (one pixel on, one off): hides
       moiré.
   * - Lanczos4
     - 2
     - yes
     - :math:`-0.086`
     - Sharp, with a halo. Good for shrinking with Exact.
   * - Lanczos6
     - 3
     - yes
     - :math:`-0.147`
     - Sharper than Lanczos4, with a wider halo.
   * - Sinc4
     - 2
     - yes
     - :math:`-0.217`
     - The sharpest, with the strongest halo.

The kernels, for :math:`|x|` below the radius (they are 0 beyond):

- **Impulse**: the nearest pixel, :math:`k(x) = 1` for :math:`|x| < \tfrac12`.
  It reads a single pixel, whatever the scale: it is never supersampled nor
  widened. With Rows, it takes the nearest pixel on the row's line (see
  Rows, below).
- **Box**: not a fixed kernel. The value is the mean of the source over the
  bounding box of the footprint (the output pixel mapped into the source),
  with every Downscale Filtering option but None, which takes the nearest
  pixel, as Impulse does. Without scaling or rotation this is the area of one
  pixel, the same as Bilinear; when shrinking it averages every source pixel
  that the output pixel covers.
- **Bilinear** (tent): :math:`k(x) = 1 - |x|`.
- **Cubic** (cubic Hermite): :math:`k(x) = 1 - 3x^2 + 2|x|^3`. It reads 2 × 2
  pixels, as Bilinear, but its slope is 0 at the pixel centres, so it is
  smoother. Its weights are never negative.
- **The Mitchell–Netravali family** (Keys, Simon, Rifman, Mitchell, Parzen and
  Notch), cubics of radius 2 with two parameters :math:`B` and :math:`C`
  (Mitchell and Netravali,
  `1988 <https://doi.org/10.1145/54852.378514>`__):

  .. math::

     k(x) = \tfrac16 \bigl[(12 - 9B - 6C)\,|x|^3 + (-18 + 12B + 6C)\,x^2 + 6 - 2B\bigr]
     \quad \text{for } |x| < 1,

  .. math::

     k(x) = \tfrac16 \bigl[(-B - 6C)\,|x|^3 + (6B + 30C)\,x^2 - (12B + 48C)\,|x| + 8B + 24C\bigr]
     \quad \text{for } 1 \le |x| < 2.

  The filters with :math:`B = 0` interpolate, and :math:`C` sets their
  sharpening: **Keys** :math:`C = \tfrac12` (Catmull–Rom), **Simon**
  :math:`C = \tfrac34`, **Rifman** :math:`C = 1`. The others blur:
  **Mitchell** :math:`B = C = \tfrac13` (:math:`k(0) = \tfrac89`),
  **Parzen** :math:`B = 1, C = 0`, the cubic B-spline
  (:math:`k(0) = \tfrac23`), and **Notch** :math:`B = \tfrac32, C = -\tfrac14`,
  which is :math:`\tfrac12 - \tfrac14 x^2` below one pixel and
  :math:`\tfrac14 (2 - |x|)^2` beyond. Notch's weights :math:`\tfrac14,
  \tfrac12, \tfrac14` at a pixel centre cancel a pattern of alternate pixels:
  that is its notch, at the highest frequency of the image.
- **The sinc filters**, with :math:`\operatorname{sinc}(x) = \sin(\pi x) / (\pi x)`:
  **Lanczos4** :math:`k(x) = \operatorname{sinc}(x)\,\operatorname{sinc}(x/2)`
  (radius 2, 4 taps), **Lanczos6**
  :math:`k(x) = \operatorname{sinc}(x)\,\operatorname{sinc}(x/3)` (radius 3, 6
  taps), and **Sinc4** :math:`k(x) = \operatorname{sinc}(x)` cut at radius 2.
  Cut kernels do not sum to 1, so their weights are divided by their sum.
  They are exactly 1 and 0 at the pixel centres, so an image moved by whole
  pixels is not changed.

Downscale Filtering
###################

Where a transform shrinks the image, an output pixel covers many source
pixels. Taking a single interpolated sample at its centre then picks one of
them almost at random: fine details flicker, thin lines break up, and regular
patterns turn into moiré. This is **aliasing**. Downscale Filtering decides
how the source is averaged over the footprint, so that the details too small
for the output blur instead. It changes nothing where the image is not scaled
down, except Rows, and None with Box.

The options, in the order of the menu, are **Supersampling**, **Exact**,
**Feline**, **Rows** and **None**. Draft renders use Supersampling with the
Impulse filter: the nearest source pixel, the same image as None with
Impulse.

**Defaults, and projects made with Natron 2.5.** Natron 2.5 had no Downscale
Filtering: it always rendered with what is now Supersampling. A new node
uses the newest version of its plug-in, whose default is Exact: version 2 of
Transform, TransformMasked, Card3D, CornerPin and CornerPinMasked, and
version 3 of Reformat. The nodes of a project made with Natron 2.5 keep the
version they were saved with (version 1, or version 2 for Reformat), whose
default is Supersampling, so they render as before, except at the edges of an
image scaled down with Black outside (see `Edges of a shrunk image`_).
Choosing Exact in such a node removes its aliasing where it scales the image
down.

Each option below is illustrated with the same transform: an image scaled
down by 4 along a direction at 30° and by 1.5 across it, so
:math:`J = R(30^\circ) \operatorname{diag}(4, 1.5)`, with the Cubic filter.
In each picture the grid is the source pixels; the dashed parallelogram is
the output pixel mapped into the source (its footprint), and the dotted
ellipse is the image by :math:`J` of a circle of one output pixel's radius.
The blue shading shows how much each source pixel weighs in the output pixel,
the orange dots are the samples, and the solid blue outline, where there is
one, is the region that the option filters.

Which one to choose
~~~~~~~~~~~~~~~~~~~

- **Exact** for general use, up to a downscale of 64: it is exact for scales,
  quarter turns and rotations with a uniform scale, which it renders in two
  passes (one along the rows, then one along the columns) where it can.
- **Feline** for perspectives (CornerPin, Card3D) and strongly anisotropic
  footprints (skews, rotations with a non-uniform scale): it is closer to the
  ideal filter there than Exact. With the Cubic filter it costs about 2 to 6
  times as much as Exact there, within a factor of 2 of Exact with Keys, and
  less than Exact with Lanczos6. For scales, quarter turns and rotations with a
  uniform scale, Exact is the better choice.
- **Supersampling** to render a project as Natron 2.5 rendered it, except
  the edges of a shrunk image with Black outside (see `Edges of a shrunk
  image`_).
- **Rows** to match renders of compositing applications that filter along
  the output rows (but for the edges of a shrunk image with Black outside,
  see `Edges of a shrunk image`_), or for a rotated image that stays sharper.
- **None** for speed, when nothing is scaled down by much, or for a preview:
  where the image is scaled down, it aliases the most.

The result does not depend on how a render is organised (in two passes, per
pixel or per tile): where it differs, at most one unit in the last place of a
float was measured.

None
~~~~

**What it does.** Each output pixel is a single sample of the chosen filter at
its centre, whatever the scale. Where the image is not scaled down this is
the best and fastest result; where it is, the image aliases: thin lines break
up and fine patterns shimmer when the transform is animated. Use it for
speed, or when nothing is scaled down by more than about 1.5.

.. figure:: _images/compositing-transform-filtering-none.svg
   :alt: One sample at the centre of an elongated footprint, reading only the
         2 by 2 source pixels around it.
   :width: 308px

   None reads the 2 × 2 pixels around the sample (Cubic), and ignores the
   rest of the footprint.

**The maths.** :math:`I(f_x, f_y)` above, with no use of :math:`J`. A
single sample has no area, so Box takes the nearest pixel, as Impulse does.
With a kernel filter (not Impulse or Box), scales and flips are rendered in
two passes at every scale, and so are quarter turns where the output rows are
scaled down by less than the number of pixels the filter reads along each
axis (2 for Cubic, 6 for Lanczos6).

Supersampling
~~~~~~~~~~~~~

**What it does.** The output pixel is the mean of a regular grid of samples
spread over its footprint, each a bilinear interpolation (the centre sample
uses the chosen filter). It is the filtering of Natron 2.5 and earlier, and
the default of the obsolete versions of the nodes. The number of samples
grows by steps of 3, so a slowly changing scale can show a jump in sharpness
where the count changes, and between the steps it either under-samples
(aliasing) or over-blurs. It is slow for large downscales. Use
it for projects that must look as they did in Natron 2.5.

.. figure:: _images/compositing-transform-filtering-supersampling.svg
   :alt: Three samples along the long axis of the footprint, each reading the
         2 by 2 source pixels around it; one sample across it.
   :width: 308px

   Supersampling takes 3 × 1 subsamples here (4 source pixels per output
   pixel along the rows, 1.5 across them). The centre one is the chosen
   filter (Cubic), the others bilinear: each reads 2 × 2 pixels.

**The maths.** Along each output axis it takes :math:`n = 3^k` samples, with

.. math::

   k = \min\Bigl(4,\ \max\bigl(0,\ \bigl\lceil \log_3 \lVert J e \rVert - \tfrac12 \bigr\rceil\bigr)\Bigr),

where :math:`\lVert J e \rVert` is the length, in source pixels, of one step
along that output axis: :math:`\sqrt{J_{xx}^2 + J_{yx}^2}` along the rows,
:math:`\sqrt{J_{xy}^2 + J_{yy}^2}` across them. So 3 samples from a step of
:math:`\sqrt3 \approx 1.7` source pixels, 9 from 5.2, 27 from 15.6, and at
most 81 (from 46.8), that is up to 81 × 81 samples per output pixel. The
samples are at

.. math::

   (f_x, f_y) + J \begin{pmatrix} a / n_x \\ b / n_y \end{pmatrix}, \qquad
   a, b \in \bigl\{-\tfrac{n-1}{2}, \dots, \tfrac{n-1}{2}\bigr\},

and the output is their mean. Impulse is not supersampled (one nearest
pixel), and Box integrates the bounding box of the footprint instead.

Exact
~~~~~

**What it does.** The chosen filter's kernel is stretched, along each axis of
the source image, by the amount the transform shrinks the image along that
axis, so every source pixel under the footprint contributes with the
filter's own shape. The result keeps the character of the chosen filter
(Cubic stays smooth, Lanczos stays sharp) and has no aliasing for scales,
quarter turns and rotations with a uniform scale. For a skew, a perspective
or a rotation with a non-uniform scale, the stretched kernel is aligned with
the source axes, not with the footprint: it blurs too much across the
footprint's long axis and too little along it, so some aliasing remains
along it. Use it for general work.

.. figure:: _images/compositing-transform-filtering-exact.svg
   :alt: An axis-aligned ellipse around the sample, wider than the footprint
         across its long axis and shorter than it along it.
   :width: 308px

   Exact widens the kernel along the source axes (the solid ellipse), not
   along the footprint (the dotted one).

**The maths.** The kernel is widened by :math:`w_x` along the source's
:math:`x` axis and :math:`w_y` along its :math:`y` axis, the lengths of the
rows of :math:`J`, clamped to the range [1, 64]:

.. math::

   w_x = \sqrt{J_{xx}^2 + J_{xy}^2}, \qquad w_y = \sqrt{J_{yx}^2 + J_{yy}^2},

.. math::

   I = \frac{\sum_j \sum_i k\bigl((i + \tfrac12 - f_x)/w_x\bigr)\,
                         k\bigl((j + \tfrac12 - f_y)/w_y\bigr)\, p_{i,j}}
            {\sum_j \sum_i k\bigl((i + \tfrac12 - f_x)/w_x\bigr)\,
                         k\bigl((j + \tfrac12 - f_y)/w_y\bigr)},

over the pixels within :math:`R w_x` and :math:`R w_y` of the sample. The
footprint it filters has the covariance
:math:`\operatorname{diag}(J J^\mathsf{T}) = \operatorname{diag}(w_x^2, w_y^2)`:
the diagonal of the true footprint's :math:`J J^\mathsf{T}`, without its
off-diagonal term. Where the rows of :math:`J` are orthogonal (a scale, a
quarter turn, a rotation with a uniform scale), :math:`J J^\mathsf{T}` is
diagonal and Exact is exact. Where nothing is scaled down
(:math:`w_x, w_y \le 1`), it is the plain filter. Beyond a downscale of 64
the widths stop growing, and the image aliases again.

Its cost is about :math:`(2 R w_x)(2 R w_y)` source pixels per output pixel.
For scales and quarter turns the render is done in two passes, one per axis,
which reads about :math:`2 R w_x (w_y + 1)` instead. Impulse and Box render as
with Supersampling.

Feline
~~~~~~

**What it does.** Feline filters each output pixel's footprint along its own
directions, the way an ideal filter would: it averages a few Gaussian blobs
("probes") placed along the footprint's long axis, each as wide as the short
axis. Skews, rotations with a non-uniform scale and perspectives are filtered
along the directions in which they shrink the image, with much less aliasing
and blur than Exact. Where the image is not scaled down, it is the plain
filter. Its blobs are Gaussian, so it is softer than a widened Lanczos. Use
it for perspectives (CornerPin, Card3D) and strongly anisotropic transforms.

.. figure:: _images/compositing-transform-filtering-feline.svg
   :alt: Five overlapping round probes along the long axis of the elliptical
         footprint, covering it.
   :width: 308px

   Feline places 5 probes along the footprint's long axis here (the two at
   the ends weigh less).

**The maths.** This is the FELINE method (McCormack, Perry, Farkas and Jouppi,
`1999 <https://doi.org/10.1145/311535.311562>`__), an approximation of the
elliptical weighted average (EWA) of Heckbert
(`1989 <https://www2.eecs.berkeley.edu/Pubs/TechRpts/1989/5504.html>`__).
The target is the chosen filter's interpolation followed by an elliptical
Gaussian whose covariance is
:math:`c^2 \max(J J^\mathsf{T} - \mathrm{Id}, 0)`: the footprint beyond one source
pixel, which the interpolation already covers. :math:`c = 0.39055` is the
standard deviation of the Gaussian :math:`e^{-2x^2} - e^{-2}` on
:math:`|x| < 1`, the prefilter of one output pixel. Along each axis of the
footprint, with :math:`s` its singular value (capped at 16), the radius of
the added Gaussian, in units of :math:`c`, is

.. math::

   R = \sqrt{\max(s^2 - 1, 0)}.

The probes are laid out on the total radii, the interpolation included:
:math:`T = \sqrt{R^2 + \rho^2}`, where :math:`\rho` is the spread of the
chosen filter (0.374 / c for Cubic, between 0.149 / c for Sinc4 and
0.759 / c for Notch). With :math:`T_1 \ge T_2` along the major and the minor
axes, the probes are :math:`D = \max(T_2, 2 T_1 / 17)` apart, at
:math:`t_k = k D` along the major axis, weighted

.. math::

   w_k \propto e^{-2 (k D / T_1)^2}.

Their count, :math:`n = 2 T_1 / D - 1`, is not rounded: the probes
:math:`|k| \le \lfloor (n - 1) / 2 \rfloor` have their full weight, and the
two beyond them a weight scaled by the fractional part, so that the result
changes smoothly with the transform. There are at most 16 probes' worth: at
the cap, 15 whole probes and two of half weight. Each probe is the chosen
filter's interpolation of the source blurred by a discrete Gaussian of
variance :math:`c^2 \max(D^2 - \rho^2, R_2^2)`. Where :math:`s_1 \le 1`,
there is no probe but the plain filter. Scales and quarter turns are
rendered in two passes. Impulse and Box render as with Supersampling.

Rows
~~~~

**What it does.** Rows filters along each output row, in two steps: in each
source column that the row's line crosses, it filters across the row first,
then it sums these column results along the row. The filter across is centred
on the row's line in the source, not on the sample, so a rotated image is not
softened across its rows: it stays sharper than with any other option, even
where nothing is scaled down. That makes Rows, apart from None with Box, the
only option that changes an image that is not shrunk. Where the image is
shrunk along the output rows, Rows filters well; where a rotated image is
shrunk along the output columns, or rotated and scaled down uniformly, it
filters too little and aliases. Its kernels widen up to a downscale of 64, as
Exact's do (Feline stops at 16). Use it to match renders made with compositing
applications that filter along the output rows, or to keep the look of a
project made there.

.. figure:: _images/compositing-transform-filtering-rows.svg
   :alt: A sheared ellipse whose long axis follows the output row's line in
         the source, close to the footprint.
   :width: 308px

   In each source column, Rows filters across the output row's line (the
   straight line), then it sums these results along the line.

**The maths.** If :math:`|J_{xx}| \ge |J_{yx}|`, the output row's line
follows the source rows:

- along :math:`x`, the kernel is centred on :math:`f_x` and widened by
  :math:`|J_{xx}|`;
- in each source column :math:`i` that it covers, along :math:`y`, the kernel
  is centred on the line, at :math:`f_y + (J_{yx}/J_{xx})(i + \tfrac12 - f_x)`,
  and widened by :math:`|J_{yy}|`.

Otherwise the same with :math:`x` and :math:`y` exchanged: along :math:`y`
widened by :math:`|J_{yx}|`, and across, along :math:`x` in each source row,
widened by :math:`|J_{xy}|`. The widths are at least 1 and at most 64, and
the weights of each axis are divided by their sum. The footprint Rows filters
has the covariance :math:`J' J'^\mathsf{T}`, where :math:`J'` is :math:`J`
with :math:`J_{xy}` set to 0 (or :math:`J_{yy}`, in the other case). On an
image rotated by :math:`\theta` and scaled down uniformly by :math:`s`, it
filters :math:`s` along the row, but across it only :math:`s \cos^2\theta`
(the width :math:`|J_{yy}| = s \cos\theta`, measured along the source column):
at 30°, three quarters of the blur needed, which aliases.

Rows reads its kernels from tables of 64 entries per source pixel, which
moves each tap by up to half an entry, as the applications it matches do.
Impulse takes the nearest pixel along the row, then, in its column, the
nearest pixel on the line; Box is the same as with the other options. Rows is
always rendered per pixel, never in the two-pass render of the other options:
its two steps, across the row and then along it, are done for each output
pixel.

Edges
#####

Near the edges of the source, the filters read pixels beyond them. Black
outside decides what lies there, and Extend Edges whether the output also
covers the area of the source.

Black outside
~~~~~~~~~~~~~

With **Black outside** checked, the source is surrounded by transparent black:
the filters read black beyond its edges, so the edges of a moved, rotated or
scaled image fade to transparent, which gives an antialiased border that can
be composited over another image. The output's region of definition (the
area where the node's output has pixels) grows by the filter's **reach**, the
distance from the sample within which the filter reads source pixels (its
radius, widened where Downscale Filtering widens the kernel), so that it
contains the faded edge. An RGB image has no alpha, so the area outside is
opaque black. Black outside is on by default in Transform, CornerPin and
Card3D, and off in Reformat.

With **Black outside** unchecked, the filters repeat the source's edge pixels
beyond its edges, so the edges stay hard. The output's region of definition is
the transformed source's, and everything outside it is transparent.

Edges of a shrunk image
~~~~~~~~~~~~~~~~~~~~~~~

With Black outside, where the image is scaled down, Supersampling, Exact,
Feline and Rows keep filtering the output pixels outside the source as they
filter the rest of the image: Supersampling with its grid of samples, Exact
and Rows with their widened kernel, Feline with its probes. The edge thus
fades out over as many output pixels as it fades in: the edges of a shrunk
image are antialiased, and the fade of a sharp filter keeps its rings. The
output pixels beyond the reach of the filter are black: those whose
footprint, grown by the reach of the filter (for Rows, its reach along the
row plus its reach across it), does not meet the source. Natron 2.5 cut these
edges with Supersampling, so in a project made with it a shrunk image now has
slightly softer edges. The compositing applications that Rows matches cut
them too, about one source pixel beyond the image's edge, whereas Rows
renders the whole fade.

Where the image is not scaled down, the output pixels outside the source take
the plain filter, which fades the edge over the filter's own support; Box
still averages the footprint there, and Rows keeps its own filter, along the
rotated row, as everywhere else. None takes the plain filter at every
scale: where the image is shrunk, its edge fades over a fraction of an output
pixel, and it aliases. Impulse, the filter of draft renders, reads one pixel
and has no fade. Near a corner of the source that is behind the camera of a
perspective, the pixels outside the source take the plain filter (Rows keeps
its own).

Extend Edges
~~~~~~~~~~~~

Version 2 of Transform, TransformMasked, CornerPin and CornerPinMasked has an
**Extend Edges** checkbox, off by default. It works only with Black
outside unchecked, and only when the transform is not the identity. The output
then also covers the region of the source image (its region of definition is
the bounding box of the transformed source and of the source), and that area
is filled by the edge pixels of the source, repeated as with Black outside
unchecked: beyond each edge its edge pixels repeat in
streaks, and beyond each corner the corner pixel's colour fills a wedge. A
moved, rotated or shrunk image thus leaves no transparent area where the
source was. Pixels whose source point is behind the camera of a perspective
stay transparent. Where the transform shrinks the image, a pixel outside the
source is not widened across the edge.

Clamp and Deringing
###################

The sharp filters (those marked (*): Keys, Simon, Rifman, Mitchell, Lanczos4,
Lanczos6 and Sinc4) overshoot near hard edges: they give values below 0 and
above 1, and halos around the edges. What limits this depends on the version
of the node. Version 2 of Transform and TransformMasked, the version a new
node uses, has two checkboxes, **Clamp** and **Deringing**, which do different
things. The other nodes of this page, and version 1 of Transform and
TransformMasked (which projects made with Natron 2.5 and earlier keep), have
only Clamp, which limits the overshoot.

Clamp in version 1 and in the other nodes
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

**Clamp** clamps the result of each stage of a filter marked (*) to the range
of the source pixels near the sample: with the plain filter, the 2 × 2 nearest
pixels; with Exact (where the image is shrunk) and Rows, every pixel the
kernel reads; with Feline, the 2 × 2 nearest values of each probe's blurred
source; with Supersampling, the 2 × 2 nearest pixels of its centre sample, the
only one that uses the chosen filter. A halo can then not go beyond the values
on either side of the edge. Use it on mattes and on images that must not
become negative. It is off by default.

Clamp in version 2
~~~~~~~~~~~~~~~~~~

In version 2 of Transform and TransformMasked, **Clamp** sets the negative
output values to 0, with every filter, before the mask and Mix. Values above 0
are kept, the overshoot above 1 of the sharp filters included. With Downscale
Filtering Rows, Clamp also sets to 0 the negative results of the first step of
Rows (across the output row), so Rows can differ from the other options there.
Where the transform is the identity (no motion blur, the same pixel aspect
ratio in and out), the source passes through unfiltered, whatever the filter
and Deringing, and Clamp only sets its negative values to 0 (in version 1,
Clamp makes the node filter the image even there). Use it on mattes and on
images that must not become negative. It is off by default.

Deringing
~~~~~~~~~

**Deringing**, next to Clamp in version 2 of Transform and TransformMasked,
removes the halos of the filters marked (*): turn it on when a sharp filter
leaves dark or bright fringes along hard edges. It limits each filtering pass
(along the source rows, then along the columns; Rows has its own two steps,
below) to the range of the nearby values: with the plain filter, the 2 values
nearest the sample, so the result stays within the range of the 2 × 2 nearest
pixels, as with the Clamp of version 1. Feline limits each probe the same way,
on its blurred source, and Supersampling its centre sample. With Exact where
the image is shrunk, each pass is limited to all the values it read; Rows
limits its step across the output row to the pixels it read, then its step
along the row to those results. Both let less ringing through than the Clamp
of version 1. The other filters can't overshoot, and Deringing doesn't change
them. Source values outside 0 to 1 are kept: for a matte, turn Clamp on too,
which then sets the negative values to 0 after Deringing (with Rows, also
between its two steps). Deringing is off by default.

See also
########

- :doc:`compositing-transform`: using the Transform and CornerPin nodes.
- :doc:`compositing-reformat`: the size of images, and the Reformat node.
- :doc:`thenodes-common-properties`: the parameters that the transform nodes
  share.
