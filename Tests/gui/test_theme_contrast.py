# Readability of the GUI in the Dark and Light themes (#2316, https://github.com/NatronGitHub/Natron/issues/2316): the
# text of the widgets has a contrast of at least 4.5:1 with what is drawn under it, 3:1 for large text (WCAG 2.x),
# measured on the rendered pixels (natroncontrast.py). Disabled controls, which WCAG exempts, are not judged; the
# values of linked parameters, read-only content, are.
# - The application palette follows the theme (what draws from the palette and not from the stylesheet: the links of
#   rich text, widgets that no rule styles, the selection of a Python panel).
# - The stylesheet takes the colours of the palette (palette(text), palette(window), ...): a theme change from Dark to
#   Light, then Custom, then Dark again gives every widget the colours of the theme; a user stylesheet of Natron 2.5,
#   with its %1 ... %11 colour markers, still applies.
# - The label and the values of a linked parameter (a number, a text, a file name, a choice, and a choice whose master
#   is animated) are readable and in italic; a disabled parameter keeps the disabled look, and a choice with an
#   expression is judged.
# - The fields of an animated parameter, on a keyframe or between keyframes, show their text on the interpolated and
#   keyframe colours, and those of an expression on the expression colour.
# - A choice parameter whose menu is open shows its text on the background of a multiple selection.
# - The selection colour as text (the tab of the pane that has the focus, the tab under the pointer) and the text on
#   the selection colour (the menu item and the tab under the pointer).
# - The status of a finished render in the Progress panel.
# - The names of the nodes on their colours, and a colour chosen in a node's label kept.
# - The labels of the links over a Backdrop, on its colour.
# - The rows of the Dope Sheet on the colours of their nodes.
# - The actions of the Shortcut Editor of the Preferences.
# - A combo box of Qt (the Look in menu of the file dialogs, those of Python panels).
import os
import tempfile

import NatronEngine
import NatronGuiTest
from natrontest import *
import natroncontrast as nc

QtCore, QtGui, QtWidgets = qt_modules()
qapp = QtWidgets.QApplication.instance()
settings = natron.getSettings()
theme = settings.getParam("appearanceTheme")
DARK, LIGHT, CUSTOM = 0, 1, 3
THEMES = (("Dark", DARK), ("Light", LIGHT))
errors = []


def expect(cond, msg):
    """Record a failure, so that every element below its contrast is reported in one run."""
    if not cond:
        errors.append(msg)
        print("FAIL: " + msg)


def expect_readable(samples, what):
    """Every sample (natroncontrast.Sample) that is judged is readable; with NATRON_CONTRAST_VERBOSE set, print them."""
    print("%s: %d texts measured, %d not readable" % (what, len(samples), len(nc.failures(samples))))
    if os.environ.get("NATRON_CONTRAST_VERBOSE"):
        for s in samples:
            print("  %s %r %s on %s: %.2f" % (s.kind, s.text, s.fg, s.bg, s.ratio))
    expect(samples, "%s: nothing measured" % what)
    for s in nc.failures(samples):
        expect(False, "%s: %s %r (%s) is %s on %s, a contrast of %.2f < %.1f" % (what, s.kind, s.text, s.where, s.fg,
                                                                                 s.bg, s.ratio, s.required))


# the colours of the Light theme that the checks use (kLightThemeColors in Engine/Settings.cpp; the colour settings keep
# the Custom colours, and Dark is their default values)
LIGHT_COLORS = {"base": (0.85, 0.85, 0.85), "raised": (0.93, 0.93, 0.93), "selection": (0.85, 0.42, 0.)}


def setting_color(name):
    """The colour name (e.g. "base") of the current theme, as an 8-bit QColor."""
    p = settings.getParam(name)
    if theme.getValue() == LIGHT:
        rgbf = LIGHT_COLORS[name]
    elif theme.getValue() == DARK:
        rgbf = [p.getDefaultValue(i) for i in range(3)]
    else:
        rgbf = [p.getValue(i) for i in range(3)]
    c = QtGui.QColor()
    c.setRgbF(*[min(max(v, 0.), 1.) for v in rgbf])
    return c


