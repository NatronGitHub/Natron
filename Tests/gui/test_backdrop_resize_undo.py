# Regression tests for #1744 (https://github.com/NatronGitHub/Natron/issues/1744): two separate drags of the resize
# handle of a backdrop merged into one undo step, and undoing the resize restored a slightly larger backdrop
# (ResizeBackdropCommand recorded the old size from boundingRect(), which includes the pen width).
import NatronGuiTest
from natrontest import *

bd = app.createNode("fr.inria.built-in.BackDrop")
check(bd is not None, "createNode(BackDrop) failed")
bd.setSize(400, 300)
wait_idle()
x, y = bd.getPosition()
w, h = bd.getSize()
print("backdrop at (%g, %g), size %g x %g" % (x, y, w, h))


def drag_handle(dx, dy):
    """Drags the resize handle (the triangle in the bottom-right corner) by (dx, dy); returns the new size."""
    x, y = bd.getPosition()
    w, h = bd.getSize()
    x0, y0 = x + w - 3, y + h - 3
    NatronGuiTest.penEvent("NodeGraph", "move", x0, y0, button="none")
    NatronGuiTest.penEvent("NodeGraph", "press", x0, y0, button="left")
    for i in range(1, 11):
        NatronGuiTest.penEvent("NodeGraph", "move", x0 + dx * i / 10, y0 + dy * i / 10)
    NatronGuiTest.penEvent("NodeGraph", "release", x0 + dx, y0 + dy, button="left")
    wait_idle()
    return tuple(bd.getSize())


# two drags are two undo steps; each undo restores the size before one drag, the exact node rectangle
first = drag_handle(60, 40)
print("resized: %g x %g" % first)
check(first[0] > w + 30 and first[1] > h + 20, "the drag did not resize the backdrop: %r" % (first,))
second = drag_handle(50, 30)
check(second[0] > first[0] + 20 and second[1] > first[1] + 10,
      "the second drag did not resize the backdrop: %r, then %r" % (first, second))
app.undo()
wait_idle()
check(tuple(bd.getSize()) == first, "undo after two drags restored %r, not the size after the first drag %r"
      % (tuple(bd.getSize()), first))
app.undo()
wait_idle()
check(tuple(bd.getSize()) == (w, h), "the second undo restored %r, not the size before the drags %r"
      % (tuple(bd.getSize()), (w, h)))
