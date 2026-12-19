/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// Regression tests of AppInstance::loadPythonScript() (the script given on the command line, or with --onload):
// - https://github.com/NatronGitHub/Natron/issues/1276: it returned true when a script (without createInstance())
//   raised an exception, so NatronRenderer rendered and exited with status 0 after a Python error;
// - https://github.com/NatronGitHub/Natron/issues/2785: the script's directory was written into Python source
//   without escaping, and a script with createInstance() was imported by its file name, which failed for a name
//   that is not a module name (my-script.py) or that another module has (os.py).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QFile>
#include <QtCore/QFileInfo>
#include <QtCore/QString>
#include <QtCore/QStringList>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"

NATRON_NAMESPACE_USING

namespace {
// Writes a script into dir and returns its file info.
QFileInfo
writeScript(const QTemporaryDir& dir,
            const char* name,
            const char* content)
{
    QString path = QDir( dir.path() ).filePath( QString::fromUtf8(name) );
    QFile f(path);

    EXPECT_TRUE( f.open(QIODevice::WriteOnly | QIODevice::Truncate) );
    f.write( QByteArray(content) );
    f.close();

    return QFileInfo(path);
}
} // anonymous namespace

TEST(LoadPythonScript, ReturnValue)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );

    // A plain script, run in __main__
    EXPECT_TRUE( app->loadPythonScript( writeScript(dir, "natronTest1276Ok.py", "natronTest1276Value = 1\n") ) );
    EXPECT_FALSE( app->loadPythonScript( writeScript(dir, "natronTest1276Raise.py",
                                                     "print('natronTest1276Raise.py: the RuntimeError below is expected')\n"
                                                     "raise RuntimeError('expected error, see issue 1276')\n") ) )
        << "a script that raises an exception must fail";

    // A script with createInstance(), imported as a module
    EXPECT_TRUE( app->loadPythonScript( writeScript(dir, "natronTest1276CreateOk.py",
                                                    "def createInstance(app, group):\n"
                                                    "    pass\n") ) );
    EXPECT_FALSE( app->loadPythonScript( writeScript(dir, "natronTest1276CreateRaise.py",
                                                     "def createInstance(app, group):\n"
                                                     "    print('natronTest1276CreateRaise.py: the RuntimeError below is expected')\n"
                                                     "    raise RuntimeError('expected error, see issue 1276')\n") ) );

    // Clean up what the scripts left in Python: the directory added to sys.path, the imported modules, the variable
    std::string err;
    const std::string dirPath = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral( dir.path() ).toStdString();
    const std::string cleanup =
        "import sys, __main__\n"
        "while " + dirPath + " in sys.path:\n"
        "    sys.path.remove(" + dirPath + ")\n"
        "for m in [m for m in sys.modules if m.startswith('natronTest1276')]:\n"
        "    del sys.modules[m]\n"
        "__main__.__dict__.pop('natronTest1276Value', None)\n"
        "assert not [m for m in sys.modules if m.startswith('natronTest1276')]\n";
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(cleanup, &err, 0) ) << err;
}

// NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral() writes a string as a Python literal that evaluates to it (#2785):
// quotes, backslashes, control and non-printable characters, characters outside the BMP.
TEST(LoadPythonScript, PythonStringLiteral)
{
    const std::vector<QString> strings = {
        QString(),
        QString::fromUtf8("/home/O'Brien/Natron"),
        QString::fromUtf8("a \"quoted\" name"),
        QString::fromUtf8("C:\\Users\\x\\"), // ends with a backslash
        QString::fromUtf8("new\nline\ttab\rreturn\a\b\f\v"),
        QString::fromUtf8("\x01 control, \xc3\xa9 accent, \xe2\x80\x8b zero width space"),
        QString::fromUtf8("\xf0\x9f\x98\x80 outside the BMP"),
        QString::fromUtf8("''' and \"\"\""),
    };
    PythonGILLocker pgl;
    PyObject* globals = PyDict_New(); // new reference
    ASSERT_TRUE(globals != NULL);
    for (const QString& str : strings) {
        const std::string literal = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral(str).toStdString();
        PyObject* value = PyRun_String(literal.c_str(), Py_eval_input, globals, globals); // new reference
        if (!value) {
            ADD_FAILURE() << literal << ": " << NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::takePythonException();
            continue;
        }
        const char* utf8 = PyUnicode_Check(value) ? PyUnicode_AsUTF8(value) : NULL;
        EXPECT_TRUE(utf8 != NULL) << literal;
        if (utf8) {
            EXPECT_EQ( str.toStdString(), std::string(utf8) ) << literal;
        }
        PyErr_Clear();
        Py_DECREF(value);
    }
    Py_DECREF(globals);
}