def main_window():
    return [w for w in top_level_widgets() if w.isVisible() and w.metaObject().className() == "Natron::Gui"][0]


def set_theme(value):
    theme.setValue(value)
    wait_idle()


def rgb(c):
    return (c.red(), c.green(), c.blue())


def same(c, d):
    """Whether two QColors are the same 8-bit colour, within the rounding of a setting (0 ... 1) to 8 bits."""
    return all(abs(x - y) <= 1 for x, y in zip(rgb(c), rgb(d)))


# a group with a parameter of each kind, in each state (one at its default value, in the Unmodified Text colour, which
# was 3.3:1 in the Dark theme)
grp = app.createNode("fr.inria.built-in.Group")
grp.setLabel("Params")
p_default = grp.createDoubleParam("tDefault", "Default")
p_default.setDefaultValue(1.5)
p_default.restoreDefaultValue()  # at its default value: the value 1.5, unmodified
p_anim = grp.createDoubleParam("tInterp", "Interpolated")
p_anim.setValueAtTime(1., 5)  # frame 1 is not a keyframe: the interpolated colour
p_anim.setValueAtTime(5., 20)
p_key = grp.createDoubleParam("tKey", "Keyframe")
p_key.setValueAtTime(2., 1)
p_expr = grp.createIntParam("tExpr", "Expression")
p_expr.setExpression("frame", False, 0)
p_mod = grp.createDoubleParam("tModified", "Modified")
p_mod.setValue(3.5)
p_choice = grp.createChoiceParam("tChoiceKey", "Choice keyframe")
p_choice.setOptions([("first", ""), ("second", "")])
p_choice.setValueAtTime(1, 1)
p_choice_interp = grp.createChoiceParam("tChoiceInterp", "Choice interpolated")
p_choice_interp.setOptions([("first", ""), ("second", "")])
p_choice_interp.setValueAtTime(1, 1)
p_choice_interp.setValueAtTime(0, 20)
p_str = grp.createStringParam("tStrKey", "String keyframe")
p_str.setValueAtTime("on a key", 1)
p_text = grp.createStringParam("tText", "Text")
p_text.setType(NatronEngine.StringParam.TypeEnum.eStringTypeMultiLine)
p_text.setValue("some text")
p_text.setValueAtTime("on a key", 1)
# linked parameters (read-only, drawn readable and in italic) and a disabled one (the disabled look, not judged)
p_linked = grp.createDoubleParam("tLinked", "Linked")
check(p_linked.slaveTo(p_mod, 0, 0), "the double parameter cannot be linked")
p_master_str = grp.createStringParam("tMasterStr", "Master string")
p_master_str.setValue("the master")
p_linked_str = grp.createStringParam("tLinkedStr", "Linked string")
check(p_linked_str.slaveTo(p_master_str, 0, 0), "the string parameter cannot be linked")
p_master_choice = grp.createChoiceParam("tMasterChoice", "Master choice")
p_master_choice.setOptions([("first", ""), ("second", "")])
p_master_choice.setValue(1)
p_linked_choice = grp.createChoiceParam("tLinkedChoice", "Linked choice")
p_linked_choice.setOptions([("first", ""), ("second", "")])
check(p_linked_choice.slaveTo(p_master_choice, 0, 0), "the choice parameter cannot be linked")
p_master_file = grp.createFileParam("tMasterFile", "Master file")
p_master_file.setValue("/tmp/plate.####.exr")
p_linked_file = grp.createFileParam("tLinkedFile", "Linked file")
check(p_linked_file.slaveTo(p_master_file, 0, 0), "the file parameter cannot be linked")
p_linked_choice_key = grp.createChoiceParam("tLinkedChoiceKey", "Linked choice keyframe")  # its master is animated
p_linked_choice_key.setOptions([("first", ""), ("second", "")])
check(p_linked_choice_key.slaveTo(p_choice, 0, 0), "the choice parameter cannot be linked to an animated one")
p_choice_expr = grp.createChoiceParam("tChoiceExpr", "Choice expression")  # read-only content, judged
p_choice_expr.setOptions([("first", ""), ("second", "")])
p_choice_expr.setExpression("1", False, 0)
p_disabled = grp.createDoubleParam("tDisabled", "Disabled")
p_disabled.setValue(2.5)
p_disabled.setEnabled(False)
grp.refreshUserParamsGUI()
grp.setPosition(0, 0)
dark = app.createNode("fr.inria.built-in.Group")  # a node of a dark colour (the default colour of Merge)
dark.setLabel("Dark")
dark.setColor(0.3, 0.37, 0.78)
dark.setPosition(300, 0)
open_settings_panel(grp)
click_page(grp, "User")
wait_idle()
main = main_window()


