"""NatronGuiRecorder in the GUI: the GUI data that a script records and applies are restored as from a .ntp file (the
window layout with its splitters and floating window, the settings of a Viewer, the open settings panels, a histogram,
the Script Editor input, a Python panel and its animated parameter), and a .ntp save keeps them. A Viewer recorded with
its gain only gets the frame range of the project, and a zoom set on it before its tab is first shown stays. GUI data
are applied once per project. The .ntp file, opened in a new window and saved at once, keeps them too. A Dot, which has
no settings panel, recorded as an open, minimized and hide-unmodified panel, is skipped. A Viewer inside a group gets
its own settings, not those of the Viewer of the same script name at the top level. A histogram saved under the name of
another tab gets a name of its own. The Python panel has a label that is not its script name, and that is the script
name of another panel: the GUI finds it by its label, the name that the .ntp files save.
"""
import os
import re
import shutil
import sys
import tempfile
import traceback

import NatronEngine
import NatronGui
import NatronGuiRecorder
from natrontest import *

import natronguidata

# the GUI calls the function of a Python panel from the __main__ module
import __main__

require_plugin(GENERATOR)
# the layout of a project is restored only with this preference on, as from a .ntp file (the test mode keeps no
# settings)
natron.getSettings().getParam("loadProjectWorkspace").setValue(True)


def createRecorderTestPanel():
    """The function of the recorded Python panel: GUI restores the panel by calling it."""
    global restored_panel
    try:
        # in the app that the GUI sets as app
        restored_panel = natronguidata.create_panel(NatronGui, __main__.app)
    except Exception:
        # (the GUI writes the error to the Script Editor of that app only)
        traceback.print_exc(file=sys.__stderr__)
        raise


__main__.createRecorderTestPanel = createRecorderTestPanel
restored_panel = None

viewer = viewer_node(app)
gen = app.createNode(GENERATOR)
viewer.connectInput(0, gen)
viewer2 = app.createNode("fr.inria.built-in.Viewer")
check(viewer2.getScriptName() == natronguidata.GAIN_ONLY_VIEWER, "the second Viewer is %s" % viewer2.getScriptName())
viewer2.connectInput(0, gen)
# a Viewer inside a group, of the same script name as the Viewer at the top level
group = app.createNode("fr.inria.built-in.Group")
inner = app.createNode("fr.inria.built-in.Viewer", -1, group)
check(group.getScriptName() + "." + inner.getScriptName() == natronguidata.GROUP_VIEWER,
      "the Viewer in the group is %s.%s" % (group.getScriptName(), inner.getScriptName()))
# a node without a settings panel
dot = app.createNode("fr.inria.built-in.Dot")
check(dot.getScriptName() == "Dot1", "the Dot is %s" % dot.getScriptName())
app.getProjectParam("frameRange").set(*natronguidata.PROJECT_FRAME_RANGE)
wait_idle()

gui = NatronGuiRecorder.ProjectGuiRecorder()
natronguidata.record(gui, NatronEngine, node=gen.getScriptName())
# the Dot has no panel to open, minimize or show unmodified: the GUI skips it (and saves no panel for it)
gui.openPanel("Dot1", True, True)
decoy = natronguidata.create_decoy_panel(NatronGui, app)
gui.apply(app)
wait_idle()
# once per project
try:
    NatronGuiRecorder.ProjectGuiRecorder().apply(app)
    check(False, "a second recorder applied GUI data to the project")
except RuntimeError:
    pass

# the Viewer has the recorded settings
v = app.getViewer("Viewer1")
check_close(v.getGain(), 2., 1e-9, "the gain")
check_close(v.getGamma(), 1.5, 1e-9, "the gamma")
check(v.getColorspace() == "Rec.709", "the colorspace %r" % v.getColorspace())
check(v.isCheckerboardEnabled() and v.isUserRoIEnabled() and not v.isClipToProjectEnabled(), "the viewer switches")
check(not v.isTimelineVisible() and not v.isPlayerVisible(), "the timeline and the player are shown")
check(v.isPaused(0) and not v.isPaused(1), "paused %r %r" % (v.isPaused(0), v.isPaused(1)))
check(v.getChannels() == NatronEngine.Natron.DisplayChannelsEnum.eDisplayChannelsA, "the channels %r" % v.getChannels())
# (the render that the restored settings start doesn't fit the image again: the Viewer was zoomed)
check_close(v.getZoom(), 0.5, 1e-9, "the zoom")
# the Viewer inside the group has its own settings (the GUI data name it by its fully qualified name)
check_close(app.getViewer(natronguidata.GROUP_VIEWER).getGain(), natronguidata.GROUP_VIEWER_GAIN, 1e-9, "the gain of %s" % natronguidata.GROUP_VIEWER)
# the Viewer recorded with its gain only has the frame range of the project
v2 = app.getViewer(natronguidata.GAIN_ONLY_VIEWER)
check_close(v2.getGain(), natronguidata.GAIN_ONLY_GAIN, 1e-9, "the gain of %s" % natronguidata.GAIN_ONLY_VIEWER)
check(v2.getFrameRange() == natronguidata.PROJECT_FRAME_RANGE, "the frame range of %s: %r" % (natronguidata.GAIN_ONLY_VIEWER, v2.getFrameRange()))