// A script in a directory whose name has an apostrophe (and, where the file system allows them, double quotes and
// backslashes) can import its neighbours; a script with createInstance() loads from its file even when its name
// is not a module name or is the name of another module, which stays, a built-in one (sys, time) included (#2785).
// As after "import <name>", a script whose name is free runs its top-level code once, and a later load reuses it.
TEST(LoadPythonScript, PathsAndNames)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ASSERT_TRUE( bool(app) );
    QTemporaryDir tmp;
    ASSERT_TRUE( tmp.isValid() );
#ifdef Q_OS_WIN
    const QString subdir = QString::fromUtf8("natron 2785 O'Brien");
#else
    const QString subdir = QString::fromUtf8("natron 2785 O'Brien \"quoted\" back\\slash");
#endif
    ASSERT_TRUE( QDir( tmp.path() ).mkdir(subdir) );
    const QString path = QDir( tmp.path() ).filePath(subdir);
    QFile helper( QDir(path).filePath( QString::fromUtf8("natronTest2785Helper.py") ) );
    ASSERT_TRUE( helper.open(QIODevice::WriteOnly | QIODevice::Truncate) );
    helper.write("VALUE = 42\n");
    helper.close();
    QFile script( QDir(path).filePath( QString::fromUtf8("natronTest2785Plain.py") ) );
    ASSERT_TRUE( script.open(QIODevice::WriteOnly | QIODevice::Truncate) );
    script.write("import natronTest2785Helper\n"
                 "natronTest2785Value = natronTest2785Helper.VALUE\n");
    script.close();
    const char* const created = "import __main__\n"
                                "__main__.natronTest2785Runs.append(__file__)\n"
                                "def createInstance(app, group):\n"
                                "    import __main__\n"
                                "    __main__.natronTest2785Created.append(__file__)\n";
    QFile dashed( QDir(path).filePath( QString::fromUtf8("natron-test-2785.py") ) );
    ASSERT_TRUE( dashed.open(QIODevice::WriteOnly | QIODevice::Truncate) );
    dashed.write(created);
    dashed.close();
    QStringList files;
    files << dashed.fileName();
    // modules of the standard library: os has a __file__, sys and time are built in (they have none)
    for (const char * other : {"os.py", "sys.py", "time.py"}) {
        QFile f( QDir(path).filePath( QString::fromUtf8(other) ) );
        ASSERT_TRUE( f.open(QIODevice::WriteOnly | QIODevice::Truncate) );
        f.write(created);
        f.close();
        files << f.fileName();
    }

    std::string err;
    ASSERT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("natronTest2785Created = []\n"
                                                                                  "natronTest2785Runs = []\n", &err, 0) ) << err;

    // the directory goes into sys.path as it is: the script imports its neighbour
    EXPECT_TRUE( app->loadPythonScript( QFileInfo( script.fileName() ) ) );
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("assert natronTest2785Value == 42\n", &err, 0) ) << err;

    // createInstance() of a script that is not a module name, then of those named as modules of the standard library,
    // then of the first one again
    std::string literals;
    for (const QString& f : files) {
        EXPECT_TRUE( app->loadPythonScript( QFileInfo(f) ) ) << f.toStdString();
        literals += NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral( QFileInfo(f).absoluteFilePath() ).toStdString() + ", ";
    }
    EXPECT_TRUE( app->loadPythonScript( QFileInfo( dashed.fileName() ) ) );
    const std::string dashedLiteral = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral( QFileInfo( dashed.fileName() ).absoluteFilePath() ).toStdString();
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript("import sys, os, time\n"
                                                                                  "assert natronTest2785Created == [" + literals + dashedLiteral + "], natronTest2785Created\n"
                                                                                  // the second load of the same file reuses its module
                                                                                  "assert natronTest2785Runs == [" + literals + "], natronTest2785Runs\n"
                                                                                  // in sys.modules, as after an import
                                                                                  "assert sys.modules['natron-test-2785'].__file__ == " + dashedLiteral + "\n"
                                                                                  // the modules of the standard library stay
                                                                                  "assert sys.modules['os'] is os and hasattr(os, 'path'), os\n"
                                                                                  "assert sys.modules['sys'] is sys and hasattr(sys, 'path'), sys\n"
                                                                                  "assert sys.modules['time'] is time and hasattr(time, 'sleep'), time\n",
                                                                                  &err, 0) ) << err;

    const std::string dirPath = NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::pythonStringLiteral(path).toStdString();
    const std::string cleanup =
        "import sys, __main__\n"
        "while " + dirPath + " in sys.path:\n"
        "    sys.path.remove(" + dirPath + ")\n"
        "for m in ['natronTest2785Helper', 'natron-test-2785']:\n"
        "    sys.modules.pop(m, None)\n"
        "for v in ['natronTest2785Value', 'natronTest2785Created', 'natronTest2785Runs', 'natronTest2785Helper', 'natron-test-2785']:\n"
        "    __main__.__dict__.pop(v, None)\n";
    EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(cleanup, &err, 0) ) << err;
}
