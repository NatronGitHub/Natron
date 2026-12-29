#!/usr/bin/env python3
# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

"""Checks that the Python project format keeps everything the .ntp keeps (#2001).

Usage: run_ntp_python_roundtrip_test.py /path/to/NatronRenderer [options] [project...]

For each project P (.ntp, text or binary, or .py), NatronRenderer does:
1. load P, save it as a text .ntp (A): saving after loading normalises it, and
   save it as Python (P.py, App.saveProjectAsPython()), from the same load: a
   node that a plug-in changes during the load gets a knobs age that is new
   and unique to the session (ProjectPrivate::restoreFromSerialization()),
   which the Python project keeps, and which another load wouldn't give;
2. load P.py and save it as a text .ntp (B);
3. for a .ntp P saved by Natron 2.5 or older (_saved_before_26()), load A and
   save it again (A2): the .ntp of Natron 2.6 that step 2 is the Python
   counterpart of.
Each step loads its project into a project that NatronRenderer has reset
(App.loadProject() in background mode), so the steps of all the projects (of a
job, see --jobs) run in two NatronRenderer processes: step 1, then steps 2
and 3. The built-in projects, which get the test plug-ins of
--ofx-path, and the others run in separate processes, each set with its own
plug-in cache. A step that doesn't end "ok" there (a failure, load errors, a
crash, a hang at exit, or no step ended for --timeout seconds) runs again
alone, in a new process, and that result counts; after a stop for no progress,
the steps after the stuck one run in a new shared process, so that a hang
costs about two --timeout (see _run_jobs()). A project that fails with a step
that ran in a shared process (a difference between A and B, most often) is
checked again with each of its steps alone, and that result counts: a state
that the projects before it left in the process can't fail it (a project that
passes in a shared process is not checked again). The summary lists the
projects that passed only alone, with the differences they had in the shared
process, and counts those with a cache ID or a knobs age among them: the cache
keys that the projects before it left would have changed its own.
Text saves are deterministic (the ProjectFileFormat.RoundTrip test), so A and
B must be the same. A project of Natron 2.5 or older loads as Natron 2.5 loaded
it: a menu whose saved option its node doesn't have until an input is connected
keeps its value (Node::loadKnob()). Natron 2.6 saves it as it saves any menu,
and its files, .ntp (A) and Python (P.py), restore it as Natron 2.6 restores a
menu: A2 and B have the same value, which A doesn't. For such a project, a
difference between A and B where A2 has B's value is printed, and doesn't fail;
for a project of Natron 2.6, every difference counts. They are compared as XML trees: nodes and parameters by
name, other list items by position, numbers by value. Only what must differ
is ignored (see IGNORED_TAGS, IGNORED_PATHS and _normalize_value()). Every
other difference fails, unless the allowlist has it: each entry names the
issue that tracks the loss (see ntp_python_roundtrip_allowlist.txt).

A .ntp whose nodes need a missing plug-in is skipped: they are deleted
(App.loadProject() with eMissingPluginsActionDelete), so it loads with
errors. A project that doesn't load fails, a Python project with a missing
plug-in included. A Python project P.py that doesn't load (step 2) is the
difference "/(PythonProjectLoad)".

Without a project (or with --builtin): the built-in corpus, which needs no
OpenFX plug-in other than Natron's test plug-ins (Tests/OfxTestPlugin, see
--ofx-path; without them, Tests/data/ViewParams-2.5.ntp is skipped): the
project of run_project_python_test.py, built by natronprojectpython.py (as
text .ntp and as Python), and the projects of Tests/data. The test PyPlugs of
Tests/data/pyplugs are added to NATRON_PLUGIN_PATH.

Options:
  --debugger         run NatronRenderer under natron-lldb.sh (or set
                     NATRON_TEST_WRAPPER, see natronrunner.py)
  --builtin          also check the built-in corpus
  --ofx-path DIR     add DIR to OFX_PLUGIN_PATH for the built-in corpus (the
                     test plug-ins); not for the other projects: the test
                     plug-ins are the newest versions of some openfx-arena
                     readers, ReadKrita and ReadPDF among them, which read
                     nothing (see Tests/OfxTestPlugin)
  --projects-from FILE  also check the projects listed in FILE, one per line
  --allowlist FILE   the allowlist (default: ntp_python_roundtrip_allowlist.txt
                     next to this script)
  --next-to-project  write P.py next to P (and remove it), so that [Project]
                     is the same folder: the file paths of a project such as
                     [Project]/image.png stay valid. Default: a temporary folder.
                     Not for the built-in corpus, whose files are not written to.
  --jobs N           run N NatronRenderer processes at a time, each with
                     every N-th project (default 1)
  --timeout SECONDS  stop a process when no step has ended for SECONDS, and
                     a step that runs alone after SECONDS (default 600)
  --keep DIR         keep A, B and P.py of each project with differences in DIR
  --report-unused    list the allowlist entries that no difference used

Exit status: 0 if every project that loaded has no difference but the
allowed ones, 1 otherwise, 77 (skip) if no project loaded, 2 on a usage error.
"""

