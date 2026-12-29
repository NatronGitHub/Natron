# -*- coding: utf-8 -*-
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

"""Headless test: Python is in its UTF-8 mode (PEP 540) under the C locale, and PYTHONUTF8 decides when it is set.

NatronRenderer started without LANG or LC_ALL (in a container, on a render farm) runs under the C locale.
Python must then be in its UTF-8 mode, as the python executable is: before, Natron turned that mode off and
ignored PYTHONUTF8, and a script raised UnicodeEncodeError on the first non-ASCII file name or print().

Tests/CMakeLists.txt runs this script four times:
- headless.python_utf8_c_locale, LC_ALL=C: the mode is on;
- headless.python_utf8_forced, PYTHONUTF8=1 (the user's locale): the mode is on, Windows included;
- headless.python_utf8_off, LC_ALL=C and PYTHONUTF8=0: the mode is off, as the user asked;
- headless.python_utf8_invalid, LC_ALL=C and PYTHONUTF8=yes: Natron ignores the value (Python alone would
  exit) and the mode is on, as under the C locale.

The expected mode comes from the environment: PYTHONUTF8 when it is 0 or 1, else on with Python 3.15 or
later (PEP 686: on by default), else on under a C or POSIX locale (LC_ALL, LC_CTYPE or LANG, the first one
set), except on Windows. Under another locale and without PYTHONUTF8 the test skips: the mode is then off,
and nothing here depends on it.
When the mode is on (and on Windows, where file names are UTF-8 anyway, PEP 529), a file is written, listed
and read back in a directory with a non-ASCII name; when it is on, non-ASCII text is printed too.
"""

import os
import shutil
import sys
import tempfile

import natronheadless

NAME = "Fr\u00f6g \u00e9t\u00e9 \u65e5\u672c"  # "Frög été 日本"


def expected_utf8_mode():
    """The UTF-8 mode that Python must be in, from the environment (see the module docstring).

    Raises natronheadless.Skipped under a locale other than C or POSIX without PYTHONUTF8.
    """
    forced = os.environ.get("PYTHONUTF8")
    if forced in ("0", "1"):
        return int(forced)
    if sys.version_info >= (3, 15):
        return 1  # on by default, under any locale and on Windows (PEP 686)
    if sys.platform == "win32":
        return 0
    locale_name = next((os.environ[v] for v in ("LC_ALL", "LC_CTYPE", "LANG") if os.environ.get(v)), "C")
    if locale_name not in ("C", "POSIX"):
        raise natronheadless.Skipped("run under LC_ALL=C or with PYTHONUTF8=0 or 1, not under the locale %r"
                                     % locale_name)
    return 1


def main(app):
    """Checks the UTF-8 mode, then a non-ASCII file name and print() when it is on (or on Windows)."""
    del app  # unused
    expected = expected_utf8_mode()
    natronheadless.check(sys.flags.utf8_mode == expected,
                         "sys.flags.utf8_mode is %d, expected %d (LC_ALL=%r, LANG=%r, PYTHONUTF8=%r)"
                         % (sys.flags.utf8_mode, expected, os.environ.get("LC_ALL"), os.environ.get("LANG"),
                            os.environ.get("PYTHONUTF8")))
    # Natron's handling of an invalid PYTHONUTF8 must not turn the other environment variables off
    natronheadless.check(not sys.flags.ignore_environment, "sys.flags.ignore_environment is set")
    if not expected and sys.platform != "win32":
        return  # PYTHONUTF8=0: the locale's encoding, ASCII under C, as the user asked
    natronheadless.check(sys.getfilesystemencoding().lower().replace("_", "-") == "utf-8",
                         "file system encoding: %s" % sys.getfilesystemencoding())
    folder = tempfile.mkdtemp(prefix="natron-test-utf8-")
    try:
        directory = os.path.join(folder, NAME)
        os.makedirs(directory)
        path = os.path.join(directory, NAME + ".txt")
        with open(path, "w", encoding="utf-8") as f:
            f.write(NAME)
        natronheadless.check(os.listdir(directory) == [NAME + ".txt"], "listed: %r" % os.listdir(directory))
        with open(path, encoding="utf-8") as f:
            natronheadless.check(f.read() == NAME, "read back from %r" % path)
    finally:
        shutil.rmtree(folder, ignore_errors=True)
    if expected:
        print("UTF-8 output: " + NAME)


natronheadless.run(main)
