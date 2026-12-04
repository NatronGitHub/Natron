"""Roto and RotoPaint render like the reference host, scene by scene (functional test, #2330).

Each case of data/roto_parity/cases.json describes a small scene (100x100): a Roto or RotoPaint node, its shapes or
paint strokes (from the bottom up), and the background they are drawn on. The test builds it, renders it at full
resolution and compares every pixel with the render of the same scene by the reference compositing host
(data/roto_parity/<case>.exr, 32-bit float RGBA, stored with the cases: CI never needs that host). It compares the
alpha of a Roto with an alpha output, and R, G, B and A of the other cases, with two measures, each within the
tolerance of the case: the largest difference over the flat regions of the reference (pixels whose 8 neighbours have
the same value: Natron does not antialias shape edges, #2395, so edge pixels differ by up to 0.5) and the mean
difference over the image (which a moved edge, a different ramp or a different colour changes).

A case that Natron renders differently today names its issue ("known_difference"): it fails if the difference is
gone (update the case), so the list stays exact. A case that needs a feature Natron lacks names its issue
("unsupported"): it checks that shapes still have no such parameter, or is not rendered (a Sharpen stroke, #1909).

NATRON_ROTO_PARITY_OUT=<folder> keeps the renders (PFM) and writes results.json there (the max and mean differences
of every case); NATRON_ROTO_PARITY_CASES=name,name runs only those cases; NATRON_ROTO_PARITY_RENDER_ONLY=1 only
renders the Natron side (to look at a new case).

Skipped when openfx-misc's Roto, Constant, Rectangle, or openfx-io's ReadOIIO and WriteOIIO, are not installed, or
without OCIO.
"""
import json
import os
import struct
import tempfile

import NatronEngine
import natronheadless
from natronheadless import check

PLUGINS = ("net.sf.openfx.RotoPlugin", "net.sf.openfx.MergePlugin", "net.sf.openfx.ConstantPlugin",
           "net.sf.openfx.Rectangle", "fr.inria.openfx.ReadOIIO", "fr.inria.openfx.WriteOIIO")
DATA = os.path.join(os.path.dirname(os.path.abspath(natronheadless.__file__)), os.pardir, "data", "roto_parity")
FORMAT = "RotoParity"
STROKES = {
    "solid": "eRotoStrokeTypeSolid", "eraser": "eRotoStrokeTypeEraser", "clone": "eRotoStrokeTypeClone",
    "reveal": "eRotoStrokeTypeReveal", "blur": "eRotoStrokeTypeBlur", "sharpen": "eRotoStrokeTypeSharpen",
    "smear": "eRotoStrokeTypeSmear", "dodge": "eRotoStrokeTypeDodge", "burn": "eRotoStrokeTypeBurn",
}


def read_pfm(path):
    """Returns (width, height, channels, values) of a PFM image, rows from the bottom."""
    with open(path, "rb") as f:
        magic = f.readline().strip()
        check(magic in (b"PF", b"Pf"), "%s is not a PFM file" % path)
        channels = 3 if magic == b"PF" else 1
        width, height = (int(v) for v in f.readline().split())
        endian = "<" if float(f.readline()) < 0 else ">"
        count = width * height * channels
        values = struct.unpack("%s%df" % (endian, count), f.read(count * 4))
        return width, height, channels, values


def write_pfm_pair(app, source, outdir, stem, frame):
    """Renders source in the project format to <stem>_rgb.pfm and <stem>_a.pfm; returns (rgb, alpha) values."""
    planes = {}
    for comps, suffix in (("RGB", "rgb"), ("Alpha", "a")):
        path = os.path.join(outdir, "%s_%s.pfm" % (stem, suffix))
        writer = app.createWriter(path)
        check(writer is not None, "createWriter(%s) failed" % path)
        writer.connectInput(0, source)
        writer.getParam("outputComponents").set(comps)
        writer.getParam("formatType").set("project")
        app.render(writer, frame, frame)
        natronheadless.check_rendered(path)
        planes[suffix] = read_pfm(path)
        writer.destroy()
    return planes["rgb"], planes["a"]