import argparse
import concurrent.futures
import dataclasses
import fnmatch
import json
import os
import re
import shutil
import sys
import tempfile
import threading
import xml.etree.ElementTree as ET

import natronprojectpython
import natronrunner

# Seconds (--timeout): the limit of a run of NatronRenderer for one step, and of a step in a run of many (BayMax
# takes the longest)
TIMEOUT = 600
DATA_DIR = os.path.join(os.path.dirname(natronrunner.HERE), "data")
PYPLUGS_DIR = os.path.join(DATA_DIR, "pyplugs")
DEFAULT_ALLOWLIST = os.path.join(natronrunner.HERE, "ntp_python_roundtrip_allowlist.txt")
# The difference of a project whose Python project doesn't load (step 2)
LOAD_FAILURE_PATH = "/(PythonProjectLoad)"
# The exit status of SAVE when the project loaded with errors
LOAD_ERRORS = 3

# For each step of the JSON list in RT_JOBS, [source, output, format, python_output], loads source and saves it to
# output, as a text .ntp or as Python (format), and then, if python_output isn't null, as Python to python_output.
# Each step prints its result between JOB_BEGIN and JOB_END lines, whose status is 0 (saved), LOAD_ERRORS or 1 (an
# exception). Everything is local to run_jobs(): a Python project runs in this namespace.
JOB_BEGIN = "ROUNDTRIP-JOB-BEGIN"
JOB_END = "ROUNDTRIP-JOB-END"
SAVE = r'''
def run_jobs():
    import json
    import os
    import sys
    import traceback

    import NatronEngine
    from NatronEngine import natron

    with open(os.environ["RT_JOBS"], encoding="utf-8") as f:
        jobs = json.load(f)
    for index, (source, output, fmt, python_output) in enumerate(jobs):
        print("%s %%d" %% index)
        sys.stdout.flush()
        status = 1
        try:
            # without the plug-in of a node, the load would fail: delete the node, which is a load error
            project = natron.getInstance(0).loadProject(
                source, NatronEngine.Natron.MissingPluginsActionEnum.eMissingPluginsActionDelete)
            if project is None:
                raise RuntimeError("app.loadProject() failed")
            if project.projectLoadedWithErrors():
                print("ROUNDTRIP: the project loaded with errors")
                status = %d
            else:
                if fmt == "python":
                    saved = project.saveProjectAsPython(output)
                else:
                    saved = project.saveProjectCopy(
                        output, NatronEngine.Natron.ProjectFileFormatEnum.eProjectFileFormatText)
                if not saved:
                    raise RuntimeError("could not save " + output)
                if python_output and not project.saveProjectAsPython(python_output):
                    raise RuntimeError("could not save " + python_output)
                status = 0
        except Exception:  # pylint: disable=broad-except
            traceback.print_exc()
        sys.stderr.flush()
        print("%s %%d %%d" %% (index, status))
        sys.stdout.flush()
    natron.quit(0)


run_jobs()
''' % (JOB_BEGIN, LOAD_ERRORS, JOB_END)

# Elements that only repeat what the comparison checks: the counts of the
# lists, whose items are compared
IGNORED_TAGS = frozenset((
    "count", "item_version", "NodesCount", "KnobsCount", "ProjectKnobsCount",
    "UserPagesCount", "PagesCount", "NbChildren", "Children",
))
# Elements that must differ: the default of the creationDate parameter of the
# project (the time the session started), and what each save sets
# (Project::saveProjectInternal()): the date and the author. The creation time
# and the cache ID tag of the project (CreationDate, CacheIDTag), which the
# Python project keeps (App.setProjectCreationTime()), must not differ: the
# cache IDs and the node hashes include them
IGNORED_PATHS = frozenset((
    "/Project/{creationDate}/#0/Default",
    "/Project/{lastSaveDate}", "/Project/{lastAuthor}",
))
# The elements whose text names their list item (a node, a parameter)
KEY_TAGS = ("Plugin_script_name", "Name")
# The [Project] entry of the project paths: the folder of the file, which the
# project gets when it is loaded or saved (so it isn't always at the same place)
PROJECT_PATH_RE = re.compile(r"<Name>Project</Name><Value>[^<]*</Value>")


