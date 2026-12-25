# The life time of the next RotoPaint stroke, chosen in the viewer toolbar (#172): the Life Time menu of the paint
# tools gives each new stroke its Life Time (Single by default, as before: only the frame where it is painted), from
# the frame where it is painted, and the stroke is rendered at the frames of that life time. The Life Time parameter
# of a stroke still changes it afterwards. The other stroke tools (Clone) show the menu; the Pencil, which draws an
# open Bezier that lives at every frame as the shapes do, and the shape tools don't. The project saves the menu.
import os
import re
import shutil
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *

ROTOPAINT = "fr.inria.built-in.RotoPaint"
require_plugin(GENERATOR)
# the strokes are made of openfx-misc nodes (RotoDrawableItem::createNodes())
require_plugin("net.sf.openfx.MergePlugin")
require_plugin("net.sf.openfx.RotoPlugin")

# the choices of the menu, in the order of the Life Time parameter of a stroke
ALL, SINGLE, FROM_START, TO_END = range(4)

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
roto = app.createNode(ROTOPAINT)
roto.connectInput(0, gen)
viewer.connectInput(0, roto)
open_settings_panel(roto)
fit_viewer()
context = roto.getRotoContext()
viewer_ui = app.getViewer("Viewer1")
cx, cy = rod_center(gen)
GREY = srgb8(0.5)


def painted_at(frame, y):
    """Whether the viewer shows paint on the row y at frame, the pointer away from it (the paint tools draw the brush
    under the pointer)."""
    viewer_ui.seek(frame)
    check(app.waitForRenders(30), "waitForRenders() at frame %d" % frame)
    NatronGuiTest.penEvent("Viewer1", "move", cx, cy - 300, "none")
    return displayed_red(cx, y) > GREY + 20


def paint(frame, y):
    """A horizontal brush stroke on the row y at frame: the new stroke."""
    viewer_ui.seek(frame)
    check(app.waitForRenders(30), "waitForRenders() at frame %d" % frame)
    before = set(i.getScriptName() for i in roto_items(context))
    NatronGuiTest.drag("Viewer1", cx - 150, y, cx + 150, y, steps=12)
    wait_idle()
    new = [i for i in roto_items(context) if i.getScriptName() not in before]
    check(len(new) == 1, "the stroke at frame %d made %r" % (frame, [i.getScriptName() for i in new]))
    return new[0]


def check_life_time(stroke, life_time, frame, what):
    got = (stroke.getParam("lifeTime").getValue(), stroke.getParam("lifeTimeFrame").getValue())
    print("%s: %s, life time %r" % (what, stroke.getScriptName(), got))
    check(got == (life_time, frame), "%s: life time %r, expected %r" % (what, got, (life_time, frame)))


def menu_widgets():
    """The visible menus of the Life Time parameter: the viewer toolbar's (the parameter is hidden in the settings
    panel). The widgets of a parameter have its script name as their paramName property; the menu of a viewer
    toolbar has no object name of its own."""
    return [w for w in all_widgets() if w.property("paramName") == "lifeTimeChoice" and w.isVisible()
            and w.metaObject().className().endswith("ComboBox")]


def menu_shown():
    """Whether the viewer toolbar shows the Life Time menu."""
    return bool(menu_widgets())


def choose_life_time(item):
    """Chooses item in the Life Time menu of the viewer toolbar."""
    widgets = menu_widgets()
    check(len(widgets) == 1, "the Life Time menu to choose %s in: %d visible menus" % (item, len(widgets)))
    NatronGuiTest.setDialogAnswers([item])
    mouse_click(widgets[0])
    wait_idle()


