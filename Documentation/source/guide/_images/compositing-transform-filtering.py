#!/usr/bin/env python3
"""Draw the figures of compositing-transform-filtering.rst as SVG files.

Run it after a change to the kernels or the footprints
(``python3 compositing-transform-filtering.py``, from any directory); it
needs only Python 3, and writes, next to itself:

- compositing-transform-filtering-kernels.svg: the 1D kernel of each Filter;
- compositing-transform-filtering-<option>.svg: the source pixels that each
  Downscale Filtering option reads for one output pixel, for the same
  transform (an image scaled down by 4 along a direction at 30 degrees and by
  1.5 across it), with the Cubic filter.

The formulas are those of openfx-supportext's ofxsFilter.h
(ofxsFilterKernel, ofxsFilterInterpolate2DSuper,
ofxsFilterInterpolate2DPrefilter, ofxsFilterInterpolate2DRows and
ofxsFilterFelineLine).
"""

import math
import os

# ---------------------------------------------------------------- kernels


def sinc(x):
    """Returns the normalised sinc, sin(pi x) / (pi x)."""
    if x == 0.:
        return 1.
    return math.sin(math.pi * x) / (math.pi * x)


def bc(b, c, x):
    """Returns the Mitchell-Netravali (B, C) cubic, of radius 2, at x."""
    x = abs(x)
    if x < 1.:
        return ((12 - 9 * b - 6 * c) * x ** 3
                + (-18 + 12 * b + 6 * c) * x ** 2
                + (6 - 2 * b)) / 6.
    if x < 2.:
        return ((-b - 6 * c) * x ** 3
                + (6 * b + 30 * c) * x ** 2
                + (-12 * b - 48 * c) * x
                + (8 * b + 24 * c)) / 6.
    return 0.


def impulse(x):
    """Returns the nearest-pixel kernel at x."""
    return 1. if abs(x) < 0.5 else 0.


def bilinear(x):
    """Returns the tent kernel (Bilinear) at x."""
    return max(0., 1. - abs(x))


def cubic(x):
    """Returns the cubic Hermite kernel (Cubic) at x."""
    return 1. + x * x * (-3. + 2. * abs(x)) if abs(x) < 1. else 0.


def cut_sinc(lobes, radius):
    """Returns the kernel sinc(x) sinc(x / lobes) (sinc(x) if lobes is 0).

    The kernel is cut at radius.
    """
    def kernel(x):
        if abs(x) >= radius:
            return 0.
        return sinc(x) * (sinc(x / lobes) if lobes else 1.)
    return kernel


# (name, radius label, kernel). Box is drawn for a footprint of one pixel.
KERNELS = [
    ("Impulse", "½", impulse),
    ("Box", "the footprint", impulse),
    ("Bilinear", "1", bilinear),
    ("Cubic", "1", cubic),
    ("Keys", "2", lambda x: bc(0., 0.5, x)),
    ("Simon", "2", lambda x: bc(0., 0.75, x)),
    ("Rifman", "2", lambda x: bc(0., 1., x)),
    ("Mitchell", "2", lambda x: bc(1. / 3., 1. / 3., x)),
    ("Parzen", "2", lambda x: bc(1., 0., x)),
    ("Notch", "2", lambda x: bc(1.5, -0.25, x)),
    ("Lanczos4", "2", cut_sinc(2., 2.)),
    ("Lanczos6", "3", cut_sinc(3., 3.)),
    ("Sinc4", "2", cut_sinc(0., 2.)),
]

INK = "#222222"
GRID = "#d0d0d0"
BLUE = "#1f5fa8"
ORANGE = "#d9631e"
GREY = "#777777"


