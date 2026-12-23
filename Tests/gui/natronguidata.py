# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

"""The GUI data of a project (its ProjectGui part), as NatronGuiRecorder records them and as a text .ntp file keeps them.

record(gui, NatronEngine) records a set of GUI data that covers every kind of field (the window layout with a splitter
and floating windows, the settings of a Viewer, open settings panels, a histogram, the Script Editor input, a Python
panel with an animated parameter) with a NatronGuiRecorder.ProjectGuiRecorder; read(path) reads the ProjectGui part of
a text .ntp file; check_recorded(data) checks that the data read are those that record() recorded. The headless test
(headless_gui_recorder.py) and the GUI test (test_gui_recorder.py) use them: the data recorded in NatronRenderer are
saved as they were recorded, and those recorded in the GUI are restored and saved back by the GUI. create_panel()
creates the Python panel of the recorded data, in the GUI.

Engine only (except create_panel()): NatronRenderer has no GUI.
"""

import xml.etree.ElementTree as ElementTree

# the Python panel of record(): the function PANEL_FUNCTION of the GUI tests registers it (create_panel()). Its label
# is not its script name (recorderTestPanel), and is the script name of the panel of create_decoy_panel()
PANEL_LABEL = "RecorderPanel"
PANEL_FUNCTION = "createRecorderTestPanel"
PANEL_USER_DATA = "the user data of the panel"
PANEL_PARAM = "size"

SCRIPT_EDITOR_INPUT = "print('restored')\n"

# The windows of record(), with sizes that fit the screen of Xvfb (1280x1024 by default)
MAIN_WINDOW = (0, 0, 1000, 700)
SPLIT_SIZES = (600, 400)
FLOATING_WINDOW = (100, 120, 400, 300)

# the user region of interest of the Viewer: left, bottom, right, top
USER_ROI = (10., 20., 110., 220.)

# the Viewer of record() that gets only its gain, and the frame range of the project of the tests, which it gets
GAIN_ONLY_VIEWER = "Viewer2"
GAIN_ONLY_GAIN = 3.
PROJECT_FRAME_RANGE = (3, 30)

# a Viewer inside a group, of the same script name as the Viewer of record() (by its fully qualified name), and its tab
GROUP_VIEWER = "Group1.Viewer1"
GROUP_VIEWER_TAB = "Group1_Viewer1"
GROUP_VIEWER_GAIN = 5.

# the panels that create_panel() made: a panel keeps its save() and restore() while Python keeps it
_panels = []


def create_panel(NatronGui, app):
    """Creates the Python panel of record() in app and registers it, as its function PANEL_FUNCTION does; returns it.

    As a panel that keeps user data, it returns them from save() and gets them back in restore().
    """

    class RecorderTestPanel(NatronGui.PyPanel):
        def __init__(self):
            NatronGui.PyPanel.__init__(self, "recorderTestPanel", PANEL_LABEL, True, app)
            self.user_data = ""

        def save(self):
            return self.user_data

        def restore(self, data):
            self.user_data = data
            self.onUserDataChanged()

    panel = RecorderTestPanel()
    panel.createDouble2DParam(PANEL_PARAM, "Size")
    panel.refreshUserParamsGUI()
    app.registerPythonPanel(panel, PANEL_FUNCTION)
    _panels.append(panel)
    return panel


def create_decoy_panel(NatronGui, app):
    """A Python panel whose script name is PANEL_LABEL, the label of the panel of record(), with the same parameter.

    The GUI must not give it the data of the recorded panel. Not registered with registerPythonPanel(): a project
    doesn't save it.
    """
    panel = NatronGui.PyPanel(PANEL_LABEL, "Decoy panel", True, app)
    panel.createDouble2DParam(PANEL_PARAM, "Size")
    panel.refreshUserParamsGUI()
    _panels.append(panel)
    return panel


