# The warning next to the RGBA checkboxes (A checked, an RGB channel unchecked, premultiplied output) is not shown
# while the plug-in greys out A: a colour corrector greys out A when its (Un)premult option leaves the alpha
# unchanged, so the unchecked RGB channels stay consistent with it. The warning follows the state that the node's own
# plug-in set for A, when the plug-in changes it. net.natron.test.PremultCheckboxes
# (Tests/OfxTestPlugin/NatronTestPluginPremultCheckboxes.cpp) greys out A while its "premult" checkbox is checked.
# Natron also greys out a linked parameter, although the node processes its alpha: on a node whose premult and A are
# linked to another node's (as a clone's are), the warning follows its own premult, which is linked; on a node whose A
# alone is linked, it follows its own premult, not the other node's. After an unlink, the warning is the same. The
# warning exists only in the GUI, hence a GUI test.
import NatronEngine
from natrontest import *

PREMULT = "net.natron.test.PremultCheckboxes"
require_plugin(PREMULT)
WARNING_HINT = "The alpha checkbox is checked"

source = app.createNode(PREMULT)
node = app.createNode(PREMULT)
check(source is not None and node is not None, "createNode(%s) failed" % PREMULT)
check(node.connectInput(0, source), "cannot connect %s to %s" % (source.getScriptName(), node.getScriptName()))
wait_idle()


def premult_warning(effect):
    found = [p for p in effect.getParams()
             if isinstance(p, NatronEngine.StringParam) and p.getHelp().startswith(WARNING_HINT)]
    check(len(found) == 1, "%d premult warnings on %s" % (len(found), effect.getScriptName()))
    return found[0]


def expect(visible, state, shown_by=None):
    wait_idle()
    shown = (shown_by or warning).getIsVisible()
    check(shown == visible, "%s: the warning is %s" % (state, "shown" if shown else "hidden"))


warning = premult_warning(node)
red = node.getParam("NatronOfxParamProcessR")
alpha = node.getParam("NatronOfxParamProcessA")
premult = node.getParam("premult")

expect(False, "R, G, B and A checked")
red.setValue(False)
check(alpha.getIsEnabled(), "A is greyed out with premult unchecked")
expect(True, "R unchecked, A checked")
premult.setValue(True)
check(not alpha.getIsEnabled(), "A is not greyed out with premult checked")
expect(False, "R unchecked, A checked and greyed out")
premult.setValue(False)
check(alpha.getIsEnabled(), "A is still greyed out after premult was unchecked")
expect(True, "R unchecked, A checked and enabled again")

# a node whose premult and A are linked to those of node, as a clone's are: the warning follows its own premult, linked to
# node's (its plug-in greys out its own A)
linked = app.createNode(PREMULT)
check(linked.connectInput(0, source), "cannot connect %s to %s" % (source.getScriptName(), linked.getScriptName()))
linked.getParam("NatronOfxParamProcessR").setValue(False)
check(linked.getParam("premult").slaveTo(premult, 0, 0), "cannot link the premult checkboxes")
check(linked.getParam("NatronOfxParamProcessA").slaveTo(alpha, 0, 0), "cannot link the A checkboxes")
linked_warning = premult_warning(linked)
expect(True, "linked: R unchecked, A checked and linked to an enabled A", linked_warning)
premult.setValue(True)
expect(False, "linked: R unchecked, A linked to a greyed-out A", linked_warning)
premult.setValue(False)
expect(True, "linked: R unchecked, A linked to an A enabled again", linked_warning)

# a node whose A alone is linked to node's A (its premult is not linked): the warning follows its own premult, not
# node's, which changes nothing for it; after the unlink, the same
alone = app.createNode(PREMULT)
check(alone.connectInput(0, source), "cannot connect %s to %s" % (source.getScriptName(), alone.getScriptName()))
alone.getParam("NatronOfxParamProcessR").setValue(False)
alone_alpha = alone.getParam("NatronOfxParamProcessA")
alone_premult = alone.getParam("premult")
check(alone_alpha.slaveTo(alpha, 0, 0), "cannot link the A checkboxes")
alone_warning = premult_warning(alone)
expect(True, "A alone linked, own premult unchecked: linked to an enabled A", alone_warning)
premult.setValue(True)
expect(True, "A alone linked, own premult unchecked: linked to a greyed-out A", alone_warning)
premult.setValue(False)
expect(True, "A alone linked, own premult unchecked: linked to an A enabled again", alone_warning)
alone_premult.setValue(True)
expect(False, "A alone linked, own premult checked", alone_warning)
alone_premult.setValue(False)
check(not alone_alpha.getIsEnabled(), "the plug-in made a linked A editable")
expect(True, "A alone linked, own premult unchecked again", alone_warning)
alone_alpha.unslave(0)
check(alone_alpha.getIsEnabled(), "A is still greyed out after the unlink")
expect(True, "A unlinked, enabled", alone_warning)
alone_premult.setValue(True)
expect(False, "A unlinked, greyed out by its own premult", alone_warning)

# linked and unlinked while its own premult is checked: A stays greyed out, and the warning hidden
check(alone_alpha.slaveTo(alpha, 0, 0), "cannot link the A checkboxes again")
alone_alpha.unslave(0)
check(not alone_alpha.getIsEnabled(), "the unlink enabled A, which the plug-in greyed out")
expect(False, "A unlinked while greyed out by its own premult", alone_warning)