@dataclasses.dataclass
class AllowlistEntry:
    """A line of the allowlist, and how many differences it allowed."""
    issue: str
    path_pattern: str
    project_pattern: str
    uses: int = 0


class Allowlist:
    """The accepted differences, each with the issue that tracks it.

    Each line of the file: an issue (#N or owner/repo#N), a pattern of the
    path of a difference, and optionally a pattern of the project (its label:
    the path given on the command line, with forward slashes); the patterns
    are shell patterns (fnmatch: * also matches /). Lines that start with
    "# " are comments (a path has "#": no comment at the end of a line).
    """

    ISSUE_RE = re.compile(r"^([\w.-]+/[\w.-]+)?#[0-9]+$")

    def __init__(self, path):
        self.entries = []  # AllowlistEntry
        self._lock = threading.Lock()  # guards the uses of the entries (the jobs are threads)
        if not os.path.exists(path):
            return
        with open(path, encoding="utf-8") as f:
            for number, line in enumerate(f, 1):
                fields = line.split()
                if not fields or fields[0] == "#" or line.lstrip().startswith("# "):
                    continue
                if len(fields) not in (2, 3) or not self.ISSUE_RE.match(fields[0]):
                    raise ValueError("%s:%d: expected '<issue> <path pattern> [<project pattern>]'"
                                     % (path, number))
                self.entries.append(AllowlistEntry(*fields) if len(fields) == 3 else AllowlistEntry(*fields, "*"))

    def issue(self, project, difference_path):
        """The issue of the first entry that allows the difference, or None."""
        project = project.replace("\\", "/")
        with self._lock:
            return self._issue(project, difference_path)

    def _issue(self, project, difference_path):
        for entry in self.entries:
            if (fnmatch.fnmatchcase(difference_path, entry.path_pattern)
                    and fnmatch.fnmatchcase(project, entry.project_pattern)):
                entry.uses += 1
                return entry.issue
        return None


def _normalize_value(tag, text):
    """The text of an element, without what must differ."""
    text = (text or "").strip()
    if tag == "Value" and "<Name>Project</Name>" in text:
        text = PROJECT_PATH_RE.sub("", text)
    return text


def _same_value(a, b):
    """True if two texts are the same, or the same number."""
    if a == b:
        return True
    try:
        return float(a) == float(b)
    except ValueError:
        return False


def _key(element):
    """The name of a list item (a node, a parameter), or None."""
    for tag in KEY_TAGS:
        child = element.find(tag)
        if child is not None and child.text:
            return child.text.strip()
    return None


def _children(element, parent_path):
    """The children of element, by path segment: {segment: (path, child)}.

    Items with a name are keyed by it ({name}, {name}(user) for a user
    parameter, which the exporter writes in full), other items by their position
    (#n), other elements by their tag (with #n if the tag is repeated). The
    Value of an animated dimension is "Value(animated)": it is the value at
    the current frame, which only depends on the curve and on that frame.
    """
    animated = element.tag == "item" and element.findtext("HasAnimation") == "1"
    ret = {}
    positions = {}
    for child in element:
        if child.tag in IGNORED_TAGS:
            continue
        key = _key(child) if child.tag == "item" else None
        if key is not None:
            segment = "{%s}" % key
            if child.findtext("UserKnob") == "1":
                segment += "(user)"
        else:
            positions[child.tag] = positions.get(child.tag, -1) + 1
            segment = child.tag if child.tag != "item" else ""
            segment += "#%d" % positions[child.tag] if (child.tag == "item" or positions[child.tag]) else ""
            if animated and child.tag == "Value":
                segment = "Value(animated)"
        while segment in ret:  # two items with the same name
            segment += "'"
        path = "%s/%s" % (parent_path, segment)
        if path not in IGNORED_PATHS:
            ret[segment] = (path, child)
    return ret


def compare(a, b, path=""):
    """The differences between two XML elements, recursively.

    Items with a name are matched by name: the order of nodes, of parameters,
    and of the parameters of a user page, is not compared (the page order is:
    the "name" items of a node).

    Returns:
      A list of (path, description), e.g.
      ("/Project/NodesCollection/{Grp}/{amount}/#0/Value", "A '1.5', B '2'").
    """
    differences = []
    text_a = _normalize_value(a.tag, a.text)
    text_b = _normalize_value(b.tag, b.text)
    if not _same_value(text_a, text_b):
        differences.append((path, "A %r, B %r" % (_shorten(text_a), _shorten(text_b))))
    children_a = _children(a, path)
    children_b = _children(b, path)
    for segment, (child_path, child) in children_a.items():
        if segment not in children_b:
            differences += _only_in("A", child, child_path)
        else:
            differences += compare(child, children_b[segment][1], child_path)
    for segment, (child_path, child) in children_b.items():
        if segment not in children_a:
            differences += _only_in("B", child, child_path)
    return differences


