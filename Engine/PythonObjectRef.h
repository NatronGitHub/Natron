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

#ifndef NATRON_ENGINE_PYTHONOBJECTREF_H
#define NATRON_ENGINE_PYTHONOBJECTREF_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include <string>

#include "Global/Macros.h"

#include "Engine/AppManager.h" // PythonGILLocker

NATRON_NAMESPACE_ENTER

/**
 * @brief Owns a new reference to a Python object (e.g. the result of NATRON_PYTHON_NAMESPACE::getAttrRecursive()), and
 * releases it, with the GIL held, when it goes out of scope (R.1, an exception included). A null object is allowed.
 * It can be moved (returned by value), not copied.
 **/
class PythonObjectRef
{
public:
    explicit PythonObjectRef(PyObject* newReference = nullptr)
        : _obj(newReference)
    {
    }

    ~PythonObjectRef()
    {
        reset();
    }

    PythonObjectRef(const PythonObjectRef&) = delete;
    PythonObjectRef& operator=(const PythonObjectRef&) = delete;

    PythonObjectRef(PythonObjectRef&& other) noexcept
        : _obj(other._obj)
    {
        other._obj = nullptr;
    }

    PythonObjectRef& operator=(PythonObjectRef&& other) noexcept
    {
        if (this != &other) {
            reset();
            _obj = other._obj;
            other._obj = nullptr;
        }

        return *this;
    }

    PyObject* get() const
    {
        return _obj;
    }

private:
    void reset() noexcept
    {
        // the interpreter may be finalized (see PythonGILLocker): the object went away with it
        if ( _obj && Py_IsInitialized() ) {
            PythonGILLocker pgl;
            Py_DECREF(_obj);
        }
        _obj = nullptr;
    }

    PyObject* _obj;
};

namespace NATRON_PYTHON_NAMESPACE {
/**
 * @brief Given a fullyQualifiedName, e.g: app1.Group1.Blur1
 * this function returns the PyObject attribute of Blur1 if it is defined, or Group1 otherwise
 * If app1 or Group1 does not exist at this point, this is a failure.
 * The result owns its reference: an attribute may be computed on each access (a bound method), and then nothing
 * else keeps it alive.
 **/
PythonObjectRef getAttrRecursive(const std::string& fullyQualifiedName, PyObject* parentObj, bool* isDefined);
} // namespace NATRON_PYTHON_NAMESPACE

NATRON_NAMESPACE_EXIT

#endif // NATRON_ENGINE_PYTHONOBJECTREF_H
