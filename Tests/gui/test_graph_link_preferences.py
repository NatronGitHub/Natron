# Node Graph links: the color and the width of the links (the arrows that connect the nodes) are preferences (#226,
# https://github.com/NatronGitHub/Natron/issues/226: on a high-DPI screen the black, 2-pixel links were hard to see).
# Their defaults are the old drawing (black, 2 pixels). The width is in pixels of a 100 % screen, scaled with the
# interface like the node sizes (getEdgeStyle()'s dpiScale). A change applies at once to the links of the existing
# nodes, connected or not, and to those of the nodes created later; the connection hints (getEdgeStyle()'s inputs -2
# and -3) take the new width but keep their own green.
import NatronGuiTest
from natrontest import *


def style(node, input_nb=0):
    return NatronGuiTest.getEdgeStyle(node.getScriptName(), input_nb)


def same_width(s, logical):
    return abs(s["width"] - logical * s["dpiScale"]) < 1e-6


HINT_GREEN = (0.0, 1.0, 0.0, 100 / 255.)  # NodeGraph's connection hints


def same_color(c1, c2):
    return all(abs(x - y) < 1e-3 for x, y in zip(c1, c2))  # QColor keeps 16 bits per channel


settings = natron.getSettings()
color = settings.getParam("linkColor")
width = settings.getParam("linkWidth")
check(color is not None and width is not None, "no linkColor or linkWidth preference")
check(tuple(color.getDefaultValue(i) for i in range(3)) == (0.0, 0.0, 0.0),
      "the default link color is not black: %r" % [color.getDefaultValue(i) for i in range(3)])
check(width.getDefaultValue() == 2.0, "the default link width is %r, not 2" % width.getDefaultValue())

a = dot("A", 0, 0)
b = dot("B", 0, 200)
b.connectInput(0, a)
wait_idle()
s = style(b)
check(same_width(s, 2.0) and s["color"] == (0.0, 0.0, 0.0, 1.0), "the default link: %r" % s)
for hint in (-2, -3):
    s = style(b, hint)
    check(same_width(s, 2.0) and same_color(s["color"], HINT_GREEN), "the default connection hint %d: %r" % (hint, s))

try:
    color.set(1.0, 0.5, 0.25, 1.0)
    width.set(5.0)
    wait_idle()
    for node, input_nb, what in ((b, 0, "the connected link"), (a, 0, "the unconnected input of A"),
                                 (a, -1, "the output arrow of A")):
        s = style(node, input_nb)
        check(same_width(s, 5.0), "%s: width %r after the change" % (what, s))
        check(same_color(s["color"], (1.0, 0.5, 0.25, 1.0)), "%s: color %r after the change" % (what, s["color"]))
    for hint in (-2, -3):
        s = style(b, hint)
        check(same_width(s, 5.0) and same_color(s["color"], HINT_GREEN),
              "the connection hint %d after the change: %r" % (hint, s))
    c = dot("C", 0, 400)
    c.connectInput(0, b)
    wait_idle()
    s = style(c)
    check(same_width(s, 5.0) and same_color(s["color"], (1.0, 0.5, 0.25, 1.0)), "a link created after the change: %r" % s)
finally:
    color.set(0.0, 0.0, 0.0, 1.0)
    width.set(2.0)
wait_idle()
s = style(b)
check(same_width(s, 2.0) and s["color"] == (0.0, 0.0, 0.0, 1.0), "the link after the defaults are back: %r" % s)