def _only_in(side, element, path):
    """The differences of an element that only one file has.

    A user parameter is one difference, at its path. Otherwise, a file has
    only the parameters that have changes (see
    KnobHelper::hasModificationsForSerialization()): for a parameter, the
    changes it has, each at its path (a value that isn't the default, a
    disabled or secret parameter, an animation, an expression, a link), so
    that an allowlist entry for one of them doesn't allow the others.
    """
    if element.tag != "item" or element.find("Name") is None or element.find("Type") is None:
        return [(path, "only in %s%s" % (side, _summary(element)))]
    if element.findtext("UserKnob") == "1":
        # the exporter creates the user parameters: a missing one is lost, whatever its state
        return [(path, "only in %s: a user parameter%s" % (side, _summary(element)))]
    differences = []
    secret = element.find("Secret")
    if secret is not None and secret.text == "1":
        differences.append((path + "/Secret", "only in %s: secret" % side))
    for d, dimension in enumerate(element.findall("item")):
        changes = []
        if dimension.findtext("Enabled") == "0":
            changes.append(("Enabled", "disabled"))
        value, default = dimension.findtext("Value"), dimension.findtext("Default")
        if value is not None and default is not None and not _same_value(value.strip(), default.strip()):
            changes.append(("Value", "%r, default %r" % (_shorten(value.strip()), _shorten(default.strip()))))
        if dimension.findtext("HasAnimation") == "1":
            changes.append(("Curve", "animated"))
        if (dimension.findtext("Expression") or "").strip():
            changes.append(("Expression", repr(_shorten(dimension.findtext("Expression").strip()))))
        if dimension.findtext("HasMaster") == "1":
            changes.append(("HasMaster", "linked"))
        for tag, description in changes:
            differences.append(("%s/#%d/%s" % (path, d, tag), "only in %s: %s" % (side, description)))
    if not differences:
        differences.append((path, "only in %s%s" % (side, _summary(element))))
    return differences


# A check of compare(), on two small files: nodes and parameters in another
# order, the same numbers written differently, and three losses
SELF_TEST_A = """<Project><NodesCollection>
<item><Plugin_script_name>Dot1</Plugin_script_name><KnobsCount>2</KnobsCount>
<item><Name>a</Name><Type>Double</Type><Secret>0</Secret><item><Enabled>1</Enabled><Value>1</Value><Default>0</Default></item></item>
<item><Name>b</Name><Type>Double</Type><Secret>1</Secret><item><Enabled>1</Enabled><Value>0</Value><Default>0</Default></item></item>
</item>
<item><Plugin_script_name>Dot2</Plugin_script_name><Inputs_map><item><first>0</first><second>Dot1</second></item></Inputs_map></item>
</NodesCollection></Project>"""
SELF_TEST_B = """<Project><NodesCollection>
<item><Plugin_script_name>Dot2</Plugin_script_name><Inputs_map><item><first>0</first><second>Dot3</second></item></Inputs_map></item>
<item><Plugin_script_name>Dot1</Plugin_script_name><KnobsCount>1</KnobsCount>
<item><Name>a</Name><Type>Double</Type><Secret>0</Secret><item><Enabled>1</Enabled><Value>1.0e+00</Value><Default>0</Default></item></item>
</item>
<item><Plugin_script_name>Dot3</Plugin_script_name></item>
</NodesCollection></Project>"""
SELF_TEST_DIFFERENCES = [
    ("/NodesCollection/{Dot1}/{b}/Secret", "only in A: secret"),
    ("/NodesCollection/{Dot2}/Inputs_map/#0/second", "A 'Dot1', B 'Dot3'"),
    ("/NodesCollection/{Dot3}", "only in B"),
]


def _check_compare():
    """True if compare() finds the differences of SELF_TEST_A and SELF_TEST_B."""
    got = sorted(compare(ET.fromstring(SELF_TEST_A), ET.fromstring(SELF_TEST_B)))
    if got == SELF_TEST_DIFFERENCES:
        return True
    print("FAILED: compare() found %r instead of %r" % (got, SELF_TEST_DIFFERENCES))
    return False


def _shorten(text, length=200):
    return text if len(text) <= length else text[:length] + "..."


def _summary(element):
    """A short description of an element that only one file has."""
    if len(element) == 0:
        return ": %r" % _shorten(_normalize_value(element.tag, element.text))
    values = [_shorten(_normalize_value(e.tag, e.text), 40) for e in element.iter("Value")]
    return " (values %s)" % ", ".join(repr(v) for v in values[:8]) if values else ""


