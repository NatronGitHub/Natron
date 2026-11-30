"""A Natron function called with arguments of the wrong types raises TypeError (#1860).

Shiboken builds the message of that TypeError from the function's signatures, with inspect. With
shiboken2 5.15 and Python >= 3.14, formatting the signatures failed and Natron aborted with
"Fatal Python error: SetError_Argument: seterror_argument did not receive a result". Formatting the
signature of an annotated Python function failed with TypeError too.
"""
import inspect

import natronheadless


def expect_type_error(func, *args):
    """Checks that func(*args) raises TypeError."""
    try:
        func(*args)
    except TypeError:
        return
    raise AssertionError("%s%r did not raise TypeError" % (func.__name__, args))


def annotated(value: int, name: str = "") -> bool:
    """A function with annotations, for inspect.signature()."""
    return bool(value) and bool(name)


def main(app):
    # Natron wraps shiboken2's formatannotation only where it fails (shiboken2 and Python >= 3.14)
    print("shiboken2 formatannotation workaround active: %s"
          % ("_natron_fix_shiboken_formatannotation" in inspect.formatannotation.__qualname__))
    signature = str(inspect.signature(annotated))
    natronheadless.check(signature == "(value: int, name: str = '') -> bool", signature)

    group = app.createNode("fr.inria.built-in.Group")
    expect_type_error(app.createNode, 123)
    expect_type_error(group.createIntParam, 1, 2)
    param = group.createIntParam("value", "Value")
    expect_type_error(param.setValue, "not an int")
    choice = group.createChoiceParam("choice", "Choice")
    expect_type_error(choice.setOptions, [(1, 2)])
    # Natron still works after these errors
    param.setValue(3)
    natronheadless.check(param.getValue() == 3, param.getValue())


natronheadless.run(main)