# the application palette: the colours of the theme, and what draws from it (an unstyled dialog of a Python script, with a
# link, a selected item, a combo box)
for name, value in THEMES:
    set_theme(value)
    pal = qapp.palette()
    expect(same(pal.color(QtGui.QPalette.Window), setting_color("base")),
           "%s: the palette's Window is %s, not the Base colour %s" % (name, pal.color(QtGui.QPalette.Window).name(),
                                                                       setting_color("base").name()))
    expect(same(pal.color(QtGui.QPalette.Highlight), setting_color("selection")),
           "%s: the palette's Highlight is %s, not the Selection colour" % (name, pal.color(QtGui.QPalette.Highlight).name()))
    expect(rgb(pal.color(QtGui.QPalette.HighlightedText)) == (0, 0, 0),
           "%s: the palette's HighlightedText is %s, not black" % (name, pal.color(QtGui.QPalette.HighlightedText).name()))
    tip_bg = QtGui.QColor(QtCore.Qt.white if value == LIGHT else QtCore.Qt.black)
    expect(rgb(pal.color(QtGui.QPalette.ToolTipBase)) == rgb(tip_bg),
           "%s: the palette's ToolTipBase is %s" % (name, pal.color(QtGui.QPalette.ToolTipBase).name()))
    expect(nc.contrast(rgb(pal.color(QtGui.QPalette.Disabled, QtGui.QPalette.Text)), rgb(pal.color(QtGui.QPalette.Text))) > 1.5,
           "%s: the palette's disabled text is the text colour" % name)
    dlg = QtWidgets.QDialog(main)
    dlg.setWindowTitle("palette")
    lay = QtWidgets.QVBoxLayout(dlg)
    link = QtWidgets.QLabel('<a href="https://natrongithub.github.io/">a link to the web site</a>')
    lay.addWidget(link)
    lst = QtWidgets.QListWidget()
    lst.addItems(["the first item", "the selected item"])
    lst.setCurrentRow(1)
    lay.addWidget(lst)
    combo = QtWidgets.QComboBox()  # as the Look in menu of the file dialogs
    combo.addItems(["a combo box"])
    lay.addWidget(combo)
    dlg.show()
    wait_idle()
    expect_readable(nc.samples([dlg]), "%s, a Python dialog" % name)
    dlg.close()
    delete_object(dlg)


# palette() in the stylesheet: Dark -> Light -> Custom -> Dark, a field gets the colours of each theme
def field_colors():
    fields = [w for w in param_widgets("tModified") if w.metaObject().className() == "Natron::SpinBox"]
    check(fields, "no field of tModified")
    shot = nc.Shot(main)
    r = shot.rect(fields[0], fields[0].rect().adjusted(2, 2, -2, -2))
    return shot.pixels.colors(r).most_common(1)[0][0]


for name, value in (("Dark", DARK), ("Light", LIGHT), ("Custom", CUSTOM), ("Dark", DARK)):
    set_theme(value)
    if value == CUSTOM:
        raised = settings.getParam("raised")
        saved = [raised.getValue(i) for i in range(3)]
        raised.set(0.5, 0.2, 0.2, 1.)
        wait_idle()
    expect(same(QtGui.QColor(*field_colors()), setting_color("raised")),
           "%s: a field's background is %s, not the Raised colour %s" % (name, field_colors(), rgb(setting_color("raised"))))
    if value == CUSTOM:
        raised.set(saved[0], saved[1], saved[2], 1.)
        wait_idle()