def _job_status(status, job):
    """The result of a step (job) whose end SAVE reported: "ok", "load errors" or a failure message."""
    _, output, _, python_output = job
    if status == 0 and os.path.isfile(output) and (not python_output or os.path.isfile(python_output)):
        return "ok"
    if status == LOAD_ERRORS:
        return "load errors"
    return "exit status %d" % status


def _parse_jobs(log, jobs):
    """The (status, log, False) of each step of jobs that the output log of SAVE reports, else None."""
    results = [None] * len(jobs)
    current, lines = None, []
    for line in log.split("\n"):
        words = line.split()
        if len(words) == 2 and words[0] == JOB_BEGIN:
            current, lines = int(words[1]), []
        elif len(words) == 3 and words[0] == JOB_END and current == int(words[1]):
            results[current] = (_job_status(int(words[2]), jobs[current]), "\n".join(lines), False)
            current = None
        elif current is not None:
            lines.append(line)
    return results


def _run_jobs(renderer, env, script, jobs, jobs_file, timeout):
    """Runs the steps of jobs ([(source, output, format, python_output)]) in one NatronRenderer process, see SAVE.

    The process is stopped when no step has ended for timeout seconds: the step that was running then runs alone, the
    steps after it run in a new process, in the same way, and if the step timed out alone too, those that load the same
    source fail without running, so that a hang costs about two timeouts. Every step that didn't end "ok" in a shared
    process (a failure, load errors, or no report), or all of them if the process crashed (an exit status other than 0,
    at exit too, which no step can be blamed for) or was stopped after every step had ended (a hang at exit), then runs
    again alone in a new process, with timeout, as every step ran before they ran together, and that result counts; a
    step whose process doesn't exit after it fails with "timeout: NatronRenderer didn't exit after its last step". A
    step that ended "ok" keeps its result: check_projects() confirms alone the projects whose files then differ.

    Returns:
      [(status, log, alone)] for each step: status is "ok", "load errors" or a failure message, log is its part of
      the output (all of it for a step that ran alone and didn't end), and alone is True if it ran alone.
    """
    def write(steps):
        with open(jobs_file, "w", encoding="utf-8") as f:
            json.dump(steps, f)
        return dict(env, RT_JOBS=jobs_file)

    def run_alone(step):
        exit_status, log = natronrunner.run(renderer + ["-t", script], write([step]), timeout)
        if exit_status is None and _parse_jobs(log, [step])[0]:
            return "timeout: NatronRenderer didn't exit after its last step", log, True
        if exit_status != 0:  # a crash, at exit too, or a timeout: the step fails with it
            return ("timeout" if exit_status is None else "exit status %d" % exit_status), log, True
        result = _parse_jobs(log, [step])[0]
        return (result[0], result[1], True) if result else ("exit status 0, the step not reported", log, True)

    if len(jobs) <= 1:
        return [run_alone(step) for step in jobs]
    exit_status, log = natronrunner.run_with_progress(renderer + ["-t", script], write(jobs), timeout,
                                                      lambda line: line.startswith(JOB_END + " "))
    # stopped for no progress (None): the steps that ended before the stop keep their results
    results = _parse_jobs(log, jobs) if exit_status in (0, None) else [None] * len(jobs)
    if exit_status is None and None not in results:
        # every step ended, and then the process didn't exit: as after a crash at exit, every step runs alone
        results = [None] * len(jobs)
    elif exit_status is None:
        stuck = results.index(None)  # the step that didn't end
        results[stuck] = run_alone(jobs[stuck])
        rest = list(range(stuck + 1, len(jobs)))
        if results[stuck][0] == "timeout":
            # its source hangs alone too: the other steps that load it would hang as well
            source = jobs[stuck][0]
            for i in rest:
                if jobs[i][0] == source:
                    results[i] = ("not run: loading %s timed out alone" % os.path.basename(source), "", True)
            rest = [i for i in rest if jobs[i][0] != source]
        for i, result in zip(rest, _run_jobs(renderer, env, script, [jobs[i] for i in rest], jobs_file, timeout)):
            results[i] = result
    return [result if result and (result[0] == "ok" or result[2]) else run_alone(step)
            for step, result in zip(jobs, results)]


def _saved_before_26(path):
    """True if the .ntp at path was saved by Natron 2.5 or older.

    The version is in the first lines of a text .ntp: VersionMajor and
    VersionMinor since Natron 2.3, the NatronVersion string before ("Natron
    v2.0.5 ..."), none before Natron 1.0. A binary .ntp is read as one of
    Natron 2.6 or later, which every difference fails.
    """
    with open(path, "rb") as f:
        head = f.read(4096).decode("latin-1")
    if "<boost_serialization" not in head:
        return False
    major, minor = re.search(r"<VersionMajor>(\d+)<", head), re.search(r"<VersionMinor>(\d+)<", head)
    if major and minor:
        return (int(major.group(1)), int(minor.group(1))) < (2, 6)
    named = re.search(r"<NatronVersion>Natron v(\d+)\.(\d+)", head)
    if named:
        return (int(named.group(1)), int(named.group(2))) < (2, 6)
    return True