def make_background(app, bg):
    """A Constant of bg["color"], with an optional rectangle (box x1 y1 x2 y2, color) on it."""
    constant = app.createNode("net.sf.openfx.ConstantPlugin")
    constant.getParam("color").set(*bg["color"])
    if "rect" not in bg:
        return constant
    rect = app.createNode("net.sf.openfx.Rectangle")
    rect.connectInput(0, constant)
    x1, y1, x2, y2 = bg["rect"]["box"]
    rect.getParam("bottomLeft").set(x1, y1)
    rect.getParam("size").set(x2 - x1, y2 - y1)
    rect.getParam("softness").set(0.)
    rect.getParam("color1").set(*bg["rect"]["color"])
    return rect


def set_choice(param, option):
    """Sets a choice parameter of a shape or stroke to option."""
    options = list(param.getOptions())
    check(option in options, "no option %s in %s" % (option, options))
    param.set(options.index(option))


def add_bezier(roto, item, frame):
    """A closed Bezier: points (x, y, left tangent, right tangent, in absolute coordinates)."""
    points = item["points"]
    bezier = roto.createBezier(points[0][0], points[0][1], frame)
    for p in points[1:]:
        bezier.addControlPoint(p[0], p[1])
    bezier.setCurveFinished(True)
    for i, p in enumerate(points):
        bezier.setPointAtIndex(i, frame, *p)
        bezier.setFeatherPointAtIndex(i, frame, *p)
    bezier.setFeatherDistance(item["feather"], frame)
    bezier.setFeatherFallOff(item["falloff"], frame)
    bezier.setOpacity(item["opacity"], frame)
    bezier.setColor(frame, *item["color"])
    set_choice(bezier.getCompositingOperatorParam(), item["operator"])


def add_stroke(roto, item):
    """A paint stroke: points (x, y, pressure), 10 ms apart."""
    stroke = roto.createStroke(getattr(NatronEngine.Natron.RotoStrokeType, STROKES[item["brush"]]))
    check(stroke is not None, "createStroke(%s) failed" % item["brush"])
    check(stroke.addStroke([(x, y, p, 0.01 * i) for i, (x, y, p) in enumerate(item["points"])]), "addStroke failed")
    set_choice(stroke.getParam("lifeTime"), "All")  # a stroke is drawn on one frame by default
    stroke.getParam("brushSize").set(item["size"])
    stroke.getParam("brushHardness").set(item["hardness"])
    stroke.getParam("opacity").set(item["opacity"])
    stroke.getParam("color").set(item["color"][0], item["color"][1], item["color"][2], 1.)
    stroke.getParam("pressureOpacity").set(item["pressure_opacity"])
    stroke.getParam("pressureSize").set(item["pressure_size"])
    if "clone_offset" in item:
        stroke.getParam("cloneTranslate").set(*item["clone_offset"])
    if "effect" in item:
        stroke.getParam("brushEffect").set(item["effect"])
    if item["brush"] == "reveal":
        set_choice(stroke.getParam("sourceType"), "background 2")


def build(app, case):
    """Builds the scene of case; returns the node to render."""
    plugin = "fr.inria.built-in.Roto" if case["node"] == "Roto" else "fr.inria.built-in.RotoPaint"
    node = app.createNode(plugin)
    check(node is not None, "createNode(%s) failed" % plugin)
    if case.get("bg"):
        node.connectInput(0, make_background(app, case["bg"]))
    if case.get("bg2"):
        node.connectInput(1, make_background(app, case["bg2"]))
    rgba = case["output"] == "rgba"
    for c in "RGB":
        node.getParam("NatronOfxParamProcess" + c).set(rgba)
    node.getParam("NatronOfxParamProcessA").set(True)
    roto = node.getRotoContext()
    frame = case.get("frame", 1)
    for item in case["items"]:
        if item["type"] == "bezier":
            add_bezier(roto, item, frame)
        else:
            add_stroke(roto, item)
    return node