def record(gui, NatronEngine, viewer="Viewer1", node="Dot1"):
    """Records GUI data of every kind with gui, a NatronGuiRecorder.ProjectGuiRecorder (not applied).

    The Viewer GAIN_ONLY_VIEWER, in the pane of viewer, gets only its gain: the rest is that of a new Viewer, its frame
    range that of the project. So does GROUP_VIEWER, a Viewer inside a group whose script name is viewer.
    """
    Orientation = NatronEngine.Natron.OrientationEnum
    window = gui.mainWindow(*MAIN_WINDOW)
    split = window.splitter(Orientation.eOrientationHorizontal, list(SPLIT_SIZES))
    split.pane("pane1", [viewer, GAIN_ONLY_VIEWER, GROUP_VIEWER_TAB], 0, True)
    right = split.splitter(Orientation.eOrientationVertical, [350, 350])
    right.pane("pane2", ["nodeGraph", "curveEditor"], 1)
    right.pane("pane3", ["properties"])
    floating = gui.floatingWindow(*FLOATING_WINDOW)
    floating.pane("pane4", ["dopeSheetEditor", "histogram1"])

    v = gui.viewer(viewer)
    v.setProjection(-10., -20., 0.5)
    v.setZoomedOrPannedSinceFit(True)
    v.setGain(2.)
    v.setGamma(1.5)
    v.setAutoContrastEnabled(True)
    v.setColorspace("Rec.709")
    v.setChannels(NatronEngine.Natron.DisplayChannelsEnum.eDisplayChannelsA)
    v.setLayer("Color.RGBA")
    v.setAlphaChannel("Color.A")
    v.setCompositingOperator(NatronEngine.Natron.ViewerCompositingOperatorEnum.eViewerCompositingOperatorWipeUnder)
    v.setAInput(0)
    v.setBInput(0)
    v.setProxyModeEnabled(True)
    v.setProxyIndex(1)
    v.setCheckerboardEnabled(True)
    v.setUserRoIEnabled(True)
    v.setUserRoI(NatronEngine.RectD(*USER_ROI))
    v.setClipToProjectEnabled(False)
    v.setFullFrameProcessingEnabled(True)
    v.setFpsLocked(False)
    v.setFps(12.)
    v.setPaused(True, False)
    v.setFrameRange(5, 15)
    v.setLeftToolbarVisible(False)
    v.setRightToolbarVisible(False)
    v.setTopToolbarVisible(False)
    v.setPlayerVisible(False)
    v.setInfobarVisible(False)
    v.setTimelineVisible(False)
    gui.viewer(GAIN_ONLY_VIEWER).setGain(GAIN_ONLY_GAIN)
    gui.viewer(GROUP_VIEWER).setGain(GROUP_VIEWER_GAIN)

    gui.openPanel(node, True, True)
    gui.openPanel("Natron_Project_Settings_Panel")
    gui.histogram("histogram1")
    gui.setScriptEditorInput(SCRIPT_EDITOR_INPUT)
    panel = gui.pythonPanel(PANEL_LABEL, PANEL_FUNCTION, PANEL_USER_DATA)
    size = panel.param(PANEL_PARAM, "Double", 2)
    size.setValue(3., 0)
    size.setValueAtTime(5., 10., 1)
    size.setValueAtTime(7., 20., 1)
    return v


def _tree(element):
    """element as (tag, text) if it has no children, else (tag, [the trees of its children])."""
    children = list(element)
    if not children:
        return (element.tag, element.text or "")
    return (element.tag, [_tree(c) for c in children])


def _items(element):
    return [] if element is None else [i.text or "" for i in element.findall("item")]


def read(path):
    """The ProjectGui part of the text .ntp file path, as a dict.

    viewers: {fully qualified name (the script name at the top level): {field: text, or the tuple of the texts of its
    children}}, with "Gamma" for the second "Gain" field (the file names the gamma "Gain" too); layout: the tree of the
    Gui_Layout element; panes: {pane name: [the script names of its tabs]}; histograms, openedPanels,
    openedPanelsMinimized, openedPanelsHideUnmodified: lists of names; scriptEditorInput: text; pythonPanels: the trees
    of the panels.
    """
    root = ElementTree.parse(path).getroot()
    gui = root.find("ProjectGui")
    assert gui is not None, "%s has no ProjectGui part" % path
    viewers = {}
    for item in gui.find("ViewersData").findall("item"):
        fields = {}
        for field in item.find("second"):
            tag = "Gamma" if field.tag == "Gain" and "Gain" in fields else field.tag
            # the user RoI has its four coordinates
            children = list(field)
            fields[tag] = tuple(c.text or "" for c in children) if children else field.text or ""
        viewers[item.findtext("first")] = fields
    panels = []
    after = False
    for child in gui:
        if child.tag == "NumPyPanels":
            after = True
        elif after and child.tag == "item":
            panels.append(_tree(child))
    # the tabs of each pane of the layout
    panes = {}
    for element in gui.find("Gui_Layout").iter():
        if element.find("Tabs") is not None and element.find("Name") is not None:
            panes[element.findtext("Name")] = _items(element.find("Tabs"))
    return {
        "viewers": viewers,
        "layout": _tree(gui.find("Gui_Layout")),
        "panes": panes,
        "histograms": _items(gui.find("Histograms")),
        "openedPanels": _items(gui.find("OpenedPanels")),
        "openedPanelsMinimized": _items(gui.find("OpenedPanelsMinimized")),
        "openedPanelsHideUnmodified": _items(gui.find("OpenedPanelsHideUnmodified")),
        "scriptEditorInput": gui.findtext("ScriptEditorInput") or "",
        "pythonPanels": panels,
    }