def kernels_svg():
    """Returns the SVG of the kernel plots, one panel per filter."""
    cols, w, h, pad = 4, 190, 120, 12
    rows = (len(KERNELS) + cols - 1) // cols
    width, height = cols * (w + pad) + pad, rows * (h + pad) + pad
    x0, x1, y0, y1 = -3.2, 3.2, -0.3, 1.1
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" '
           'viewBox="0 0 %d %d" font-family="sans-serif" font-size="12">'
           % (width, height, width, height),
           '<rect width="100%" height="100%" fill="white"/>']
    for n, (name, radius, kernel) in enumerate(KERNELS):
        ox = pad + (n % cols) * (w + pad)
        oy = pad + (n // cols) * (h + pad)

        def to_x(x, ox=ox):
            return ox + (x - x0) / (x1 - x0) * w

        def to_y(y, oy=oy):
            return oy + (y1 - y) / (y1 - y0) * h

        out.append('<rect x="%g" y="%g" width="%d" height="%d" fill="none" '
                   'stroke="%s"/>' % (ox, oy, w, h, GRID))
        for i in range(-3, 4):
            out.append('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" '
                       'stroke="%s"/>'
                       % (to_x(i), oy, to_x(i), oy + h, GRID))
        out.append('<line x1="%g" y1="%.1f" x2="%g" y2="%.1f" stroke="%s"/>'
                   % (ox, to_y(0), ox + w, to_y(0), GREY))
        out.append('<line x1="%g" y1="%.1f" x2="%g" y2="%.1f" stroke="%s" '
                   'stroke-dasharray="3,3"/>'
                   % (ox, to_y(1), ox + w, to_y(1), GRID))
        steps = 192
        pts = []
        for i in range(steps + 1):
            x = x0 + (x1 - x0) * i / steps
            pts.append("%.1f,%.1f" % (to_x(x), to_y(kernel(x))))
        out.append('<polyline points="%s" fill="none" stroke="%s" '
                   'stroke-width="1.8"/>' % (" ".join(pts), BLUE))
        out.append('<text x="%g" y="%g" fill="%s">%s</text>'
                   % (ox + 6, oy + 15, INK, name))
        out.append('<text x="%g" y="%g" fill="%s" text-anchor="end">'
                   'radius %s</text>' % (ox + w - 6, oy + 15, GREY, radius))
    out.append("</svg>")
    return "\n".join(out) + "\n"


# ------------------------------------------------------------- footprints

# The inverse transform's derivative J (source pixels per output pixel): a
# scale by 1/4 along 30 degrees and by 1/1.5 across it, J = R(30) diag(4, 1.5).
TH = math.radians(30.)
S1, S2 = 4., 1.5
JXX, JXY = S1 * math.cos(TH), -S2 * math.sin(TH)
JYX, JYY = S1 * math.sin(TH), S2 * math.cos(TH)
FX, FY = 0.3, 0.2  # the sample, relative to the centre of a source pixel
SCALE = 22  # screen pixels per source pixel
HALF = 7  # source pixels on each side of the sample


def fp_header(title):
    """Returns the opening SVG lines of a footprint figure: its source grid."""
    size = 2 * HALF * SCALE
    out = ['<svg xmlns="http://www.w3.org/2000/svg" width="%d" height="%d" '
           'viewBox="0 0 %d %d">' % (size, size, size, size),
           '<title>%s</title>' % title,
           '<rect width="100%" height="100%" fill="white"/>']
    for i in range(-HALF, HALF + 1):
        p = (i + HALF) * SCALE
        out.append('<line x1="%d" y1="0" x2="%d" y2="%d" stroke="%s"/>'
                   % (p, p, size, GRID))
        out.append('<line x1="0" y1="%d" x2="%d" y2="%d" stroke="%s"/>'
                   % (p, size, p, GRID))
    return out


def to_screen(x, y):
    """Returns the screen position of the source point (x, y).

    (x, y) is relative to the centre of the source pixel 0; y goes up.
    """
    return (HALF + x) * SCALE, (HALF - y) * SCALE


def pixel(i, j, opacity):
    """Returns the SVG of the source pixel (i, j), shaded by opacity."""
    x, y = to_screen(i - 0.5, j + 0.5)
    return ('<rect x="%.1f" y="%.1f" width="%d" height="%d" fill="%s" '
            'fill-opacity="%.2f"/>' % (x, y, SCALE, SCALE, BLUE, opacity))


def dot(x, y, r=3.2, color=ORANGE):
    """Returns the SVG of a sample dot at the source point (x, y)."""
    sx, sy = to_screen(x, y)
    return ('<circle cx="%.1f" cy="%.1f" r="%.1f" fill="%s"/>'
            % (sx, sy, r, color))


def dash_attr(dash):
    """Returns the stroke-dasharray attribute for dash, or nothing."""
    return ' stroke-dasharray="%s"' % dash if dash else ""


def ellipse(a, b, c, d, color, dash=None, width=1.6):
    """Returns the image of the unit circle by [[a, b], [c, d]].

    The ellipse is centred on the sample.
    """
    pts = []
    for i in range(97):
        t = 2 * math.pi * i / 96
        u, v = math.cos(t), math.sin(t)
        pts.append("%.1f,%.1f"
                   % to_screen(FX + a * u + b * v, FY + c * u + d * v))
    return ('<polyline points="%s" fill="none" stroke="%s" '
            'stroke-width="%g"%s/>'
            % (" ".join(pts), color, width, dash_attr(dash)))


def polygon(points, color, dash=None):
    """Returns the SVG outline of the polygon of source points."""
    return ('<polygon points="%s" fill="none" stroke="%s" '
            'stroke-width="1.6"%s/>'
            % (" ".join("%.1f,%.1f" % to_screen(x, y) for x, y in points),
               color, dash_attr(dash)))


def footprint():
    """Returns the true footprint, dashed, and the ellipse of J J^T, dotted.

    The footprint is the output pixel mapped into the source, a
    parallelogram; the ellipse is the image by J of a circle of one output
    pixel's radius.
    """
    corners = [(FX + JXX * u + JXY * v, FY + JYX * u + JYY * v)
               for u, v in ((-.5, -.5), (.5, -.5), (.5, .5), (-.5, .5))]
    return [polygon(corners, GREY, "4,3"),
            ellipse(JXX, JXY, JYX, JYY, GREY, "2,3")]


def shade(weights):
    """Returns the source pixels shaded by weight, the largest opaque."""
    m = max(weights.values())
    return [pixel(i, j, 0.12 + 0.6 * v / m) for (i, j), v in weights.items()]


def weights_2d(wfun):
    """Returns the source pixels shaded by |wfun(dx, dy)|.

    dx and dy are the offsets of each pixel's centre from the sample.
    """
    w = {}
    for j in range(-HALF, HALF):
        for i in range(-HALF, HALF):
            v = wfun(i - FX, j - FY)
            if v != 0.:
                w[(i, j)] = abs(v)
    return shade(w)


def svg_none():
    """Returns the SVG lines of None: one Cubic sample."""
    out = fp_header("None: one sample, the plain filter (Cubic: 2 × 2 pixels)")
    out += weights_2d(lambda dx, dy: cubic(dx) * cubic(dy))
    out += footprint()
    out.append(dot(FX, FY))
    return out


def supersampling_count(step):
    """Returns the number of samples along an output axis.

    step is the length, in source pixels, of one step along that axis; the
    count is 3^k, k = ceil(log3(step) - 1/2), at least 1 and at most 81.
    """
    if step <= 1.:
        return 1
    k = min(4, max(0, math.ceil(math.log(step, 3) - 0.5)))
    return 3 ** k


def svg_supersampling():
    """Returns the SVG lines of Supersampling.

    The centre sample uses the chosen filter (Cubic), the others are
    bilinear.
    """
    out = fp_header("Supersampling: 3 × 1 subsamples, the centre one Cubic")
    nx = supersampling_count(math.hypot(JXX, JYX))
    ny = supersampling_count(math.hypot(JXY, JYY))
    pos = []
    for b in range(-(ny // 2), ny // 2 + 1):
        for a in range(-(nx // 2), nx // 2 + 1):
            pos.append((FX + JXX * a / nx + JXY * b / ny,
                        FY + JYX * a / nx + JYY * b / ny,
                        cubic if a == 0 and b == 0 else bilinear))
    w = {}
    for px, py, kernel in pos:
        for j in range(-HALF, HALF):
            for i in range(-HALF, HALF):
                v = abs(kernel(i - px) * kernel(j - py))
                if v > 0.:
                    w[(i, j)] = w.get((i, j), 0.) + v
    out += shade(w)
    out += footprint()
    out += [dot(x, y) for x, y, _ in pos]
    return out


def svg_exact():
    """Returns the SVG lines of Exact: Cubic widened along the source axes."""
    out = fp_header("Exact: the kernel widened along each source axis")
    wx, wy = math.hypot(JXX, JXY), math.hypot(JYX, JYY)
    out += weights_2d(lambda dx, dy: cubic(dx / wx) * cubic(dy / wy))
    out += footprint()
    out.append(ellipse(wx, 0., 0., wy, BLUE))
    out.append(dot(FX, FY))
    return out


def svg_rows():
    """Returns the SVG lines of Rows: along the row's line, then across."""
    out = fp_header("Rows: along the row's line, then across it")
    slope = JYX / JXX  # |Jxx| >= |Jyx|: the line follows the source rows
    wa, wc = abs(JXX), abs(JYY)
    out += weights_2d(
        lambda dx, dy: cubic(dx / wa) * cubic((dy - slope * dx) / wc))
    out += footprint()
    out.append(ellipse(JXX, 0., JYX, JYY, BLUE))
    x1, x2 = FX - 2.2 * wa, FX + 2.2 * wa
    out.append('<line x1="%.1f" y1="%.1f" x2="%.1f" y2="%.1f" stroke="%s" '
               'stroke-width="1.2"/>'
               % (to_screen(x1, FY + slope * (x1 - FX))
                  + to_screen(x2, FY + slope * (x2 - FX)) + (BLUE,)))
    out.append(dot(FX, FY))
    return out


def svg_feline():
    """Returns the SVG lines of Feline: Gaussian probes on the major axis."""
    out = fp_header("Feline: Gaussian probes along the major axis")
    c = 0.39055
    recon = 0.374  # Cubic's reconstruction spread (ofxsFilterFelineRecon)
    rho = recon / c
    r1, r2 = math.sqrt(S1 * S1 - 1.), math.sqrt(S2 * S2 - 1.)
    t1 = math.hypot(r1, rho)
    d = max(math.hypot(r2, rho), 2. * t1 / 17.)
    count = max(2. * t1 / d - 1., 1.)
    m = int(math.floor((count - 1.) / 2.))
    f = (count - (2 * m + 1)) / 2.
    big = m + 1 if f > 0. else m
    probes = []
    for k in range(-big, big + 1):
        partial = abs(k) == big and big > m
        w = math.exp(-2. * (k * d / t1) ** 2) * (f if partial else 1.)
        probes.append((k * d, w))
    sigma = c * math.sqrt(max(d * d - rho * rho, r2 * r2))
    # the probe's total spread: its Gaussian and the interpolation
    r = math.hypot(sigma, recon) / c
    ux, uy = math.cos(TH), math.sin(TH)
    out += footprint()
    for t, w in probes:
        px, py = FX + t * ux, FY + t * uy
        sx, sy = to_screen(px, py)
        out.append('<circle cx="%.1f" cy="%.1f" r="%.1f" fill="%s" '
                   'fill-opacity="%.2f" stroke="%s"/>'
                   % (sx, sy, r * SCALE, BLUE, 0.12 + 0.4 * w, BLUE))
        out.append(dot(px, py, 2.6))
    return out


def main():
    """Writes the six SVG files next to this script."""
    here = os.path.dirname(os.path.abspath(__file__))
    prefix = os.path.join(here, "compositing-transform-filtering-")
    with open(prefix + "kernels.svg", "w", encoding="utf-8") as f:
        f.write(kernels_svg())
    for name, fn in (("none", svg_none),
                     ("supersampling", svg_supersampling),
                     ("exact", svg_exact), ("rows", svg_rows),
                     ("feline", svg_feline)):
        with open(prefix + name + ".svg", "w", encoding="utf-8") as f:
            f.write("\n".join(fn() + ["</svg>"]) + "\n")


if __name__ == "__main__":
    main()
