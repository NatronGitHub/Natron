"""A menu reset in a render callback forgets its missing option before the project is saved.

A menu whose option is no longer among its options shows it as missing, and the project saves it, so that the option
is selected again if it comes back. Resetting the menu to its default forgets it. A reset in a render callback
(afterFrameRender, on a render thread) forgets it on the main thread, with the changes that the render posts there:
NatronRenderer runs no event loop, so before, App.saveProject() after App.render() saved the missing option again.

Skipped without openfx-misc's CheckerBoard and openfx-io's WriteOIIO, or without OCIO.
"""
import os
import tempfile

import NatronEngine
import natronheadless

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
WRITER = "fr.inria.openfx.WriteOIIO"
GROUP = "fr.inria.built-in.Group"
MISSING = "goneOption"  # the ID of the option that disappears


def reset_in_callback(frame, thisNode, app):
    """afterFrameRender: resets the menu, which shows the missing option."""
    del frame, thisNode  # unused
    app.getNode("MenuHolder").getParam("menu").restoreDefaultValue()


def saved_text(app, path):
    """Saves the project as text (the XML format) to path, and returns what it wrote."""
    text_format = NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText
    natronheadless.check(app.saveProjectAs(path, text_format), "could not save " + path)
    with open(path, encoding="utf-8") as f:
        return f.read()


def main(app):
    natronheadless.require_plugins(CHECKERBOARD, WRITER)
    app.addFormat("resetMissing 32x32 1")
    app.getProjectParam("outputFormat").set("resetMissing")
    source = app.createNode(CHECKERBOARD)
    # the menu is on a node that the render doesn't render: the reset is set at once on the render thread
    holder = app.createNode(GROUP)
    natronheadless.check(holder.setScriptName("MenuHolder"))
    menu = holder.createChoiceParam("menu", "Menu")
    menu.setOptions([("a", ""), ("b", ""), (MISSING, "")])
    menu.setDefaultValue(2)
    menu.set(1)
    menu.set(2)
    holder.refreshUserParamsGUI()
    menu.setOptions([("a", ""), ("b", ""), ("d", "")])  # the option is missing, at the index of the default
    natronheadless.check(menu.getValue() == 2, menu.getValue())
    import __main__

    __main__.resetInCallback = reset_in_callback
    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        before = saved_text(app, os.path.join(outdir, "before.ntp"))
        natronheadless.check(MISSING in before, "the missing option is not saved before the reset")
        writer = app.createWriter(os.path.join(outdir, "reset.####.pfm"))
        natronheadless.check(writer is not None, "createWriter() failed")
        natronheadless.check(writer.connectInput(0, source))
        writer.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
        writer.getParam("formatType").set("project")
        writer.getParam("afterFrameRender").set("resetInCallback")
        app.render(writer, 1, 1)
        natronheadless.check_rendered(os.path.join(outdir, "reset.0001.pfm"))
        # no App.waitForRenders(): the main thread runs no event in between
        after = saved_text(app, os.path.join(outdir, "after.ntp"))
        natronheadless.check(MISSING not in after, "the project saved after the reset still names the missing option")
        natronheadless.check(menu.getValue() == 2, menu.getValue())


natronheadless.run(main)
