# Creates Callbacks-2.5.ntp, a project saved by Natron 2.5.0 whose callbacks are expressions that give a function
# (handlers['...']), which Natron 2.5 ran, and whose Tracker has a track named with a Python keyword, which Natron 2.5
# allowed: Tests/gui/headless_callbacks_natron25.py and headless_track_names_not_code.py load it (built-in nodes
# only). Run it with the official Natron 2.5.0 release, from this directory:
#   NatronRenderer --no-settings -t Callbacks-2.5.py
import os, sys
a = app1
g = a.createNode('fr.inria.built-in.Group')
g.setScriptName('CallbackGroup')
g.createIntParam('myInt', 'My int')
g.refreshUserParamsGUI()
t = a.createNode('fr.inria.built-in.Tracker')
t.setScriptName('Tracker1')
tracks = t.getTrackerContext()
tracks.createTrack().setScriptName('track1')
# a keyword: Natron 2.5 kept it (its Python variable is a SyntaxError)
tracks.createTrack().setScriptName('if')
# the callbacks last: handlers is not defined here
a.getProjectParam('afterProjectLoad').setValue("handlers['afterProjectLoad']")
a.getProjectParam('afterNodeCreated').setValue("handlers['projectAfterNodeCreated']")
g.getParam('afterNodeCreated').setValue("handlers['groupAfterNodeCreated']")
g.getParam('onParamChanged').setValue("handlers['onParamChanged']")
print("saved:", a.saveProjectAs(os.path.join(os.getcwd(), 'Callbacks-2.5.ntp')))
# quit without the clean-up: NatronRenderer 2.5 may crash on exit
sys.stdout.flush()
os._exit(0)
