# Creates RotoFeather-2.5.ntp, a project with the Natron 2.5 feather that Tests/RotoRender_Test.cpp loads (#2394): a
# Roto node with the 300 px square (100, 100) to (400, 400), its feather points pulled 50 px outward, feather distance
# 0 and fall-off 1. Run it with the official Natron 2.5.0 release, from this directory, then save the project in the
# text format:
#   NatronRenderer --no-settings -t RotoFeather-2.5.py
# The committed file was saved by RB-2.6 before the Fall-off curve parameter, in the text format, and then edited:
# its header says 2.5.0 (version, git branch and commit) and its project paths are neutral. It has the selection that
# 2.5.0 writes (2.5.0's Roto.createBezier() selects the new shape; RB-2.6's doesn't since #2389). The Project
# and Roto serialization versions are those of 2.5.0, but the node and knob serializations are RB-2.6's, which 2.5.0
# never wrote. Until a file that 2.5.0 writes replaces it, it tests the version rule, not the reading of 2.5.0 files.
import os
a = app1
roto = a.createNode('fr.inria.built-in.Roto')
roto.setScriptName('Roto1')
context = roto.getRotoContext()
square = [(100., 400.), (400., 400.), (400., 100.), (100., 100.)]
feather = [(50., 450.), (450., 450.), (450., 50.), (50., 50.)]
bezier = context.createBezier(square[0][0], square[0][1], 1)
for x, y in square[1:]:
    bezier.addControlPoint(x, y)
bezier.setCurveFinished(True)
for i, (x, y) in enumerate(feather):
    bezier.setFeatherPointAtIndex(i, 1, x, y, x, y, x, y)
# Natron 2.5 renders and saves the values of the panel of the node for the selected shape (the new one)
for holder in (roto, bezier):
    holder.getParam('feather').set(0.)
    holder.getParam('featherFallOff').set(1.)
a.saveProjectAs(os.path.join(os.getcwd(), 'RotoFeather-2.5.ntp'))
