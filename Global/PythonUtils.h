/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#ifndef NATRON_GLOBAL_PYTHONUTILS_H
#define NATRON_GLOBAL_PYTHONUTILS_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include <string>
#include <vector>

#include "../Global/Macros.h"

#define PY_VERSION_STRINGIZE_(major, minor) \
# major "." # minor

#define PY_VERSION_STRINGIZE(major, minor) \
PY_VERSION_STRINGIZE_(major, minor)

#define NATRON_PY_VERSION_STRING PY_VERSION_STRINGIZE(PY_MAJOR_VERSION, PY_MINOR_VERSION)


#define PY_VERSION_STRINGIZE_NO_DOT_(major, minor) \
# major # minor

#define PY_VERSION_STRINGIZE_NO_DOT(major, minor) \
PY_VERSION_STRINGIZE_NO_DOT_(major, minor)

#define NATRON_PY_VERSION_STRING_NO_DOT PY_VERSION_STRINGIZE_NO_DOT(PY_MAJOR_VERSION, PY_MINOR_VERSION)

NATRON_NAMESPACE_ENTER

NATRON_PYTHON_NAMESPACE_ENTER

/**
 * @brief Sets PYTHONNOUSERSITE and PYTHONPATH for the Python bundled with Natron.
 * @returns The Python home of the bundled Python, or an empty string if there is none.
 **/
std::wstring setupPythonEnv(const std::string& binPath);

/**
 * @brief Whether setupPythonEnv() changed PYTHONPATH. If it did, *value is PYTHONPATH as it was before Natron (or the
 * Natron process that started this one) added the directories of the bundled Python, possibly empty: for programs
 * that run another Python, such as a debugger.
 **/
bool pythonPathWithoutBundledPython(std::string* value);

/**
 * @brief Must be called after setupPythonEnv(): initializes Python (with PyConfig, PEP 587)
 * with the program name commandLineArgsWide[0], the given Python home (if not empty) and the
 * user site disabled, then sets sys.argv to commandLineArgsWide and prepends the directory of
 * commandLineArgsWide[0] to sys.path.
 * @returns A pointer to the main module
 **/
PyObject* initializePython3(const std::vector<wchar_t*>& commandLineArgsWide,
                            const std::wstring& pythonHome);

/**
 * @brief Must be called after setupPythonEnv(): the equivalent of Py_Main(argc, argv), with
 * the given Python home (if not empty).
 * @returns The exit status
 **/
int runPythonMain(int argc, wchar_t** argv, const std::wstring& pythonHome);

std::string PyStringToStdString(PyObject* obj);

/**
 * @brief Lets shiboken2 5.15 raise TypeError for wrong argument types with Python >= 3.14 (#1860).
 *
 * Shiboken builds the message of that TypeError from the function's signatures, with inspect.
 * shiboken2's signature loader replaces inspect.formatannotation with a function that doesn't take
 * the quote_annotation_strings argument that Python >= 3.14 passes: building the message fails, and
 * Shiboken calls Py_FatalError ("seterror_argument did not receive a result") instead of raising.
 * Call this once the loader has run: only if formatting a signature fails, it wraps the replacement
 * so that it takes the new argument, and honours it as Python 3.14's own inspect.formatannotation.
 * Takes the GIL. A failure is not fatal: it prints a warning and the Python error to stderr.
 **/
void fixShiboken2FormatAnnotation();

/**
 * @brief The same as fixShiboken2FormatAnnotation() (only with Python >= 3.14), for an interpreter
 * that has not imported shiboken2 yet (natron-python, #2127): it runs right after shiboken2 is
 * imported, if it ever is. Nothing else changes: no module is imported, and nothing is printed.
 * If the workaround fails, it prints a warning and the import of shiboken2 still succeeds.
 **/
void fixShiboken2FormatAnnotationOnImport();

NATRON_PYTHON_NAMESPACE_EXIT

NATRON_NAMESPACE_EXIT

#endif // ifndef NATRON_GLOBAL_PYTHONUTILS_H
