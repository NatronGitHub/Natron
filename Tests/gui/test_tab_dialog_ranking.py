# Node Graph, Tab dialog (#2966, https://github.com/NatronGitHub/Natron/issues/2966): the completions of a query are
# ranked by the plug-ins' Tab weights (the "<plug-in ID><major version>_tab_weight" settings, which a node created
# with the dialog increments), read when the dialog opens: a plug-in with a higher weight comes before the other
# matches of its kind (equal label, starts with the query, contains its letters), and the order of the others does
# not change. In test mode, Natron reads the weights from the settings directory of the run, in the INI format, not
# from the user's settings (#2974, see Test mode in Documentation/source/devel/guitesting.rst): the test writes them
# there, on every platform. Before #2974, the Tab dialog read the user's weights, in the native format.
import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()

DOT = "fr.inria.built-in.Dot"  # label "Dot", major version 1
DISKCACHE = "fr.inria.built-in.DiskCache"  # label "DiskCache", major version 1
QUERY = "D"  # both start with it

# NATRON_ORGANIZATION_NAME, NATRON_APPLICATION_NAME: <directory of the run>/INRIA/Natron.ini
settings = QtCore.QSettings(QtCore.QSettings.IniFormat, QtCore.QSettings.UserScope, "INRIA", "Natron")
check("NatronGuiTest-settings-" in settings.fileName(), "the settings of the run are %s" % settings.fileName())


def visible_widget(name):
    for w in all_widgets():
        if w.objectName() == name and w.isVisible():
            return w
    return None


def completions(query):
    """The completions that the Tab dialog lists for query, in their order (then the dialog is closed)."""
    click("NodeGraph", 300, 300)
    NatronGuiTest.sendKey("NodeGraph", "Tab")
    wait_idle()
    dialog = visible_widget("nodeCreationDialog")
    check(dialog is not None, "Tab did not open the node creation dialog")
    NatronGuiTest.sendKey("NodeCreationDialogLineEdit", ", ".join(query))
    wait_idle()
    lists = [w for w in dialog.findChildren(QtWidgets.QListView) if w.isVisible()]
    check(len(lists) == 1, "the completions of the Tab dialog: %d lists" % len(lists))
    model = lists[0].model()
    names = [model.index(row, 0).data() for row in range(model.rowCount())]
    NatronGuiTest.sendKey("NodeCreationDialogLineEdit", "Escape")
    wait_idle()
    check(visible_widget("nodeCreationDialog") is None, "Escape did not close the node creation dialog")
    return names


def completion(names, label):
    found = [n for n in names if n.split("  [")[0] == label]
    check(len(found) == 1, "%s in the completions of %r: %r" % (label, QUERY, names))
    return found[0]


def set_weight(plugin_id, weight):
    settings.setValue(plugin_id + "1_tab_weight", weight)
    settings.sync()


set_weight(DOT, 0)
set_weight(DISKCACHE, 0)
before = completions(QUERY)
dot = completion(before, "Dot")
diskcache = completion(before, "DiskCache")
# the one listed second gets a weight: it comes first, and the order of the others is kept
first, second = (dot, diskcache) if before.index(dot) < before.index(diskcache) else (diskcache, dot)
ids = {dot: DOT, diskcache: DISKCACHE}
for boosted, other, weight in ((second, first, 3), (first, second, 7)):
    set_weight(ids[boosted], weight)
    after = completions(QUERY)
    check(sorted(after) == sorted(before), "the weights changed the completions: %r, not %r" % (after, before))
    check(after.index(boosted) < after.index(other),
          "%s (weight %d) is listed after %s: %r" % (boosted, weight, other, after))
    check([n for n in after if n not in (boosted, other)] == [n for n in before if n not in (boosted, other)],
          "the weights changed the order of the other completions: %r, before %r" % (after, before))
    # the other plug-ins have no weight: it comes first of the labels that start with the query
    starting = [n for n in after if n.split("  [")[0].lower().startswith(QUERY.lower())]
    check(starting[0] == boosted, "%s (weight %d) is not the first label that starts with %r: %r"
          % (boosted, weight, QUERY, after))
settings.remove(DOT + "1_tab_weight")
settings.remove(DISKCACHE + "1_tab_weight")
settings.sync()