# the menu, in the viewer toolbar of the Brush tool (the default tool of RotoPaint), Single by default
menu = roto.getParam("lifeTimeChoice")
check(menu is not None, "RotoPaint has no lifeTimeChoice parameter")
check(menu.getValue() == SINGLE, "the default life time of the next stroke: %r" % menu.getValue())
# the viewer toolbar of the node is shown once the viewer has drawn it
wait_until(menu_shown, 10)
check(len(menu_widgets()) == 1, "the Life Time menu of the viewer toolbar: %d visible menus (widgets of the "
      "parameter: %r)" % (len(menu_widgets()), [(w.metaObject().className(), w.objectName(), w.isVisible())
                                                for w in all_widgets() if w.property("paramName") == "lifeTimeChoice"]))

# the default: a stroke painted at frame 3 lives at frame 3 only
single = paint(3, cy - 150)
check_life_time(single, SINGLE, 3, "the stroke with the default life time")
check(painted_at(3, cy - 150), "the Single stroke is not painted at its frame")
check(not painted_at(5, cy - 150), "the Single stroke is painted at another frame")

# To end, chosen in the toolbar menu: a stroke painted at frame 3 lives from frame 3 on
choose_life_time("To end")
check(menu.getValue() == TO_END, "the menu after choosing To end: %r" % menu.getValue())
to_end = paint(3, cy)
check_life_time(to_end, TO_END, 3, "the stroke painted with To end")
check(painted_at(5, cy), "the To end stroke is not painted after its frame")
check(not painted_at(2, cy), "the To end stroke is painted before its frame")

# All: a stroke painted at frame 4 lives at every frame
choose_life_time("All")
check(menu.getValue() == ALL, "the menu after choosing All: %r" % menu.getValue())
everywhere = paint(4, cy + 150)
check_life_time(everywhere, ALL, 4, "the stroke painted with All")
for frame in (1, 4, 9):
    check(painted_at(frame, cy + 150), "the All stroke is not painted at frame %d" % frame)
# the strokes painted before keep their own life time
check_life_time(single, SINGLE, 3, "the first stroke after the menu changed")
check_life_time(to_end, TO_END, 3, "the second stroke after the menu changed")

# undo of the stroke, then redo: it keeps its life time
undo("Viewer1")
check(everywhere.getScriptName() not in [i.getScriptName() for i in roto_items(context)], "undo left the All stroke")
redo("Viewer1")
redone = [i for i in roto_items(context) if i.getScriptName() == everywhere.getScriptName()]
check(len(redone) == 1, "redo of the All stroke: %r" % [i.getScriptName() for i in roto_items(context)])
check_life_time(redone[0], ALL, 4, "the All stroke after its redo")
check(painted_at(9, cy + 150), "the All stroke is not painted at frame 9 after its redo")

# N: the Pencil has no Life Time menu; the Brush has it again
select_roto_tool("N", "Pencil Tool")
check(not menu_shown(), "the Life Time menu is shown for the Pencil")
select_roto_tool("N", "Solid Paint Brush Tool")
check(menu_shown(), "the Life Time menu is not shown for the Brush")


# the Clone tool, which paints strokes too, has the menu; the shape tools don't
select_roto_tool("C", "Clone Tool")
check(menu_shown(), "the Life Time menu is not shown for the Clone tool")
select_roto_tool("V", "Bezier Tool")
check(not menu_shown(), "the Life Time menu is shown for the Bezier tool")
select_roto_tool("N", "Solid Paint Brush Tool")
check(menu_shown(), "the Life Time menu is not shown for the Brush after the Bezier tool")

# the project saves the menu (All)
tmp = tempfile.mkdtemp(prefix="natron-test-lifetime-")
try:
    path = os.path.join(tmp, "lifetime.ntp")
    check(app.saveProjectAs(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText),
          "saveProjectAs(%s) failed" % path)
    with open(path) as f:
        text = f.read()
    m = re.search(r"<Name>lifeTimeChoice</Name>.*?<ChoiceLabel>(.*?)</ChoiceLabel>", text, re.DOTALL)
    check(m is not None and m.group(1) == "All",
          "the saved Life Time menu: %r" % (m.group(1) if m else None))
finally:
    shutil.rmtree(tmp, ignore_errors=True)
