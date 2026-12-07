"""natron-python: a PySide function called with an argument of the wrong type raises TypeError (#2127).

Run by natron-python (ctest test natron_python.wrong_argument_type) with the PySide module of the
build (PySide2 or PySide6) as argument; natron-python does not run Natron's Python initialization.
With shiboken2 5.15 and Python >= 3.14, the call aborted with
"Fatal Python error: SetError_Argument: seterror_argument did not receive a result" (#1860), and
formatting the signature of an annotated Python function failed with TypeError.
"""
import importlib
import importlib.util
import inspect
import sys

# An "is it installed?" check before the import must not turn natron-python's workaround off.
importlib.util.find_spec("shiboken2")
QtCore = importlib.import_module(sys.argv[1] + ".QtCore")


def annotated(value: int, name: str = "") -> bool:
    """A function with annotations, for inspect.signature()."""
    return bool(value) and bool(name)


def main():
    # natron-python wraps shiboken2's formatannotation only where it fails (shiboken2 and Python >= 3.14)
    print("shiboken2 formatannotation workaround active: %s"
          % ("_natron_fix_shiboken_formatannotation" in inspect.formatannotation.__qualname__))
    obj = QtCore.QObject()
    try:
        obj.setObjectName(123)
    except TypeError:
        pass
    else:
        raise AssertionError("QObject.setObjectName(123) did not raise TypeError")
    signature = str(inspect.signature(annotated))
    if signature != "(value: int, name: str = '') -> bool":
        raise AssertionError(signature)
    # PySide still works after the error
    obj.setObjectName("name")
    if obj.objectName() != "name":
        raise AssertionError(obj.objectName())
    print("PASS")


if __name__ == "__main__":
    main()
