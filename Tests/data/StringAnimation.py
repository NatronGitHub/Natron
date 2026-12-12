# Creates the project of an animated String param that Tests/ProjectFileFormat_Test.cpp loads (built-in nodes only):
# StringAnimation-2.6.ntp with a build of RB-2.6 from before the keyframe strings (KnobSerialization 15), whose String
# params save their keyframes by integer time ("StringsAnimation"). The keyframe at 3 is inserted between the others
# (the curve values of older versions were wrong then, #1290), the one at 12.5 has a fractional time. Run it from this
# directory:
#   NATRON_TEST_PROJECT=StringAnimation-2.6.ntp NatronRenderer --no-settings -t StringAnimation.py
# (StringAnimation-2.5.ntp is ProjectFileFormat-2.5.ntp with its param myString animated by hand with the same
# keyframes, in the layout that Natron 2.5 writes; its curve values are the stale indices of older versions. Run this
# script with Natron 2.5 to make it again.)
import os
import sys

import NatronEngine

a = app1
d = a.createNode('fr.inria.built-in.Dot')
d.setScriptName('Dot1')
s = d.createStringParam('myString', 'My string')
s.setValueAtTime('a', 1)
s.setValueAtTime('b', 5)
s.setValueAtTime('c <&>', 12.5)
s.setValueAtTime('d', 3)
d.refreshUserParamsGUI()
path = os.path.join(os.getcwd(), os.environ['NATRON_TEST_PROJECT'])
# a text project (Natron 2.6 saves binary projects by default; Natron 2.5 only text ones)
formats = getattr(NatronEngine.Natron, 'ProjectFileFormatEnum', None)
print("saved:", a.saveProjectAs(path, formats.eProjectFileFormatText) if formats else a.saveProjectAs(path))
sys.stdout.flush()
os._exit(0)