def _leaves(tree, prefix=""):
    """The (path, text) of the leaves of tree."""
    tag, value = tree
    path = prefix + "/" + tag
    if isinstance(value, list):
        out = []
        for child in value:
            out.extend(_leaves(child, path))
        return out
    return [(path, value)]


def _check(cond, message):
    if not cond:
        raise AssertionError(message)


def check_recorded(data, viewer="Viewer1", node="Dot1", exact_sizes=True):
    """Checks that data (read()) are the GUI data that record() recorded.

    With exact_sizes False (data restored by the GUI and saved back), the sizes of the splitters may differ from the
    recorded ones by a few pixels each (the GUI fits them to the window), and the windows by what the window system
    changes: their position and size are only checked to be on the screen. The projection of the viewer is the
    recorded one: the restored viewer keeps it at the size that the restored layout gives it.
    """
    v = data["viewers"].get(viewer)
    _check(v is not None, "no settings for %s: %r" % (viewer, sorted(data["viewers"])))
    expected = {
        "zoomLeft": -10., "zoomBottom": -20., "zoomFactor": 0.5, "ZoomOrPanSinceFit": 1, "Gain": 2., "Gamma": 1.5,
        "AutoContrast": 1, "ColorSpace": "Rec.709", "Channels": "A", "Layer": "Color.RGBA", "AlphaLayer": "Color.A",
        "CompositingOP": 1, "aInput": 0, "bInput": 0, "RenderScaleActivated": 1, "MipMapLevel": 2,
        "CheckerboardEnabled": 1, "UserRoIEnabled": 1, "ClippedToProject": 0, "fullFrame": 1, "Fps": 12.,
        "FpsLocked": 0, "isInputAPaused": 1, "isInputBPaused": 0, "LeftBound": 5, "RightBound": 15,
        "LeftToolbarVisible": 0, "RightToolbarVisible": 0, "TopToolbarVisible": 0, "PlayerVisible": 0,
        "InfobarVisible": 0, "TimelineVisible": 0,
    }
    for field, value in expected.items():
        _check(field in v, "the viewer settings have no %s: %r" % (field, sorted(v)))
        got = v[field]
        if isinstance(value, str):
            ok = got == value
        else:
            ok = abs(float(got) - value) < 1e-9
        _check(ok, "viewer %s: %r, recorded %r" % (field, got, value))
    v2 = data["viewers"].get(GAIN_ONLY_VIEWER)
    _check(v2 is not None, "no settings for %s: %r" % (GAIN_ONLY_VIEWER, sorted(data["viewers"])))
    for field, value in (("Gain", GAIN_ONLY_GAIN), ("LeftBound", PROJECT_FRAME_RANGE[0]),
                         ("RightBound", PROJECT_FRAME_RANGE[1]), ("Gamma", 1.), ("FpsLocked", 1), ("ClippedToProject", 1)):
        _check(abs(float(v2.get(field, "nan")) - value) < 1e-9, "%s %s: %r, expected %r" % (GAIN_ONLY_VIEWER, field, v2.get(field), value))
    v3 = data["viewers"].get(GROUP_VIEWER)
    _check(v3 is not None, "no settings for %s: %r" % (GROUP_VIEWER, sorted(data["viewers"])))
    _check(abs(float(v3.get("Gain", "nan")) - GROUP_VIEWER_GAIN) < 1e-9, "%s Gain: %r" % (GROUP_VIEWER, v3.get("Gain")))
    roi = v.get("UserRoI", ())
    _check(len(roi) == 4 and all(abs(float(a) - b) < 1e-9 for a, b in zip(roi, USER_ROI)),
           "viewer UserRoI: %r, recorded %r" % (roi, USER_ROI))
    _check(data["openedPanels"] == [node, "Natron_Project_Settings_Panel"], "open panels %r" % data["openedPanels"])
    _check(data["openedPanelsMinimized"] == [node], "minimized panels %r" % data["openedPanelsMinimized"])
    _check(data["openedPanelsHideUnmodified"] == [node], "hide-unmodified panels %r" % data["openedPanelsHideUnmodified"])
    _check(data["scriptEditorInput"] == SCRIPT_EDITOR_INPUT, "Script Editor input %r" % data["scriptEditorInput"])
    _check(data["histograms"] == ["histogram1"], "histograms %r" % data["histograms"])

    _check(len(data["pythonPanels"]) == 1, "%d Python panels" % len(data["pythonPanels"]))
    panel = dict((path.rsplit("/", 1)[-1], text) for path, text in _leaves(data["pythonPanels"][0]) if path.count("/") == 2)
    _check(panel.get("Label") == PANEL_LABEL and panel.get("PythonFunction") == PANEL_FUNCTION and
           panel.get("UserData") == PANEL_USER_DATA, "the Python panel %r" % panel)
    leaves = _leaves(data["pythonPanels"][0])
    texts = [text for path, text in leaves]
    _check(PANEL_PARAM in texts, "the Python panel has no parameter %s: %r" % (PANEL_PARAM, leaves))
    # the value of the first dimension, and the two keyframes (time, value) of the second
    numbers = []
    for text in texts:
        try:
            numbers.append(float(text))
        except ValueError:
            pass
    for value in (3., 10., 5., 20., 7.):
        _check(value in numbers, "the parameter of the Python panel lost the value %r: %r" % (value, leaves))

    layout = _leaves(data["layout"])
    names = [text for path, text in layout if path.endswith("/Name")]
    _check(sorted(names) == ["pane1", "pane2", "pane3", "pane4"], "the panes %r" % names)
    tabs = [text for path, text in layout if "/Tabs/" in path and path.endswith("/item")]
    for tab in (viewer, GAIN_ONLY_VIEWER, "nodeGraph", "curveEditor", "properties", "dopeSheetEditor", "histogram1"):
        _check(tab in tabs, "no tab %s in the layout: %r" % (tab, tabs))
    # each tab in its pane (the histogram in the floating window)
    for pane, pane_tabs in (("pane1", [viewer, GAIN_ONLY_VIEWER, GROUP_VIEWER_TAB]), ("pane2", ["nodeGraph", "curveEditor"]),
                            ("pane3", ["properties"]), ("pane4", ["dopeSheetEditor", "histogram1"])):
        for tab in pane_tabs:
            _check(tab in data["panes"].get(pane, []), "the tab %s is not in %s: %r" % (tab, pane, data["panes"]))
    sizes = [text for path, text in layout if path.endswith("/Sizes")]
    _check(len(sizes) == 2, "the splitters %r" % sizes)
    if exact_sizes:
        _check(sizes == ["%d %d" % SPLIT_SIZES, "350 350"], "the splitter sizes %r" % sizes)
    else:
        a, b = (int(s) for s in sizes[0].split())
        _check(abs(a / float(a + b) - SPLIT_SIZES[0] / float(sum(SPLIT_SIZES))) < 0.02, "the first splitter sizes %r" % sizes[0])
    orientations = [text for path, text in layout if path.endswith("/Orientation")]
    _check(orientations == ["1", "2"], "the splitter orientations %r" % orientations)
    windows = [text for path, text in layout if path.endswith("/MainWindow")]
    _check(windows == ["1", "0"], "the windows (main window first) %r" % windows)
    geometry = [int(text) for path, text in layout if path.rsplit("/", 1)[-1] in ("x", "y", "w", "h")]
    if exact_sizes:
        _check(geometry == list(MAIN_WINDOW) + list(FLOATING_WINDOW), "the window geometries %r" % geometry)
    else:
        _check(len(geometry) == 8 and all(g >= 0 for g in geometry), "the window geometries %r" % geometry)
