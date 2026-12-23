"""NatronGuiRecorder without a GUI: the GUI data that a script records and applies are kept by the project, and saved
with it in a .ntp file, as those of a .ntp file loaded by NatronRenderer are.

The recorders check what they record (ValueError for a bad size, orientation or index, an incomplete layout, a second
main window...), and raise RuntimeError once the data are applied; a project takes GUI data once. A Viewer recorded
with its gain only gets the frame range of the project.
"""

import os
import tempfile

import NatronEngine
import NatronGuiRecorder

import natronguidata
import natronheadless

Orientation = NatronEngine.Natron.OrientationEnum


def check_raises(error, call, what):
    try:
        call()
    except error:
        return
    raise AssertionError("%s did not raise %s" % (what, error.__name__))


def check_errors(app):
    """The recorders refuse bad data, and an incomplete layout at apply()."""
    gui = NatronGuiRecorder.ProjectGuiRecorder()
    check_raises(ValueError, lambda: gui.mainWindow(0, 0, 0, 10), "mainWindow() of width 0")
    window = gui.mainWindow(0, 0, 100, 100)
    check_raises(ValueError, lambda: gui.mainWindow(0, 0, 100, 100), "a second main window")
    check_raises(ValueError, lambda: window.splitter(Orientation.eOrientationHorizontal, [10]), "a splitter with one size")
    check_raises(ValueError, lambda: window.splitter(Orientation.eOrientationHorizontal, [10, -1]), "a negative size")
    check_raises(ValueError, lambda: window.pane("", []), "a pane without a name")
    check_raises(ValueError, lambda: window.pane("pane1", ["nodeGraph"], 1), "a current index past the tabs")
    split = window.splitter(Orientation.eOrientationVertical, [50, 50])
    check_raises(ValueError, lambda: window.pane("pane1", ["nodeGraph"]), "a second content of the window")
    split.pane("pane1", ["nodeGraph"])
    # one side of the splitter has no content
    check_raises(ValueError, lambda: gui.apply(app), "apply() of a splitter with one side")
    split.pane("pane1", ["properties"])
    check_raises(ValueError, lambda: split.pane("pane9", []), "a third side of a splitter")
    # two panes named pane1
    check_raises(ValueError, lambda: gui.apply(app), "apply() of two panes of the same name")

    gui = NatronGuiRecorder.ProjectGuiRecorder()
    gui.floatingWindow(0, 0, 100, 100).pane("pane1", ["nodeGraph"])
    check_raises(ValueError, lambda: gui.apply(app), "apply() of a floating window without the main window")

    v = NatronGuiRecorder.ProjectGuiRecorder().viewer("Viewer1")
    for name, call in (("setGain(0)", lambda: v.setGain(0.)), ("setGamma(-1)", lambda: v.setGamma(-1.)),
                       ("setProjection(zoom 0)", lambda: v.setProjection(0., 0., 0.)), ("setFps(0)", lambda: v.setFps(0.)),
                       ("setProxyIndex(-1)", lambda: v.setProxyIndex(-1)),
                       ("setFrameRange(10, 5)", lambda: v.setFrameRange(10, 5)),
                       ("setUserRoI(empty)", lambda: v.setUserRoI(NatronEngine.RectD(0., 0., 0., 10.)))):
        check_raises(ValueError, call, name)
    gui = NatronGuiRecorder.ProjectGuiRecorder()
    panel = gui.pythonPanel("label", "createPanel")
    check_raises(ValueError, lambda: panel.param("p", "NoSuchType"), "a parameter of an unknown type")
    panel.param("p", "Int")
    check_raises(ValueError, lambda: panel.param("p", "Int"), "a second parameter p")
    check_raises(ValueError, lambda: gui.openPanel(""), "openPanel() without a name")
    gui.openPanel("Blur1")
    check_raises(ValueError, lambda: gui.openPanel("Blur1"), "a panel opened twice")


def main(app):
    check_errors(app)

    # (NatronRenderer creates no Viewer: the settings of Viewer1 are kept for the GUI)
    dot = app.createNode("fr.inria.built-in.Dot")
    assert dot.getScriptName() == "Dot1", dot.getScriptName()  # its settings panel is recorded open

    app.getProjectParam("frameRange").set(*natronguidata.PROJECT_FRAME_RANGE)
    gui = NatronGuiRecorder.ProjectGuiRecorder()
    v = natronguidata.record(gui, NatronEngine)
    gui.apply(app)
    # applied: the project has them, the recorders refuse to record more, and the project takes GUI data once
    check_raises(RuntimeError, lambda: gui.apply(app), "a second apply()")
    check_raises(RuntimeError, lambda: NatronGuiRecorder.ProjectGuiRecorder().apply(app), "a second recorder's apply()")
    check_raises(RuntimeError, lambda: v.setGain(3.), "ViewerRecorder.setGain() after apply()")
    check_raises(RuntimeError, lambda: gui.histogram("Histogram2"), "histogram() after apply()")

    folder = tempfile.mkdtemp(prefix="natron-test-gui-recorder-")
    path = os.path.join(folder, "recorded.ntp")
    assert app.saveProjectAs(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText), "the save failed"
    natronguidata.check_recorded(natronguidata.read(path))

    # loaded again by NatronRenderer, the project keeps them for its next save
    again = os.path.join(folder, "again.ntp")
    loaded = app.loadProject(path)
    assert loaded is not None, "the load failed"
    assert loaded.saveProjectAs(again, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText), "the second save failed"
    natronguidata.check_recorded(natronguidata.read(again))
    print("the recorded GUI data are saved and kept: %s" % folder)


natronheadless.run(main)