@dataclasses.dataclass
class Check:
    """The files of the check of one project P, see check_project()."""
    project: str
    label: str
    next_to_project: bool
    file_a: str
    file_a2: str
    file_b: str
    python_file: str
    # P is a .ntp of Natron 2.5 or older: step 3 reloads A
    reloads_a: bool

    @classmethod
    def create(cls, project, label, next_to_project, work_dir):
        """The check of project, with its files in work_dir, a new folder (and P.py next to P with next_to_project)."""
        os.makedirs(work_dir)
        if next_to_project:
            python_file = os.path.splitext(project)[0] + ".ntp-python-roundtrip.py"
        else:
            python_file = os.path.join(work_dir, "P.py")
        return cls(project, label, next_to_project, os.path.join(work_dir, "A.ntp"), os.path.join(work_dir, "A2.ntp"),
                   os.path.join(work_dir, "B.ntp"), python_file,
                   not natronrunner.is_python_project(project) and _saved_before_26(project))

    def first_steps(self):
        """Step 1, [(source, output, format, python_output)]: it reads P, and saves A and P.py from the same load."""
        return [(self.project, self.file_a, "text", self.python_file)]

    def last_steps(self):
        """Steps 2 and 3: they read what step 1 saved."""
        steps = [(self.python_file, self.file_b, "text", None)]
        return steps + [(self.file_a, self.file_a2, "text", None)] if self.reloads_a else steps


def check_project(check, results, allowlist, keep):
    """Compares A and B of one project, from the results of its steps.

    Args:
      check: the Check of the project.
      results: [(source, output, format, python_output, status, log)] of its steps, in order: status is "ok", "load
        errors" or a failure message (see _run_jobs()); the steps after a step that ends the check are not read.
      allowlist: the Allowlist.
      keep: the folder where A, B, A2 and P.py are copied if they differ, or None.

    Returns:
      (result, report, failed): result is "pass", "fail" or "skip", and failed the (path, description) of the
      differences that failed it.
    """
    label = check.label
    lines = ["*** %s" % label]
    file_a, file_a2, file_b, python_file = check.file_a, check.file_a2, check.file_b, check.python_file
    try:
        differences = None
        for source, _, fmt, _, status, log in results:
            if status != "ok":
                lines.append(log)
                if status == "load errors" and source == check.project:
                    lines.append("SKIP: %s loads with errors" % label)
                    return "skip", lines, []
                if source != python_file:
                    lines.append("FAIL: %s: loading %s and saving it as %s: %s"
                                 % (label, os.path.basename(source), fmt, status))
                    return "fail", lines, []
                # the Python project doesn't load: a loss, which the allowlist may have
                differences = [(LOAD_FAILURE_PATH, "the Python project didn't load: %s" % status)]
        restored_as_26 = set()
        try:
            if differences is None:
                root_b = ET.parse(file_b).getroot()
                differences = compare(ET.parse(file_a).getroot(), root_b)
                if check.reloads_a and differences:
                    # what A2 has as B has it: restored as Natron 2.6 restores it (see the module docstring)
                    restored_as_26 = {path for path, _ in differences} - {
                        path for path, _ in compare(ET.parse(file_a2).getroot(), root_b)}
        except ET.ParseError as e:
            lines.append("FAIL: %s: %s" % (label, e))
            return "fail", lines, []
        failed = []
        for path, description in differences:
            issue = allowlist.issue(label, path)
            if path in restored_as_26:
                lines.append("  restored as Natron 2.6 restores it, as its .ntp (A2): %s: %s" % (path, description))
            elif issue:
                lines.append("  allowed (%s): %s: %s" % (issue, path, description))
            else:
                lines.append("  %s: %s" % (path, description))
                failed.append((path, description))
        if failed and keep:
            keep_dir = os.path.join(keep, re.sub(r"[^\w.-]", "_", label))
            os.makedirs(keep_dir, exist_ok=True)
            for f in (file_a, file_a2, file_b, python_file):
                if os.path.exists(f):
                    shutil.copy(f, keep_dir)
        lines.append("%s: %s" % ("FAIL" if failed else "PASS", label))
        return ("fail" if failed else "pass"), lines, failed
    finally:
        if check.next_to_project and os.path.exists(python_file):
            os.remove(python_file)


