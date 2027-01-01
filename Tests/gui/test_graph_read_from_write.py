# Node Graph: I, or Edit > Create Read Nodes from Write Nodes in the right-click menu (#545,
# https://github.com/NatronGitHub/Natron/issues/545), creates a Read node of the file of each selected Write node, below
# it and selected, in one undo step. A Write node without a file name, or a node that is not a Write, is skipped; when
# none is left, the menu item is disabled and the key does nothing. The Read node of a file that is not rendered yet has
# the frames that the Write node writes.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

MENU_ITEM = "Create Read Nodes from Write Nodes"
READ, WRITE = "fr.inria.built-in.Read", "fr.inria.built-in.Write"
require_plugin(GENERATOR, "net.sf.openfx.ConstantPlugin", "fr.inria.openfx.WritePNG", "fr.inria.openfx.ReadPNG")

tmp = tempfile.mkdtemp(prefix="natron-read-from-write-")
try:
    for frame in (3, 4, 5):
        write_png(os.path.join(tmp, "rendered.%04d.png" % frame))
    RENDERED = os.path.join(tmp, "rendered.####.png").replace("\\", "/")
    LATER = os.path.join(tmp, "later.####.png").replace("\\", "/")  # no file yet

    gen = app.createNode(GENERATOR)
    gen.setPosition(0, -300)

    def write(name, path, x):
        node = app.createNode(WRITE)
        check(node is not None and node.setScriptName(name), "no Write node")
        node.getParam("filename").set(path)
        node.setPosition(x, 0)
        node.connectInput(0, gen)
        return node

    writes = [write("WriteA", RENDERED, 0), write("WriteB", LATER, 300), write("WriteEmpty", "", 600)]
    a, b, empty = writes
    wait_idle()

    def reads():
        return sorted(nodes_of(app, READ), key=lambda n: n.getPosition())

    def select(nodes):
        app.clearSelection()
        for n in nodes:
            app.selectNode(n, False)
        wait_idle()

    def rect(n):
        return n.getPosition() + n.getSize()

    def overlap(n, m):
        (x0, y0, w0, h0), (x1, y1, w1, h1) = rect(n), rect(m)
        return x0 < x1 + w1 and x1 < x0 + w0 and y0 < y1 + h1 and y1 < y0 + h0

    # nothing to read: the item is disabled, and I does nothing, not even a step or the loss of the redo steps
    dot("Dot1", 900, 0)
    undo()
    steps = NatronGuiTest.getUndoStack("NodeGraph")
    for nodes in ([gen], [empty], []):
        select(nodes)
        NatronGuiTest.sendKey("NodeGraph", "I")
        wait_idle()
        check(reads() == [], "I with %r selected made %d Read nodes" % (nodes, len(reads())))
        check(NatronGuiTest.getUndoStack("NodeGraph") == steps, "I with nothing to read changed the undo steps")
    select([empty])
    items = graph_menu_items(*node_center(empty))
    check(items.get(MENU_ITEM) is False, "%s with a Write node without a file: %r" % (MENU_ITEM, items.get(MENU_ITEM)))

    # the item is in the Edit menu, which shows its key, also where Qt hides the keys of the context menus by default
    # (on macOS, Qt sets this attribute)
    QtCore = qt_modules()[0]
    HIDE_KEYS = QtCore.Qt.AA_DontShowShortcutsInContextMenus
    hidden = QtCore.QCoreApplication.testAttribute(HIDE_KEYS)
    shown_keys = []

    def read_edit_menu(title, text, class_name):
        del title, text, class_name  # unused
        menu = qt_modules()[2].QApplication.activePopupWidget()
        for edit in [a for a in menu.actions() if a.text().replace("&", "") == "Edit"]:  # (edit keeps its menu alive)
            items = [a for a in edit.menu().actions() if a.text().replace("&", "") == MENU_ITEM]
            shown_keys.extend((a.shortcut().toString(), a.isShortcutVisibleInContextMenu()) for a in items)
        menu.close()

    QtCore.QCoreApplication.setAttribute(HIDE_KEYS, True)
    NatronGuiTest.setDialogAnswers([read_edit_menu])
    click("NodeGraph", *node_center(a), button="right")
    NatronGuiTest.setDialogAnswers([])
    QtCore.QCoreApplication.setAttribute(HIDE_KEYS, hidden)
    print("the key of the menu item, and whether the menu shows it: %r" % shown_keys)
    check(shown_keys == [("I", True)], "the key of %s in the Edit menu: %r" % (MENU_ITEM, shown_keys))

    # I with the three Write nodes and the generator: two Read nodes, each below its Write node, in one undo step
    select(writes + [gen])
    NatronGuiTest.sendKey("NodeGraph", "I")
    wait_idle()
    made = reads()
    check([n.getParam("filename").get() for n in made] == [RENDERED, LATER],
          "the files of the Read nodes: %r" % [n.getParam("filename").get() for n in made])
    names = [n.getScriptName() for n in made]
    check(sorted(selected_names()) == sorted(names), "selected: %r, not %r" % (selected_names(), names))
    for n, w in zip(made, (a, b)):
        print("%s at %r, %s at %r" % (w.getScriptName(), rect(w), n.getScriptName(), rect(n)))
        check_close(n.getPosition()[0], w.getPosition()[0], 2, "the x of %s" % n.getScriptName())
        check(n.getPosition()[1] > w.getPosition()[1] + w.getSize()[1], "%s is not below its Write node" % n.getScriptName())
        check(n.getInput(0) is None, "%s is connected" % n.getScriptName())
        check(same_node(w.getInput(0), gen), "%s lost its input" % w.getScriptName())
    first, last = made[0].getParam("firstFrame"), made[0].getParam("lastFrame")
    check((first.get(), last.get()) == (3, 5), "the frames of the rendered file: %r" % ((first.get(), last.get()),))
    undo()
    check(reads() == [], "one undo left %d Read nodes" % len(reads()))
    redo()
    check([n.getScriptName() for n in reads()] == names, "redo: %r" % [n.getScriptName() for n in reads()])

    # the menu item, a second time on the same Write node: below the first Read node, not on it
    select([a])
    NatronGuiTest.setDialogAnswers([MENU_ITEM])
    click("NodeGraph", *node_center(a), button="right")
    wait_idle()
    again = [n for n in reads() if n.getScriptName() not in names]
    check(len(again) == 1 and again[0].getParam("filename").get() == RENDERED, "the menu item made %d nodes" % len(again))
    check(not any(overlap(again[0], n) for n in made + writes), "the second Read node is on another node")

    # a Write node that renders after the creation: the Read node has the frames that it writes, and shows each of them
    # as a Read node created after the render does
    app.getProjectParam("frameRange").set(1, 20)
    color = app.createNode("net.sf.openfx.ConstantPlugin")
    for frame, grey in ((5, 0.2), (7, 0.8)):
        for dim in range(4):
            color.getParam("color").setValueAtTime(grey if dim < 3 else 1., frame, dim)
    viewer = viewer_node(app)

    def read_of(node):
        names = [n.getScriptName() for n in reads()]
        select([node])
        NatronGuiTest.sendKey("NodeGraph", "I")
        wait_idle()
        new = [n for n in reads() if n.getScriptName() not in names]
        check(len(new) == 1, "I made %d Read nodes of %s" % (len(new), node.getScriptName()))
        return new[0]

    def frames_of(read):
        return read.getParam("firstFrame").get(), read.getParam("lastFrame").get()

    def shown(read, frames=(5, 6, 7)):
        viewer.disconnectInput(0)
        viewer.connectInput(0, read)
        rod = color.getRegionOfDefinition(1, 0)
        x, y = (rod.left() + rod.right()) / 2., rod.bottom() + (rod.top() - rod.bottom()) / 8.
        ret = []  # near the bottom of the image: the errors of the missing files cover the top of the viewer
        for frame in frames:
            app.getViewer("Viewer1").seek(frame)
            wait_idle()
            ret.append(displayed_red(x, y))
        return ret

    def write_color(name, file_name, x):
        node = write(name, os.path.join(tmp, file_name).replace("\\", "/"), x)
        node.disconnectInput(0)
        node.connectInput(0, color)
        return node

    c = write_color("WriteC", "after.####.png", 1200)
    for manual, expected in ((False, (1, 20)), (True, (5, 7))):
        if manual:
            c.getParam("frameRange").set(2)
            c.getParam("firstFrame").set(5)
            c.getParam("lastFrame").set(7)
        name = read_of(c).getScriptName()
        undo()
        redo()  # the redo makes the same node
        before = app.getNode(name)
        print("before the render: frames %r" % (frames_of(before),))
        check(frames_of(before) == expected, "the frames of a file not rendered yet: %r, not %r"
              % (frames_of(before), expected))
    app.render(c, 5, 7)
    wait_idle()
    after = read_of(c)
    give_viewer_room()
    fit_viewer()
    images = [shown(n) for n in (before, after)]
    print("frames 5, 6, 7: %r, created after the render %r" % tuple(images))
    check(frames_of(after) == (5, 7), "the frames of the rendered file: %r" % (frames_of(after),))
    check(images[0] == images[1], "the Read node made before the render shows %r, after it %r" % tuple(images))
    check(images[0][0] < images[0][1] < images[0][2], "the frames are the same: %r" % images[0])

    # the same with a video file, whose frames are numbered from 1
    if "fr.inria.openfx.WriteFFmpeg" in natron.getPluginIDs():
        for name, step, count in (("WriteMovie", 1, 3), ("WriteMovieStep", 2, 2)):  # the frames 5, 6 and 7, or 5 and 7
            movie = write_color(name, name + ".mov", 1500 if step == 1 else 1800)
            movie.getParam("frameRange").set(2)
            movie.getParam("firstFrame").set(5)
            movie.getParam("lastFrame").set(7)
            movie.getParam("frameIncr").set(step)
            before = read_of(movie)
            app.render(movie, 5, 7, step)
            wait_idle()
            after = read_of(movie)
            images = [shown(n, range(1, count + 1)) for n in (before, after)]
            print("movie, increment %d: frames %r, %r, created after the render %r, %r"
                  % (step, frames_of(before), images[0], frames_of(after), images[1]))
            check(frames_of(before) == frames_of(after) == (1, count),
                  "the frames of the movie: %r before the render, %r after" % (frames_of(before), frames_of(after)))
            check(all(i < j for i, j in zip(images[0], images[0][1:])), "the frames of the movie are the same: %r" % images[0])
finally:
    shutil.rmtree(tmp, ignore_errors=True)
