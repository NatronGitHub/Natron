# Renders at a render scale in the GUI (#2413): GuiApp.renderBlocking() takes the render scale of App.render(), as an
# argument, a keyword argument and the fifth item of a task; and the Restart button of the Progress panel renders a
# task again at its own render scale (the scale used to be read from the render engine of this process, which a
# render in a separate process never uses).
# The test writer of Tests/OfxTestPlugin/NatronTestPluginScaledWriter.cpp writes the image it gets to a PGM file, whose
# size the test reads back: its File at scale 1, its Proxy File at another scale (an empty Proxy File fails such a
# render, renderBlocking() included). About 5 s.
import os
import shutil
import tempfile

import NatronGuiTest
from natrontest import *

WRITER = "net.natron.test.ScaledWriter"
require_plugin(GENERATOR)
require_plugin(WRITER)

tmpDir = tempfile.mkdtemp(prefix="natron-render-scale-restart-")


def pgm_size(path):
    """The (width, height) in the header of the PGM file path, or None if there is no such file."""
    try:
        with open(path, "rb") as f:
            header = f.read(64).split(b"\n")
    except OSError:
        return None
    if len(header) < 2 or header[0] != b"P5":
        return None
    width, height = header[1].split()
    return int(width), int(height)


def make_writer(name):
    """A Generator connected to a test writer named name, which writes to <tmpDir>/<name>.pgm, and at a scale other
    than 1 to <tmpDir>/<name>-proxy.pgm, for the Proxy Scale 0.5."""
    gen = app.createNode(GENERATOR)
    check(gen is not None, "createNode(%s) failed" % GENERATOR)
    writer = app.createNode(WRITER)
    check(writer is not None, "createNode(%s) failed" % WRITER)
    writer.setScriptName(name)
    writer.connectInput(0, gen)
    writer.getParam("filename").set(os.path.join(tmpDir, name + ".pgm"))
    writer.getParam("proxy").set(os.path.join(tmpDir, name + "-proxy.pgm"))
    writer.getParam("proxyScale").set(0.5)
    wait_idle(10)
    return writer


def wait_written(path, what):
    """Waits until the render that writes path has ended (a render process included); returns the size written."""
    check(wait_until(lambda: os.path.exists(path) and not NatronGuiTest.isRendering(), 90),
          "%s: %s was not written within 90 s" % (what, path))
    wait_idle(10)
    return pgm_size(path)


def remove(path):
    if os.path.exists(path):
        os.remove(path)


try:
    app.addFormat("ScaleTest 100x60 1")
    app.getProjectParam("outputFormat").set("ScaleTest")
    NatronGuiTest.setDialogAnswers(["discard"] * 3)  # "Save changes?" at exit

    # renderBlocking(): the render scale as an argument, a keyword argument and the fifth item of a task
    writer = make_writer("BlockingWriter")
    path = os.path.join(tmpDir, "BlockingWriter.pgm")
    proxyPath = os.path.join(tmpDir, "BlockingWriter-proxy.pgm")
    def at_quarter():
        """renderBlocking() at 0.25, whose Proxy Scale is set for it."""
        writer.getParam("proxyScale").set(0.25)
        app.renderBlocking(writer, 1, 1, renderScale=0.25)
        writer.getParam("proxyScale").set(0.5)

    for what, render, size, written, notWritten in [
            ("renderBlocking(writer, 1, 1)", lambda: app.renderBlocking(writer, 1, 1), (100, 60), path, proxyPath),
            ("renderBlocking(writer, 1, 1, 1, 0.5)", lambda: app.renderBlocking(writer, 1, 1, 1, 0.5), (50, 30),
             proxyPath, path),
            ("renderBlocking(writer, 1, 1, renderScale=0.25)",
             at_quarter, (25, 15), proxyPath, path),
            ("renderBlocking([(writer, 1, 1, 1, 0.5)])",
             lambda: app.renderBlocking([(writer, 1, 1, 1, 0.5)]), (50, 30), proxyPath, path)]:
        remove(path)
        remove(proxyPath)
        render()
        check(pgm_size(written) == size, "%s wrote %s, not %s" % (what, pgm_size(written), size))
        check(not os.path.exists(notWritten), "%s also wrote %s" % (what, notWritten))
    # an empty Proxy File fails the render at 0.5, which returns without writing anything: the writer refused it
    writer.getParam("proxy").set("")
    remove(path)
    proxyFailures = test_plugin_counter("ScaledWriter.proxyFailure.empty")
    app.renderBlocking(writer, 1, 1, 1, 0.5)
    check(test_plugin_counter("ScaledWriter.proxyFailure.empty") == proxyFailures + 1,
          "renderBlocking(writer, 1, 1, 1, 0.5) with an empty Proxy File was not refused by the writer")
    check(not os.path.exists(path), "renderBlocking(writer, 1, 1, 1, 0.5) with an empty Proxy File wrote the File")
    writer.getParam("proxy").set(proxyPath)
    raised = False
    try:
        app.renderBlocking(writer, 1, 1, 1, 0.3)
    except ValueError:
        raised = True
    check(raised, "renderBlocking(writer, 1, 1, 1, 0.3) did not raise ValueError")

    # the Restart button of a task rendered in this process, at 0.5
    writer = make_writer("LocalWriter")
    path = os.path.join(tmpDir, "LocalWriter-proxy.pgm")
    app.render(writer, 1, 1, 1, 0.5)
    check(wait_written(path, "app.render() at 0.5") == (50, 30), "app.render() at 0.5 wrote %s" % (pgm_size(path),))
    # the Task column of the Progress panel shows the file written: the Proxy File
    check(NatronGuiTest.renderTaskMessage("LocalWriter") == path,
          "the task of app.render() at 0.5 shows %r, not %r" % (NatronGuiTest.renderTaskMessage("LocalWriter"), path))
    remove(path)
    NatronGuiTest.restartRenderTask("LocalWriter")
    check(wait_written(path, "the restart") == (50, 30), "the restart wrote %s, not (50, 30)" % (pgm_size(path),))

    print("render scale: renderBlocking() and the restarts of the Progress panel keep the scale")
finally:
    shutil.rmtree(tmpDir, ignore_errors=True)