# a stylesheet of Natron 2.5, with %N colour markers
set_theme(DARK)
qss = os.path.join(tempfile.mkdtemp(), "user25.qss")
with open(qss, "w") as f:
    f.write("QWidget { color: %5; background-color: %2; }\nNatron--SpinBox { background-color: %3; color: %10; }\n")
sheet = settings.getParam("stylesheetFile")
sheet.setValue(qss)
wait_idle()
expect(same(QtGui.QColor(*field_colors()), setting_color("raised")),
       "a stylesheet of Natron 2.5: a field's background is %s, not the Raised colour" % (field_colors(),))
expect("%" not in qapp.styleSheet().split("}")[-2], "a stylesheet of Natron 2.5: a %N marker is left")
sheet.setValue("")
wait_idle()


def in_view(widgets):
    """widgets, scrolled into the view of the panel (on a small screen, such as the macOS CI runner's 1024x768, the
    last parameters are below the visible part of the panel, where nothing of them is measured)."""
    for w in widgets:
        area = w.parentWidget()
        while area is not None and not isinstance(area, QtWidgets.QScrollArea):
            area = area.parentWidget()
        if area is not None:
            area.ensureWidgetVisible(w)
            wait_idle()
    return widgets


# the parameters: the interpolated, keyframe and expression fields, the linked ones (judged, in italic) and a disabled one
# (not judged)
for name, value in THEMES:
    set_theme(value)
    expect_readable([s for s in nc.samples([main]) if "NodeSettingsPanel(%s)" % grp.getScriptName() in s.where],
                    "%s, the parameters" % name)
    for param_name, class_name in (("tLinked", "SpinBox"), ("tLinkedStr", "LineEdit"), ("tLinkedFile", "LineEdit"),
                                   ("tLinkedChoice", "ComboBox"), ("tLinkedChoiceKey", "ComboBox")):
        fields = in_view(param_widgets(param_name, class_name))
        check(fields, "%s: no %s of %s" % (name, class_name, param_name))
        linked = [x for w in fields for x in nc.widget_samples(w)]
        expect(linked and all(nc.judged(x) for x in linked),
               "%s: the values of %s are not judged: %r" % (name, param_name, linked))
        expect_readable(linked, "%s, the value of the linked %s" % (name, param_name))
        if class_name != "ComboBox":  # a choice draws its text itself
            expect(fields[0].font().italic(), "%s: the value of the linked %s is not in italic" % (name, param_name))
    # the linked choice shows the keyframe of its master, on the keyframe colour
    expect(param_widgets("tLinkedChoiceKey", "ComboBox")[0].property("animation") == 2,
           "%s: the choice linked to an animated one is not on the keyframe colour" % name)
    expr_choice = [x for w in in_view(param_widgets("tChoiceExpr", "ComboBox")) for x in nc.widget_samples(w)]
    expect(expr_choice and all(nc.judged(x) for x in expr_choice),
           "%s: the value of the choice with an expression is not judged: %r" % (name, expr_choice))
    in_view(param_widgets("tLinked", "SpinBox"))
    labels = [w for w in all_widgets() if isinstance(w, QtWidgets.QLabel) and w.isVisible() and w.text() == "Linked"
              and settings_panel(grp).isAncestorOf(w)]
    check(len(labels) == 1, "%s: %d labels Linked" % (name, len(labels)))
    expect(labels[0].font().italic(), "%s: the label of the linked parameter is not in italic" % name)
    expect_readable(nc.widget_samples(labels[0]), "%s, the label of the linked parameter" % name)
    disabled = [x for w in in_view(param_widgets("tDisabled", "SpinBox")) for x in nc.widget_samples(w)]
    expect(disabled and not any(nc.judged(x) for x in disabled),
           "%s: the value of the disabled parameter is judged: %r" % (name, disabled))


