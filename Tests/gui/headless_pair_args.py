"""A std::pair argument may be any sequence of 2 items of the right types (#1811).

ChoiceParam.setOptions() takes a list of (option, help) pairs. A pair that was
neither a tuple nor a list (a str, or any other sequence) crashed Natron. A str
or bytes is now rejected with TypeError: "de" is a mistake for ("de", "").
"""
import natronheadless


class Pair(object):
    """A sequence of 2 items that is neither a tuple nor a list."""

    def __init__(self, first, second):
        self._items = (first, second)

    def __len__(self):
        return 2

    def __getitem__(self, index):
        return self._items[index]


def expect_type_error(choice, options):
    """Checks that choice.setOptions(options) raises TypeError."""
    try:
        choice.setOptions(options)
    except TypeError:
        return
    raise AssertionError("setOptions(%r) did not raise TypeError" % (options,))


def main(app):
    group = app.createNode("fr.inria.built-in.Group")
    choice = group.createChoiceParam("choice", "Choice")

    choice.setOptions([("a", "help a"), ["b", "help b"], Pair("c", "help c")])
    assert choice.getOptions() == ["a", "b", "c"], choice.getOptions()

    # Raised by Natron's pair conversion, not by Shiboken's argument check.
    for options in (["de"], [("a", "help a"), "de"]):
        expect_type_error(choice, options)
    assert choice.getOptions() == ["a", "b", "c"], choice.getOptions()

    # Raised by Shiboken's argument check (b"de" is a sequence of 2 ints).
    for options in ([(1, 2)], [("a", 2)], [("a",)], [("a", "b", "c")], [None], [Pair("a", 2)], [b"de"]):
        expect_type_error(choice, options)
    assert choice.getOptions() == ["a", "b", "c"], choice.getOptions()


natronheadless.run(main)