def check_projects(checks, renderer, env, script, jobs_file, timeout, allowlist, keep):
    """Runs the steps of checks (Check) in two NatronRenderer processes, step 1, then steps 2 and 3.

    A project that fails with a step that ran in a shared process (on a difference between its files, most often) is
    checked again with each of its steps alone, and that result counts: a state that an earlier project or step left
    in the process can't fail it. A project that passes in a shared process is not checked again.

    Returns:
      [(result, report, shared)] for each check, see check_project(): shared is, for a project that passed only
      alone, the (path, description) of the differences that failed it in the shared process, else [].
    """
    def run(steps):
        return _run_jobs(renderer, env, script, steps, jobs_file, timeout)

    def results_of(check, first, last):
        """[(source, output, format, python_output, status, log)] of the steps of check, and True if one ran in a shared
        process."""
        steps = check.first_steps() + (check.last_steps() if last is not None else [])
        results = first + (last or [])
        return [step + result[:2] for step, result in zip(steps, results)], not all(r[2] for r in results)

    def going_on(first):
        # steps 2 and 3 only if step 1 saved its files: else the check ends there
        return all(status == "ok" for status, _, _ in first)

    first = run([step for c in checks for step in c.first_steps()])
    counts = [len(c.first_steps()) for c in checks]
    first = [first[sum(counts[:i]):sum(counts[:i + 1])] for i in range(len(checks))]
    on = [i for i in range(len(checks)) if going_on(first[i])]
    last = run([step for i in on for step in checks[i].last_steps()])
    reports = []
    for i, check in enumerate(checks):
        check_last = None
        if i in on:
            count = len(check.last_steps())
            check_last, last = last[:count], last[count:]
        results, shared = results_of(check, first[i], check_last)
        # files are kept only from the check that counts
        result, report, failed = check_project(check, results, allowlist, None if shared else keep)
        shared_failed = []
        if result == "fail" and shared:
            shared_failed = failed
            alone_first = [r for step in check.first_steps() for r in run([step])]
            alone_last = [r for step in check.last_steps() for r in run([step])] if going_on(alone_first) else None
            result, report, _ = check_project(check, results_of(check, alone_first, alone_last)[0], allowlist, keep)
            report.insert(1, "  checked again with each step alone, after it failed in a shared process:"
                             " this result counts")
            if result != "fail":
                report.append("  (it failed in a shared process: a state that an earlier project or step left"
                              " there changed its files)")
                report += ["  in the shared process: %s: %s" % difference for difference in shared_failed]
        reports.append((result, report, shared_failed if result != "fail" else []))
    return reports


def _builtin_corpus(renderer, env, tmp_dir):
    """Builds the project of natronprojectpython.py; returns the built-in corpus.

    Returns:
      [(path, label, False)], or None if the project could not be built.
    """
    built_dir = os.path.join(tmp_dir, "built")
    os.mkdir(built_dir)
    files = natronprojectpython.write_test_files(built_dir, env)
    if not natronprojectpython.run_renderer(renderer + ["-t", files["build"]], env):
        return None
    corpus = [(files["textntp"], "ProjectPythonTest.ntp", False), (files["first"], "ProjectPythonTest.py", False)]
    for name in sorted(os.listdir(DATA_DIR)):
        path = os.path.join(DATA_DIR, name)
        if name.endswith(".ntp") or (name.endswith(".py") and natronrunner.is_python_project(path)):
            corpus.append((path, "Tests/data/" + name, False))
    return corpus


def _parse_args(argv):
    parser = argparse.ArgumentParser(usage=__doc__.split("\n\n", 2)[1])
    parser.add_argument("renderer")
    parser.add_argument("projects", nargs="*")
    parser.add_argument("--debugger", action="store_true")
    parser.add_argument("--builtin", action="store_true")
    parser.add_argument("--ofx-path", default="")
    parser.add_argument("--projects-from")
    parser.add_argument("--allowlist", default=DEFAULT_ALLOWLIST)
    parser.add_argument("--next-to-project", action="store_true")
    parser.add_argument("--jobs", type=int, default=1)
    parser.add_argument("--timeout", type=float, default=TIMEOUT)
    parser.add_argument("--keep")
    parser.add_argument("--report-unused", action="store_true")
    return parser.parse_intermixed_args(argv)


