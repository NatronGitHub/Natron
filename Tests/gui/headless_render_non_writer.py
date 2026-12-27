"""app.render() renders only a writer, with one task as with a list of tasks.

app.render(effect, first, last) took any node whose effect can drive a render, an OpenFX filter included: a Grade
"rendered" its frames, printed the progress of a render and wrote nothing. The list form, app.render([(effect, first,
last)]), refused it with "Invalid write node", as the command line refuses a node that is not an output. Both forms
now go through the same checks: for a Grade, each prints "Invalid write node", starts no render and writes nothing
(the render engine of the Grade never starts: app.waitForRenders() has nothing to wait for). The Output node of a
group, which has a render engine but writes nothing, is refused the same way: before, app.render(output, first, last)
"rendered" it, as it did the Grade. A writer is still rendered by both forms. (A Viewer can't be created in
NatronRenderer: gui.render_non_writer checks it in the GUI.)

Skipped when openfx-misc's CheckerBoard or Grade, or openfx-io's WriteOIIO, are not installed, or without OCIO.
"""
import os
import tempfile

import natronheadless
from natronheadless import check

CHECKERBOARD = "net.sf.openfx.CheckerBoardPlugin"
GRADE = "net.sf.openfx.GradePlugin"
WRITER = "fr.inria.openfx.WriteOIIO"
REFUSED = "Invalid write node"
STARTED = "Rendering started"  # the progress that NatronRenderer prints when a render starts


def main(app):
    natronheadless.require_plugins(CHECKERBOARD, GRADE, WRITER)
    app.addFormat("nonWriter 16x16 1")
    app.getProjectParam("outputFormat").set("nonWriter")
    source = app.createNode(CHECKERBOARD)
    grade = app.createNode(GRADE)
    check(grade is not None and grade.connectInput(0, source))
    group = app.createNode("fr.inria.built-in.Group")
    check(group is not None, "createNode(Group) failed")
    outputs = [n for n in group.getChildren() if n.getPluginID() == "fr.inria.built-in.Output"]
    check(len(outputs) == 1, "the group has no Output node: %r" % group.getChildren())
    output_node = outputs[0]
    calls = (("app.render(grade, 1, 2)", lambda: app.render(grade, 1, 2)),
             ("app.render(grade, 1, 2, 1, 0.5)", lambda: app.render(grade, 1, 2, 1, 0.5)),
             ("app.render([(grade, 1, 2)])", lambda: app.render([(grade, 1, 2)])),
             ("app.render(group Output, 1, 2)", lambda: app.render(output_node, 1, 2)),
             ("app.render([(group Output, 1, 2)])", lambda: app.render([(output_node, 1, 2)])))
    for name, call in calls:
        result, output = natronheadless.output_of(call)
        check(result is None, "%s returned %r" % (name, result))
        check(REFUSED in output, "%s didn't print %r: %r" % (name, REFUSED, output))
        check(STARTED not in output, "%s started a render: %r" % (name, output))
        check(app.waitForRenders(5.), "%s: a render is still running" % name)

    with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as outdir:
        writer = app.createWriter(os.path.join(outdir, "single.####.pfm"))
        check(writer is not None, "createWriter() failed")
        check(writer.connectInput(0, grade))
        writer.getParam("outputComponents").set("RGB")  # (a PFM has no alpha)
        writer.getParam("formatType").set("project")
        _, output = natronheadless.output_of(lambda: app.render(writer, 1, 1))
        check(REFUSED not in output, "app.render(writer, 1, 1) refused the writer: %r" % output)
        natronheadless.check_rendered(os.path.join(outdir, "single.0001.pfm"))
        writer.getParam("filename").set(os.path.join(outdir, "list.####.pfm"))
        _, output = natronheadless.output_of(lambda: app.render([(writer, 1, 1)]))
        check(REFUSED not in output, "app.render([(writer, 1, 1)]) refused the writer: %r" % output)
        natronheadless.check_rendered(os.path.join(outdir, "list.0001.pfm"))
        check(sorted(os.listdir(outdir)) == ["list.0001.pfm", "single.0001.pfm"], os.listdir(outdir))


natronheadless.run(main)