# a Custom theme with light animation colours on the dark backgrounds: the text on them is black (it was the white of
# the Dark theme, whatever the colours)
set_theme(DARK)
set_theme(CUSTOM)
saved_colors = {}
for param_name, color in (("interpValue", (0.85, 0.9, 0.6)), ("keyframe", (0.6, 0.95, 0.95))):
    param = settings.getParam(param_name)
    saved_colors[param_name] = [param.getValue(i) for i in range(3)]
    param.set(color[0], color[1], color[2], 1.)
wait_idle()
expect_readable([s for s in nc.samples([main]) if "NodeSettingsPanel(%s)" % grp.getScriptName() in s.where],
                "Custom with light animation colours, the parameters")
for param_name, color in saved_colors.items():
    settings.getParam(param_name).set(color[0], color[1], color[2], 1.)
set_theme(DARK)


# a choice parameter with its menu open
for name, value in THEMES:
    set_theme(value)
    combo = [w for w in param_widgets("tChoiceKey") if w.metaObject().className() == "Natron::ComboBox"][0]
    seen = []

    def answer(title, text, class_name):
        seen.extend(nc.widget_samples(combo))
        return "first"
    NatronGuiTest.setDialogAnswers([answer])
    mouse_click(combo, 5, 5)
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    expect_readable(seen, "%s, a choice with its menu open" % name)


# the selection colour as text (the tabs of the pane that has the focus, under the pointer) and as background (a tab and
# a menu item under the pointer)
for name, value in THEMES:
    set_theme(value)
    tbs = [w for w in all_widgets() if w.metaObject().className() == "Natron::TabBar" and w.isVisible()]
    for tb in tbs[:2]:
        for prop in ("mouseOverFocus", "clickFocus"):
            old = tb.property(prop)
            tb.setProperty(prop, True)
            tb.style().unpolish(tb)
            tb.style().polish(tb)
            expect_readable(nc.widget_samples(tb), "%s, the tabs with %s" % (name, prop))
            tb.setProperty(prop, old)
            tb.style().unpolish(tb)
            tb.style().polish(tb)
    # the pointer over a deselected tab (QTabBar::tab:hover)
    tb = [t for t in tbs if t.count() > 1][0]
    i = 1 if tb.currentIndex() == 0 else 0
    r = tb.tabRect(i)
    tb.setAttribute(QtCore.Qt.WA_Hover, True)
    QtWidgets.QApplication.sendEvent(tb, QtGui.QHoverEvent(QtCore.QEvent.HoverEnter, QtCore.QPointF(r.center()),
                                                             QtCore.QPointF(-1, -1)))
    QtWidgets.QApplication.sendEvent(tb, QtGui.QHoverEvent(QtCore.QEvent.HoverMove, QtCore.QPointF(r.center()),
                                                             QtCore.QPointF(r.center())))
    expect_readable([s for s in nc.widget_samples(tb) if s.text == tb.tabText(i).strip()[:40]],
                    "%s, the tab under the pointer" % name)
    QtWidgets.QApplication.sendEvent(tb, QtGui.QHoverEvent(QtCore.QEvent.HoverLeave, QtCore.QPointF(-1, -1),
                                                             QtCore.QPointF(r.center())))
    for a in main.menuBar().actions():
        m = a.menu()
        items = [x for x in (m.actions() if m else []) if not x.isSeparator() and x.isEnabled() and x.text()]
        if items:
            m.setActiveAction(items[0])
            expect_readable([s for s in nc.widget_samples(m) if s.text == items[0].text().replace("&", "")[:40]],
                            "%s, the item under the pointer of the %s menu" % (name, a.text().replace("&", "")))
            m.setActiveAction(None)