def main(argv):
    """Runs the check, see the module docstring.

    Returns:
      The exit status.
    """
    options = _parse_args(argv[1:])
    if not _check_compare():
        return 1
    allowlist = Allowlist(options.allowlist)
    renderer = natronrunner.wrapper(["--debugger"] if options.debugger else []) + [
        options.renderer, "--no-settings"]
    tmp_dir = os.path.realpath(tempfile.mkdtemp(prefix="natron-ntp-python-roundtrip-"))
    try:
        env = natronrunner.natron_env(tmp_dir)
        # the test PyPlugs (Tests/data/pyplugs), which Tests/data/PyPlugInnerLayout-2.6.ntp uses
        env["NATRON_PLUGIN_PATH"] = os.pathsep.join(
            [p for p in env.get("NATRON_PLUGIN_PATH", "").split(os.pathsep) if p] + [PYPLUGS_DIR])
        builtin_env = dict(env)
        if options.ofx_path:
            builtin_env["OFX_PLUGIN_PATH"] = os.pathsep.join(
                [options.ofx_path] + [p for p in env.get("OFX_PLUGIN_PATH", "").split(os.pathsep) if p])
        script = os.path.join(tmp_dir, "save.py")
        with open(script, "w", encoding="utf-8") as f:
            f.write(SAVE)
        projects = list(options.projects)
        if options.projects_from:
            with open(options.projects_from, encoding="utf-8") as f:
                projects += [line.strip() for line in f if line.strip()]
        corpus = []
        if options.builtin or not projects:
            corpus = _builtin_corpus(renderer, builtin_env, tmp_dir)
            if corpus is None:
                print("FAILED: could not build the project of natronprojectpython.py")
                return 1
        # the built-in projects get the test plug-ins (builtin_env), the others don't (env)
        corpus = [(path, label, next_to_project, True) for path, label, next_to_project in corpus]
        corpus += [(os.path.abspath(p), p, options.next_to_project, False) for p in projects]
        checks = [Check.create(project, label, next_to_project, os.path.join(tmp_dir, "p%d" % index))
                  for index, (project, label, next_to_project, _) in enumerate(corpus)]
        # the projects of each job, every jobs-th one (the corpus is sorted, and the slow ones are not together); one
        # disk cache (and OpenFX plug-in cache) per job: concurrent Natrons must not share one (#1569)
        jobs = max(1, min(options.jobs, len(checks)))

        def run_job(job):
            """{index: report} of the projects of job: the built-in ones, then the others, each set in its own
            NatronRenderer processes, with its own OFX_PLUGIN_PATH and plug-in cache."""
            reports = {}
            for builtin in (True, False):
                indices = [i for i in range(job, len(checks), jobs) if corpus[i][3] == builtin]
                if not indices:
                    continue
                cache = os.path.join(tmp_dir, "cache%d%s" % (job, "-builtin" if builtin else ""))
                job_reports = check_projects([checks[i] for i in indices], renderer,
                                             dict(builtin_env if builtin else env, NATRON_DISK_CACHE_PATH=cache),
                                             script, os.path.join(tmp_dir, "jobs%d.json" % job), options.timeout,
                                             allowlist, options.keep)
                reports.update(zip(indices, job_reports))
            return reports

        with concurrent.futures.ThreadPoolExecutor(max_workers=jobs) as pool:
            reports = list(pool.map(run_job, range(jobs)))
        results = {"pass": [], "fail": [], "skip": []}
        alone = []  # the projects that passed only alone: (label, the paths that failed them in a shared process)
        for index, check in enumerate(checks):
            result, lines, shared_failed = reports[index % jobs][index]
            print("\n".join(lines))
            sys.stdout.flush()
            results[result].append(check.label)
            if shared_failed:
                alone.append((check.label, [path for path, _ in shared_failed]))
        print("\n*** %d passed, %d failed, %d skipped" % tuple(len(results[r]) for r in ("pass", "fail", "skip")))
        keys = [label for label, paths in alone if any(p.endswith(("/CacheID", "/KnobsAge")) for p in paths)]
        print("%d passed only alone, after a difference in a shared process; %d of them on a cache ID or a knobs age%s"
              % (len(alone), len(keys), ":" if alone else ""))
        for label, paths in alone:
            print("  %s%s: %s" % ("CACHE KEYS " if label in keys else "", label, ", ".join(paths)))
        for result in ("fail", "skip"):
            for label in results[result]:
                print("%s: %s" % (result.upper(), label))
        unused = [entry for entry in allowlist.entries if not entry.uses]
        print("%d allowlist entries not used (fixed, or not in this corpus)%s"
              % (len(unused), ":" if unused and options.report_unused else ""))
        if options.report_unused:
            for entry in unused:
                print("  not used: %s %s %s" % (entry.issue, entry.path_pattern, entry.project_pattern))
        if results["fail"]:
            return 1
        if not results["pass"]:
            print("SKIPPED: no project loaded")
            return natronrunner.SKIP
        return 0
    finally:
        shutil.rmtree(tmp_dir, ignore_errors=True)


if __name__ == "__main__":
    sys.exit(main(sys.argv))