# the panes, their splitters and the floating window
pane1, pane4 = app.getTabWidget("pane1"), app.getTabWidget("pane4")
check(pane1 is not None and pane4 is not None, "the recorded panes are not open")
check(pane4.isFloating() and not pane1.isFloating(), "pane4 is not floating, or pane1 is")
check(app.getTabWidget("pane2").getCurrentIndex() == 1, "the current tab of pane2")
check(pane1.getSplitterOrientation() == NatronEngine.Natron.OrientationEnum.eOrientationHorizontal, "the splitter of pane1")

# the Python panel and its animated parameter, found by its label, not the panel whose script name is that label
check(restored_panel is not None, "the Python panel was not created")
size = restored_panel.getParam(natronguidata.PANEL_PARAM)
check_close(size.getValue(0), 3., 1e-9, "the first dimension of the panel's parameter")
check_close(size.getValueAtTime(10., 1), 5., 1e-9, "the keyframe at 10")
check_close(size.getValueAtTime(20., 1), 7., 1e-9, "the keyframe at 20")
check(restored_panel.user_data == natronguidata.PANEL_USER_DATA, "the user data of the panel %r" % restored_panel.user_data)
check(decoy.getParam(natronguidata.PANEL_PARAM).getValue(0) == 0., "the panel whose script name is the label got the data")

# saved, the GUI data are those recorded
folder = tempfile.mkdtemp(prefix="natron-test-gui-recorder-")
path = os.path.join(folder, "restored.ntp")
check(app.saveProjectAs(path, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText), "the save failed")
natronguidata.check_recorded(natronguidata.read(path), node=gen.getScriptName(), exact_sizes=False)

# the .ntp file, opened (in a new window: the project has nodes) and saved at once, keeps them; a copy, since
# loadProject() of the open project only shows it
copy = os.path.join(folder, "copy.ntp")
shutil.copyfile(path, copy)
restored_panel = None
loaded = app.loadProject(copy)
wait_idle()
check(loaded is not None and loaded.getAppID() != app.getAppID(), "%s was not opened in a new window" % copy)
check(restored_panel is not None, "the Python panel was not created from the .ntp file")
back = os.path.join(folder, "back.ntp")
check(loaded.saveProjectAs(back, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText), "the second save failed")
natronguidata.check_recorded(natronguidata.read(back), node=gen.getScriptName(), exact_sizes=False)

# a zoom set after the restore on a Viewer that was never shown (behind another tab) stays when its tab is shown
loaded_gui = natron.getGuiInstance(loaded.getAppID())
hidden = loaded_gui.getViewer(natronguidata.GAIN_ONLY_VIEWER)
hidden.setZoom(0.25)
pane1 = loaded_gui.getTabWidget("pane1")
for index in range(pane1.count()):
    pane1.setCurrentIndex(index)
    wait_idle()
check_close(hidden.getZoom(), 0.25, 1e-9, "the zoom of %s, set before its tab was shown" % natronguidata.GAIN_ONLY_VIEWER)


# a histogram saved under the name of another tab (a .ntp file edited by hand) gets a name of its own
with open(back, encoding="utf-8") as f:
    text = f.read()
histograms = re.search(r"(<Histograms[^>]*>\s*<count>)(\d+)(</count>.*?)(</Histograms>)", text, re.S)
check(histograms is not None, "%s has no histograms" % back)
text = (text[:histograms.start()] + histograms.group(1) + str(int(histograms.group(2)) + 1) + histograms.group(3) +
        "<item>Viewer1</item>\n" + histograms.group(4) + text[histograms.end():])
renamed = os.path.join(folder, "histogram_named_viewer1.ntp")
with open(renamed, "w", encoding="utf-8") as f:
    f.write(text)
loaded2 = app.loadProject(renamed)
wait_idle()
check(loaded2 is not None and loaded2.getAppID() not in (app.getAppID(), loaded.getAppID()), "%s was not opened" % renamed)
renamed_back = os.path.join(folder, "histogram_named_viewer1_back.ntp")
check(loaded2.saveProjectAs(renamed_back, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText), "the third save failed")
saved = natronguidata.read(renamed_back)
check(saved["histograms"] == ["histogram1", "histogram2"], "the histograms %r" % saved["histograms"])
check(any("histogram2" in tabs for tabs in saved["panes"].values()), "histogram2 is in no pane: %r" % saved["panes"])
print("the restored GUI data are saved, and kept by the .ntp file: %s" % folder)