# the status of a finished render in the Progress panel (its text was black, as on the light backgrounds)
if GENERATOR in natron.getPluginIDs():
    gen = app.createNode(GENERATOR)
    cache = app.createNode("fr.inria.built-in.DiskCache")
    cache.connectInput(0, gen)
    wait_idle()
    app.render(cache, 1, 1)
    check(app.waitForRenders(60.), "the render is still running")
    pane = app.getTabWidget("pane1") or app.getTabWidget("pane2")
    check(pane is not None and app.moveTab("progress", pane), "the Progress panel cannot be shown")
    pane.setCurrentIndex(pane.count() - 1)  # moveTab() appends it
    wait_idle()
    for name, value in THEMES:
        set_theme(value)
        statuses = [s for s in nc.samples([main]) if s.text in ("Finished", "Failed", "Queued", "Running", "Canceled")]
        expect_readable(statuses, "%s, the status of a render in the Progress panel" % name)
else:
    print("the Progress panel check needs the test plug-ins (%s)" % GENERATOR)


# the names of the nodes on their colours: a light one (the group), a dark one whose settings panel was opened (the
# label editor then writes its font tag, black, into the node's label), and a dark one whose label was typed in that
# editor
open_settings_panel(dark)
close_settings_panel(dark)
typed = app.createNode("fr.inria.built-in.Group")
typed.setLabel("Typed")
typed.setColor(0.3, 0.37, 0.78)
typed.setPosition(600, 0)
open_settings_panel(typed)
widgets = all_widgets()
editors = [w for w in widgets if w.objectName() == "userTextArea" and settings_panel(typed).isAncestorOf(w)]
check(len(editors) == 1, "%d label editors in the panel of %s" % (len(editors), typed.getScriptName()))
label_edits = [w for w in widgets if isinstance(w, QtWidgets.QTextEdit) and editors[0].isAncestorOf(w)]
check(len(label_edits) == 1, "%d text fields in the label editor" % len(label_edits))
label_edits[0].setObjectName("typedLabelEdit")
mouse_click(label_edits[0])
NatronGuiTest.sendKey("typedLabelEdit", "N, O, T, E")
check(QtCore.QMetaObject.invokeMethod(label_edits[0], "editingFinished"), "editingFinished() failed")
wait_idle()
typed_label = typed.getParam("userTextArea").getValue()
check("note" in typed_label and 'color="#000000"' in typed_label, "the typed label is %r" % typed_label)
close_settings_panel(typed)
show_tab("nodeGraph")  # Return on a group (open_settings_panel()) also showed its own node graph
# a colour chosen in the label editor is kept: the name is drawn in it, whatever the node's colour
red = app.createNode("fr.inria.built-in.Group")
red.setLabel("Red")
red.setColor(0.3, 0.37, 0.78)
red.setPosition(0, 200)
red.getParam("userTextArea").setValue('<font size="6" color="#ff0000" face="Droid Sans">chosen</font>')
# the label of a link over a Backdrop ("Plate", the label of the Input node of the group "Linked")
linked = app.createNode("fr.inria.built-in.Group")
linked.setLabel("Linked")
plate = app.createNode("fr.inria.built-in.Input", -1, linked)
check(plate is not None, "createNode(Input) failed")
plate.setLabel("Plate")
linked.setPosition(300, 350)
source = app.createNode("fr.inria.built-in.Dot")
source.setPosition(340, 150)
check(linked.connectInput(0, source), "the Dot cannot be connected to the group")
backdrop = app.createNode("fr.inria.built-in.BackDrop")
check(backdrop is not None, "createNode(BackDrop) failed")
backdrop.setPosition(250, 120)
backdrop.setSize(250, 320)
backdrop.setColor(0.45, 0.45, 0.45)  # the default of the Dark theme, also in the Light theme
show_tab("nodeGraph")  # the creation of a node in a group showed the group's node graph
wait_idle()
for name, value in THEMES:
    set_theme(value)
    graphs = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph" and w.isVisible()]
    check(graphs, "no node graph")
    samples = nc.graphics_samples(graphs[0])
    names = [s for s in samples if s.text in ("Params", "Dark") or s.text.startswith("Typed")]
    check(len(names) == 3, "%s: the names of the nodes: %r" % (name, [s.text for s in samples]))
    expect_readable(names, "%s, the names of the nodes" % name)
    reds = [s for s in samples if s.text.startswith("Red")]
    check(len(reds) == 1, "%s: the name of the node with a red label: %r" % (name, [s.text for s in samples]))
    fg = QtGui.QColor(reds[0].fg)
    expect(fg.red() >= 0xd0 and fg.green() <= 0x40 and fg.blue() <= 0x40,
           "%s: the name of the node with a red label is %s, not red" % (name, reds[0].fg))
    labels = [s for s in samples if s.text == "Plate"]
    check(len(labels) == 1, "%s: the labels of the links: %r" % (name, [s.text for s in samples]))
    expect_readable(labels, "%s, the label of a link over a Backdrop" % name)
