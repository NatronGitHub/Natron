# The About window follows the theme (#2316, https://github.com/NatronGitHub/Natron/issues/2316): the Gui keeps one
# About window, made with the Gui; opened after a theme change, or shown during one, each of its pages (About,
# Changelog, Libraries, Contributors, License, Third-Party components) has its text and its links readable on its
# background in the new theme (4.5:1, WCAG 2.x). The links of a rich text take the link colour of the palette when the
# text is set, and kept it: those of the About window stayed in the colour of the theme it was made in.
# With AUDIT_DIR set, a screenshot of each page goes there.
import os
import traceback

import NatronGuiTest
from natrontest import *
import natroncontrast as nc

QtCore, QtGui, QtWidgets = qt_modules()
settings = natron.getSettings()
theme = settings.getParam("appearanceTheme")
DARK, LIGHT = 0, 1
NAMES = {DARK: "Dark", LIGHT: "Light"}
errors = []


def expect(cond, msg):
    if not cond:
        errors.append(msg)
        print("FAIL: " + msg)


def rgb(c):
    return (c.red(), c.green(), c.blue())


def main_window():
    windows = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui")
    check(len(windows) == 1, "main windows: %r" % windows)
    return windows[0]


def link_colors(browser):
    """The colours of the links of a QTextBrowser, as drawn (their character format), with their text."""
    out = []
    block = browser.document().begin()
    while block.isValid():
        it = block.begin()
        while not it.atEnd():
            fragment = it.fragment()
            if fragment.isValid() and fragment.charFormat().isAnchor():
                brush = fragment.charFormat().foreground()
                color = brush.color() if brush.style() != QtCore.Qt.NoBrush else browser.palette().color(QtGui.QPalette.Link)
                out.append((fragment.text(), color))
            it += 1
        block = block.next()
    return out


def check_pages(window, when):
    """The text and the links of every page of the About window are readable (when: where we are, for the messages)."""
    tabs = window.findChildren(QtWidgets.QTabWidget)[0]
    links = 0
    for i in range(tabs.count()):
        tabs.setCurrentIndex(i)
        wait_idle()
        page = tabs.tabText(i)
        what = "%s, the %s page" % (when, page)
        samples = [s for s in nc.samples([window]) if "QTextBrowser" in s.where or "QListWidget" in s.where]
        print("%s: %d texts measured, %d not readable" % (what, len(samples), len(nc.failures(samples))))
        for s in nc.failures(samples):
            expect(False, "%s: %r is %s on %s, a contrast of %.2f" % (what, s.text, s.fg, s.bg, s.ratio))
        for browser in [b for b in tabs.widget(i).findChildren(QtWidgets.QTextBrowser)] + \
                ([tabs.widget(i)] if isinstance(tabs.widget(i), QtWidgets.QTextBrowser) else []):
            background = browser.viewport().palette().color(browser.viewport().backgroundRole())
            for text, color in link_colors(browser):
                links += 1
                ratio = nc.contrast(rgb(color), rgb(background))
                expect(ratio >= 4.5, "%s: the link %r is %s on %s, a contrast of %.2f" % (what, text[:40], color.name(),
                                                                                         background.name(), ratio))
        if os.environ.get("AUDIT_DIR"):
            window.grab().save(os.path.join(os.environ["AUDIT_DIR"], "about-%s-%s.png" % (
                when.replace(" ", "-").replace(",", ""), page.replace(" ", "-"))))
    expect(links > 0, "%s: no link measured in the About window" % when)
    print("%s: %d links measured" % (when, links))


def with_about_window(action):
    """Opens the About window (Gui::showAbout(), modal), runs action(window) in it, then closes it."""
    failures = []

    def handler(title, text, className):
        window = QtWidgets.QApplication.activeModalWidget()
        if window is None or window.metaObject().className() != "Natron::AboutWindow":
            failures.append("the modal window is %r, not the About window" % window)
            return "reject"

        def run():
            try:
                action(window)
            except Exception:
                failures.append(traceback.format_exc())
            finally:
                window.accept()

        QtCore.QTimer.singleShot(0, run)
        return None

    NatronGuiTest.setDialogAnswers([handler])
    check(QtCore.QMetaObject.invokeMethod(main_window(), "showAbout"), "showAbout() failed")
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    check(not failures, "\n".join(failures))


def set_theme(value):
    theme.setValue(value)
    wait_idle()


# opened in the Dark theme, then after a change to Light (the same window, made in the Dark theme), then back to Dark
for value in (DARK, LIGHT, DARK):
    set_theme(value)
    with_about_window(lambda window: check_pages(window, "opened in %s" % NAMES[value]))


# shown during a theme change
def change_while_shown(window):
    for value in (LIGHT, DARK):
        set_theme(value)
        check_pages(window, "shown, changed to %s" % NAMES[value])


with_about_window(change_while_shown)
set_theme(DARK)
check(not errors, "%d texts of the About window are not readable:\n%s" % (len(errors), "\n".join(errors)))
