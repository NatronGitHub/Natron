# Creates ParamNamedAfterMethod-2.5.ntp, a project saved by Natron 2.5.0 with a user parameter named after a method of
# Effect, which Natron 2.5 allowed: Tests/KnobRename_Test.cpp loads it (built-in nodes only). The parameter getParam
# of Group1 has a value, and a parameter of Dot1 has an expression that reads it by name. The expression of its own
# that the script gives getParam fails in Natron 2.5, which saves none (it prints 0 for its value): the function of an
# expression went into the attribute app1.Group1.getParam, which is the method.
# Run it with the official Natron 2.5.0 release, from this directory:
#   NatronRenderer --no-settings -t ParamNamedAfterMethod-2.5.py
import os
import sys
a = app1
g = a.createNode('fr.inria.built-in.Group')
g.setScriptName('Group1')
p = g.createDouble2DParam('getParam', 'Get')
p.setValue(3., 0)
p.setExpression('thisNode.getParam("getParam").getValue(0) * 2', False, 1)
g.refreshUserParamsGUI()
d = a.createNode('fr.inria.built-in.Dot')
d.setScriptName('Dot1')
r = d.createDoubleParam('reader', 'Reader')
r.setExpression('Group1.getParam("getParam").getValue(0) + 1', False, 0)
d.refreshUserParamsGUI()
# Natron 2.5 keeps the method: the parameter has no attribute
print("method:", callable(g.getParam), "values:", g.getParam('getParam').getValue(0), g.getParam('getParam').getValue(1),
      r.getValue())
print("saved:", a.saveProjectAs(os.path.join(os.getcwd(), 'ParamNamedAfterMethod-2.5.ntp')))
# quit without the clean-up: NatronRenderer 2.5 may crash on exit
sys.stdout.flush()
os._exit(0)