# a lighter Backdrop on top of the first one, under the label: the label is black, for the Backdrop on top
inner = app.createNode("fr.inria.built-in.BackDrop")
check(inner is not None, "createNode(BackDrop) failed")
inner.setPosition(260, 220)
inner.setSize(180, 125)
inner.setColor(0.75, 0.75, 0.75)  # the default of the Light theme
show_tab("nodeGraph")
wait_idle()
for name, value in THEMES:
    set_theme(value)
    graphs = [w for w in all_widgets() if w.metaObject().className() == "Natron::NodeGraph" and w.isVisible()]
    labels = [s for s in nc.graphics_samples(graphs[0]) if s.text == "Plate"]
    check(len(labels) == 1, "%s: the labels of the links over two Backdrops: %r" % (name, [s.text for s in labels]))
    expect(labels[0].bg == "#bfbfbf", "%s: the label of the link is on %s, not on the Backdrop on top" % (name, labels[0].bg))
    items = [i for i in graphs[0].scene().items()
             if isinstance(i, QtWidgets.QGraphicsSimpleTextItem) and i.text() == "Plate"]
    check(len(items) == 1, "%d items of the label" % len(items))
    expect(items[0].brush().color().name() == "#000000", "%s: the label of a link over two Backdrops is %s, not the "
           "black that reads on the one on top" % (name, items[0].brush().color().name()))
    del items
    expect_readable(labels, "%s, the label of a link over two Backdrops" % name)
for n in (inner, backdrop, linked, source, red):
    n.destroy()
wait_idle()


# the rows of the Dope Sheet, on the colours of their nodes
show_tab("DopeSheetEditor")
for name, value in THEMES:
    set_theme(value)
    rows = [s for s in nc.samples([main]) if "HierarchyView" in s.where]
    expect_readable(rows, "%s, the rows of the Dope Sheet" % name)
    # and selected, on a light node colour (the names of selected rows used to be near white)
    color = grp.getColor()
    grp.setColor(0.9, 0.9, 0.75)
    hierarchy = [w for w in all_widgets() if w.metaObject().className() == "Natron::HierarchyView" and w.isVisible()]
    check(len(hierarchy) == 1, "%d Dope Sheet hierarchies" % len(hierarchy))
    hierarchy[0].selectAll()
    wait_idle()
    rows = [s for s in nc.samples([main]) if "HierarchyView" in s.where]
    check(any(s.kind == "item (selected)" for s in rows), "no selected row of the Dope Sheet: %r" % [s.kind for s in rows])
    expect_readable(rows, "%s, the selected rows of the Dope Sheet" % name)
    hierarchy[0].clearSelection()
    grp.setColor(*color[:3])
    wait_idle()


# the actions of the Shortcut Editor of the Preferences
for name, value in THEMES:
    set_theme(value)
    pref = open_preferences()
    show_preferences_page("Shortcut Editor")
    expect_readable([s for s in nc.samples([pref]) if "QTreeWidget" in s.where], "%s, the Shortcut Editor" % name)
    preferences_button("Discard").click()
    wait_idle()

set_theme(DARK)
check(not errors, "%d elements are not readable:\n%s" % (len(errors), "\n".join(errors)))
