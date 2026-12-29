# The About window (Help > About): "Copy version info" puts a Markdown list of the versions in the clipboard (Natron,
# the OS, Qt, Python, PySide, OpenGL, the OCIO configuration), without the user's home folder or name; "Report a bug..."
# opens a new issue with the bug report form of GitHub, its fields filled in with that list (a URL handler of the test
# gets the URL, no browser opens).
import getpass
import os
import traceback

import NatronGuiTest
from natrontest import *

QtCore, QtGui, QtWidgets = qt_modules()


def main_window():
    windows = find_widgets(lambda w: w.metaObject().className() == "Natron::Gui")
    check(len(windows) == 1, "main windows: %r" % windows)
    return windows[0]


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

    NatronGuiTest.clearDialogLog()
    NatronGuiTest.setDialogAnswers([handler])
    check(QtCore.QMetaObject.invokeMethod(main_window(), "showAbout"), "showAbout() failed")
    wait_idle()
    NatronGuiTest.setDialogAnswers([])
    check(not failures, "\n".join(failures))
    log = list(NatronGuiTest.getDialogLog())
    check([entry["answer"] for entry in log] == ["handler"], "dialog log: %r" % log)


def button(window, text):
    buttons = find_widgets(lambda w: isinstance(w, QtWidgets.QAbstractButton) and w.text() == text
                           and window.isAncestorOf(w))
    check(len(buttons) == 1, "%d buttons %r in the About window" % (len(buttons), text))
    return buttons[0]


copied = []


def copy_version_info(window):
    clipboard = QtWidgets.QApplication.clipboard()
    clipboard.setText("not the version info")
    button(window, "Copy version info").click()
    copied.append(clipboard.text())


with_about_window(copy_version_info)
text = copied[0]
print(text)
lines = text.splitlines()
check(all(line.startswith("- ") for line in lines), "not a Markdown list: %r" % text)
check(lines[0].startswith("- Natron: %s " % natron.getNatronVersionString()), "the Natron line: %r" % lines[0])
check(lines[1].startswith("- OS: "), "the OS line: %r" % lines[1])
for label in ("Qt (compiled / runtime)", "Python", "PySide", "Boost", "OpenGL", "Plug-ins", "OCIO configuration"):
    check(any(line.startswith("- " + label) for line in lines), "no %r line in %r" % (label, text))
# an OpenGL line names a renderer, or says why none is usable (e.g. only software renderers, under Xvfb)
for line in lines:
    if line.startswith("- OpenGL: "):
        check(" from " in line or "usable" in line.lower(), "the OpenGL line: %r" % line)
# privacy: no path of the user's home folder (e.g. the OCIO configuration's), no user name
home = os.path.expanduser("~")
check(len(home) < 2 or home not in text, "the home folder %r is in the version info" % home)
user = getpass.getuser()
check(len(user) < 4 or user not in text, "the user name %r is in the version info" % user)


# "Report a bug...": the URL of the form (.github/ISSUE_TEMPLATE/bug.yml), with the fields that it has
class UrlCatcher(QtCore.QObject):
    def __init__(self):
        QtCore.QObject.__init__(self)
        self.urls = []

    @QtCore.Slot(QtCore.QUrl)
    def open(self, url):
        self.urls.append(QtCore.QUrl(url))


catcher = UrlCatcher()
QtGui.QDesktopServices.setUrlHandler("https", catcher, "open")
try:
    with_about_window(lambda window: button(window, "Report a bug...").click())
finally:
    QtGui.QDesktopServices.unsetUrlHandler("https")
urls = list(catcher.urls)
# deleted now: QDesktopServices keeps a connection to its destroyed() signal, which would otherwise run at exit,
# after Python is finalized (a crash in PyErr_Occurred())
delete_object(catcher)
del catcher
check(len(urls) == 1, "Report a bug... opened %r" % urls)
url = urls[0]
encoded = bytes(url.toEncoded()).decode("ascii")
print(encoded)
check(encoded.startswith("https://github.com/NatronGitHub/Natron/issues/new?template=bug.yml&"), "the URL: %s" % encoded)
check(len(encoded) <= 6000, "the URL has %d bytes" % len(encoded))
query = QtCore.QUrlQuery(url)


def field(name):
    return query.queryItemValue(name, QtCore.QUrl.FullyDecoded)


check(field("natron-version") == "Natron " + lines[0][len("- Natron: "):], "natron-version: %r" % field("natron-version"))
check(field("os-version") == lines[1][len("- OS: "):], "os-version: %r" % field("os-version"))
check(field("system-specs") == "\n".join(lines[2:]) + "\n", "system-specs: %r" % field("system-specs"))
# the form has these fields
with open(os.environ["NATRON_TEST_BUG_FORM"], encoding="utf-8") as f:
    ids = [line.split(":", 1)[1].strip() for line in f if line.strip().startswith("id:")]
for name in ("natron-version", "os-version", "system-specs"):
    check(name in ids, "the bug report form has no field %r: %r" % (name, ids))


# the Changelog tab and the README of the Third-Party components tab show their Markdown formatted: headings, links
# (issue references included), no HTML comment and no "#" or "- " of the Markdown source
def tab_widget(window, label):
    tabs = find_widgets(lambda w: isinstance(w, QtWidgets.QTabWidget) and window.isAncestorOf(w))
    check(len(tabs) == 1, "%d tab widgets in the About window" % len(tabs))
    labels = [tabs[0].tabText(i) for i in range(tabs[0].count())]
    check(label in labels, "no tab %r: %r" % (label, labels))
    return tabs[0].widget(labels.index(label))


documents = {}


def read_documents(window):
    changelog = tab_widget(window, "Changelog")
    check(changelog.openExternalLinks(), "the Changelog tab does not open its links in the web browser")
    documents["changelog"] = (changelog.document().toPlainText(), changelog.document().toHtml())
    container = tab_widget(window, "Third-Party components")
    browsers = find_widgets(lambda w: isinstance(w, QtWidgets.QTextBrowser) and container.isAncestorOf(w))
    check(len(browsers) == 1, "%d text browsers in the Third-Party components tab" % len(browsers))
    check(browsers[0].openExternalLinks(), "the Third-Party components tab does not open its links in the web browser")
    documents["readme"] = (browsers[0].document().toPlainText(), browsers[0].document().toHtml())


with_about_window(read_documents)
plain, html = documents["changelog"]
check(plain.strip(), "the Changelog tab is empty")
check("<!--" not in plain and "<!--" not in html, "the Changelog tab shows the HTML comment")
check(not [l for l in plain.splitlines() if l.startswith("#") or l.startswith("- ")],
      "the Changelog tab shows Markdown source: %r" % [l for l in plain.splitlines() if l.startswith(("#", "- "))][:5])
check("<h1" in html and "<h2" in html and "<h3" in html, "the Changelog tab has no headings")
check("History" in plain and "Version 2.6.0" in plain, "the Changelog tab has no History or Version 2.6.0")
check('href="https://github.com/NatronGitHub/Natron/issues/' in html, "the Changelog tab has no link to an issue")
check('href="https://github.com/NatronGitHub/openfx-misc/issues/' in html,
      "the Changelog tab has no link to an openfx-misc issue")
plain, html = documents["readme"]  # (the README is selected when the window opens)
check("Main components" in plain and "<h1" in html, "the README of the third-party components has no heading")
check('href="https://' in html, "the README of the third-party components has no link")
check(not [l for l in plain.splitlines() if l.startswith(("#", "* "))], "the README shows Markdown source")
