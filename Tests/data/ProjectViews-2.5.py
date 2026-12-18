# Creates ProjectViews-2.5.ntp, the text project saved by Natron 2.5.0 that Tests/gui/headless_project_views_2_5.py
# loads (built-in nodes only): three views in a custom order, a custom default layer, and a JoinViews node with a Dot
# on the input of each view. Run it with the official Natron 2.5.0 release, from this directory:
#   NatronRenderer --no-settings -t ProjectViews-2.5.py
import NatronEngine

a = app1
a.getProjectParam("viewsList").setValue("<Name>Right</Name><Name>Center</Name><Name>Left</Name>")
a.addProjectLayer(NatronEngine.ImageLayer("Custom", "XY", ["X", "Y"]))
j = a.createNode("fr.inria.built-in.JoinViews")
j.setScriptName("JoinViews1")
for i in range(j.getMaxInputCount()):
    d = a.createNode("fr.inria.built-in.Dot")
    d.setScriptName("Dot" + j.getInputLabel(i))
    j.connectInput(i, d)
a.saveProjectAs("ProjectViews-2.5.ntp")
print("SAVED")
