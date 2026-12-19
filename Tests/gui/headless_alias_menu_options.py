"""A menu of a Group made the alias of a node's menu keeps its option when the node's options change (#2542).

The ZMask and ZRemap PyPlugs create their Output Layer, a menu of the Group, with its default (1) and no options,
then make it the alias of the layer menu of their Invert node, which has no options yet either: the node gets its
layers afterwards, and the alias gets them from it. The menu had no active option: when the node refreshed its layers
(an input connected), the menu kept the index, which then selected another layer (StereoDisparityRight instead of
StereoDisparityLeft). Built-in nodes only: a Dot's user menu stands for the layer menu, and ChoiceParam.setOptions()
for the layers that the node gets, then for the refresh, which puts the selected option last, as the layer refresh
did. Two cases: the node's menu has its options when the alias is made, and it gets them afterwards, as in the PyPlugs.
"""
import natronheadless

OPTIONS = [("colour", ""), ("left", ""), ("right", ""), ("back", ""), ("forward", "")]
REFRESHED = [("colour", ""), ("right", ""), ("back", ""), ("forward", ""), ("left", "")]


def check_refresh(output, layer, case):
    for param in (output, layer):
        natronheadless.check(param.getValueID() == "left", "%s: %s is %r before the refresh"
                             % (case, param.getScriptName(), param.getValueID()))
    layer.setOptions(REFRESHED)
    for param in (output, layer):
        natronheadless.check(param.getValueID() == "left", "%s: %s is %r after the refresh, expected 'left'"
                             % (case, param.getScriptName(), param.getValueID()))
        natronheadless.check(param.getValue() == 4, "%s: %s is %d after the refresh, expected 4"
                             % (case, param.getScriptName(), param.getValue()))


def make(app, name):
    group = app.createNode("fr.inria.built-in.Group")
    natronheadless.check(group is not None, "createNode(Group) failed")
    group.setScriptName(name)
    output = group.createChoiceParam("outputLayer", "Output Layer")
    output.setDefaultValue(1)
    output.restoreDefaultValue()
    dot = app.createNode("fr.inria.built-in.Dot", -1, group)
    return output, dot.createChoiceParam("channels", "Layer")


def main(app):
    # the node's menu has its options, set to the option at index 1, when the alias is made
    output, layer = make(app, "WithOptions")
    layer.setOptions(OPTIONS)
    layer.set("left")
    natronheadless.check(output.setAsAlias(layer), "setAsAlias() failed")
    check_refresh(output, layer, "options before the alias")
    # the node's menu gets its options after the alias is made, as the Invert node of the PyPlugs
    output, layer = make(app, "WithoutOptions")
    natronheadless.check(output.setAsAlias(layer), "setAsAlias() failed")
    layer.setOptions(OPTIONS)
    check_refresh(output, layer, "options after the alias")


natronheadless.run(main)