def compare(case, natron, reference):
    """The differences of the compared channels of two (rgb, alpha) renders: the largest one over the flat regions of
    the reference (pixels whose 8 neighbours have the same value; edges are antialiased differently), and the mean
    one over the whole image (which an edge that moved, or a different ramp, changes)."""
    planes = (1,) if case["output"] == "alpha" else (0, 1)
    flat_max, total, count = 0., 0., 0
    for i in planes:
        w, h, c, mine = natron[i]
        rw, rh, _, ref = reference[i]
        check((w, h) == (rw, rh), "sizes %dx%d and %dx%d" % (w, h, rw, rh))
        for y in range(h):
            for x in range(w):
                for k in range(c):
                    j = (y * w + x) * c + k
                    d = abs(mine[j] - ref[j])
                    total += d
                    if d <= flat_max or not 0 < x < w - 1 or not 0 < y < h - 1:
                        continue
                    v = ref[j]
                    if all(abs(ref[((y + dy) * w + x + dx) * c + k] - v) < 1e-6
                           for dy in (-1, 0, 1) for dx in (-1, 0, 1)):
                        flat_max = d
        count += len(mine)
    return flat_max, total / count


def run_case(app, name, case, outdir):
    """Renders the case and its reference; returns the result entry."""
    frame = case.get("frame", 1)
    natron = write_pfm_pair(app, build(app, case), outdir, name, frame)
    if os.environ.get("NATRON_ROTO_PARITY_RENDER_ONLY"):
        return {"max": 0., "mean": 0.}
    reader = app.createReader(os.path.join(DATA, name + ".exr"))
    check(reader is not None, "no reference render for %s" % name)
    reference = write_pfm_pair(app, reader, outdir, name + "_ref", frame)
    flat_max, mean = compare(case, natron, reference)
    return {"max": flat_max, "mean": mean}


def main(app):
    """Compares every case (or those of NATRON_ROTO_PARITY_CASES) with its reference render."""
    natronheadless.require_plugins(*PLUGINS)
    with open(os.path.join(DATA, "cases.json")) as f:
        spec = json.load(f)
    app.addFormat("%s %dx%d 1" % (FORMAT, spec["format"][0], spec["format"][1]))
    app.getProjectParam("outputFormat").set(FORMAT)
    wanted = [n for n in os.environ.get("NATRON_ROTO_PARITY_CASES", "").split(",") if n]
    keep = os.environ.get("NATRON_ROTO_PARITY_OUT")
    results, failures = {}, []
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
        outdir = keep or tmp
        for name in sorted(spec["cases"]):
            case = spec["cases"][name]
            if wanted and name not in wanted:
                continue
            if "unsupported" in case and "param" not in case["unsupported"]:
                # a stroke type that Natron does not render (creating it would abort): nothing to compare
                results[name] = {"unsupported": case["unsupported"]["issue"]}
                continue
            if "unsupported" in case:
                param = case["unsupported"]["param"]
                probe = app.createNode("fr.inria.built-in.Roto").getRotoContext().createBezier(10., 10., 1)
                present = probe.getParam(param) is not None
                results[name] = {"unsupported": case["unsupported"]["issue"], "param_present": present}
                if present:
                    failures.append("%s: shapes now have a %s parameter (%s): compare the render"
                                    % (name, param, case["unsupported"]["issue"]))
                continue
            result = run_case(app, name, case, outdir)
            results[name] = result
            tol = case.get("tolerance", spec["tolerance"])
            within = result["max"] <= tol["max"] and result["mean"] <= tol["mean"]
            known = case.get("known_difference")
            print("%s: max %.6f mean %.6f (tolerance %g, %g)%s"
                  % (name, result["max"], result["mean"], tol["max"], tol["mean"],
                     " known difference %s" % known if known else ""))
            if known and within:
                failures.append("%s: now within tolerance, the known difference %s is gone" % (name, known))
            elif not known and not within:
                failures.append("%s: max %.6f mean %.6f, tolerance %g %g"
                                % (name, result["max"], result["mean"], tol["max"], tol["mean"]))
        if keep:
            with open(os.path.join(keep, "results.json"), "w") as f:
                json.dump(results, f, indent=1, sort_keys=True)
    check(not failures, "\n".join(failures))


natronheadless.run(main)
