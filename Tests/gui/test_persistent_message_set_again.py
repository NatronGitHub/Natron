# A persistent message that another thread sets as soon as the message of a node is cleared stays, and the clear
# doesn't fail its check. openfx-io's OpenColorIO plug-ins clear their message when told of a parameter change, on
# the main thread, while one of their renders may set "Invalid OCIO config" (it happened while a PyPlug was created,
# in gui.load_report_ocio): EffectInstance::clearPersistentMessage() then failed its assertion that the node had no
# message after the clear, which only holds if no other thread sets one. It now checks that the messages set before
# the clear are gone: the clear still has to reach the node whose message hasPersistentMessage() reads (the Read or
# Write node of a decoder or encoder). NatronGuiTest.clearPersistentMessageSetAgain() makes that interleaving
# deterministic: it sets the second message from the signal that the clear emits before it returns. It tells the fix
# apart only in a build with assertions (CI's Fast jobs): without them, the old code has no check, and the second
# message stays as well.
import NatronGuiTest
from natrontest import *

GENERATOR = "net.natron.test.Generator"
require_plugin(GENERATOR)

node = app.createNode(GENERATOR)
check(node is not None and node.setScriptName("Messages"), "cannot create a %s node" % GENERATOR)
wait_idle()
message = NatronGuiTest.clearPersistentMessageSetAgain("Messages", "set before the clear", "set after the clear")
check(message == "set after the clear", "the message of the node after the clear is %r" % message)
