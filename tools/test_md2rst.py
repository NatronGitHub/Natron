#!/usr/bin/env python3
"""Unit tests of md2rst.py: Markdown samples and the reST that genStaticDocs.sh gets from them.

The expected output is pandoc 2.3.1's where that is valid reST, and the converter's own escaping
(see md2rst.escape_string) where pandoc's was not.

Run from anywhere:
    python3 -m unittest discover -s tools -p 'test_md2rst.py'
"""

import os
import sys
import tempfile
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import md2rst  # noqa: E402  (next to this file)

# (name, Markdown, expected reST)
CASES = [
    # Natron's escaped plain text; *_| next to punctuation are escaped, between letters they stay
    ('plain_escapes',
     'Size\\*max, \\(\\|x\\|\\), Exif:\\*\\), \\[\\*10000\\] and Juan\\_Gris\\_\\-\\_Portrait\\.\n',
     'Size*max, (\\|x\\|), Exif:\\*), [\\*10000] and Juan_Gris\\_-\\_Portrait.\n'),
    # every backslash is escaped (a G'MIC author line, a Windows path)
    ('backslash',
     'Derni\\\\303\\\\250re and C:\\\\dir\\\\file\n',
     'Derni\\\\303\\\\250re and C:\\\\dir\\\\file\n'),
    # pandoc's many1Till: an empty "" stays text
    ('empty_quotes',
     'Replace with "" here\n',
     'Replace with "" here\n'),
    # smart quotes
    ('quotes',
     '"double" and \'single\' quotes\n',
     '“double” and ‘single’ quotes\n'),
    # apostrophe, ellipsis, dashes, and a no-break space after an abbreviation
    ('smart',
     "It's a test... -- done --- ok, e.g. this\n",
     'It’s a test… – done — ok, e.g.\xa0this\n'),
    # a cell continued after a backslash (a line break; genStaticDocs.sh turns ". " into a
    # line block), and a short row padded
    ('pipe_table',
     '| a | b |\n| --- | --- |\n| one | x\\\n. y |\n| two |\n',
     '+-----+-----+\n| a   | b   |\n+=====+=====+\n| one | x   |\n|     | . y |\n+-----+-----+\n| two |     |\n+-----+-----+\n'),
    ('tight_list',
     '- a\n- b\n',
     '-  a\n-  b\n'),
    ('loose_list',
     '- a\n\n- b\n',
     '-  a\n\n-  b\n'),
    ('nested_list',
     '- a\n    - b\n    - c\n- d\n',
     '-  a\n\n   -  b\n   -  c\n\n-  d\n'),
    ('ordered_list',
     '1. a\n2. b\n',
     '1. a\n2. b\n'),
    # an item with two paragraphs (pandoc: Para, then Plain)
    ('two_paragraph_item',
     '- a\n\n  more\n- b\n',
     '-  a\n\n   more\n-  b\n'),
    # an indented code block in an item
    ('code_in_item',
     '- a\n\n        code\n- b\n',
     '-  a\n\n   ::\n\n        code\n\n-  b\n'),
    # a fenced code block in a tight item: a blank line before "::"
    ('fence_in_item',
     '- a\n  ```\n  code\n  ```\n- b\n',
     '-  a\n\n   ::\n\n      code\n\n-  b\n'),
    ('fenced_code',
     '```\nint x;\n\nint y;\n```\n',
     '::\n\n   int x;\n\n   int y;\n'),
    ('indented_code',
     'text\n\n    code\n',
     'text\n\n::\n\n   code\n'),
    # an inline link and an autolink
    ('link',
     'see [the guide](https://example.com/a_b) and <https://example.com>\n',
     'see `the guide <https://example.com/a_b>`__ and https://example.com\n'),
    # the plug-in icon: an image with a width, as a substitution
    ('image_width',
     '![](icon.png){ width=10% }&nbsp;Text\n',
     '|image0|\xa0Text\n\n.. |image0| image:: icon.png\n   :width: 10.0%\n'),
    # a linked image keeps its target
    ('linked_image',
     '[![x](a.png)](https://example.com)\n',
     '|x|\n\n.. |x| image:: a.png\n   :target: https://example.com\n'),
    # a duplicate header gets an anchor with a suffix
    ('headers',
     '# Title\n\n## Part\n\n## Part\n',
     'Title\n=====\n\nPart\n----\n\n.. _part-1:\n\nPart\n----\n'),
    # genStaticDocs.sh turns :ref:``label`` into :ref:`label`
    ('ref_role',
     'See :ref:`label` and `code`\n',
     'See :ref:``label`` and ``code``\n'),
    # TeX math, subscript, superscript
    ('math_sub_sup',
     '$a^2$, H~2~O and x^2^\n',
     ':math:`a^2`, H\\ :sub:`2`\\ O and x\\ :sup:`2`\n'),
    # the text after display math starts with an escaped space
    ('display_math',
     '$$b$$ and x\n',
     '.. math:: b\n\n\\ and x\n'),
    # escaped ^ ~ $ stay plain text
    ('escaped_math_chars',
     '3x\\^2 \\- 2x\\^3, a\\~b, \\$5 and \\$6\n',
     '3x^2 - 2x^3, a~b, $5 and $6\n'),
    # a horizontal rule is a transition
    ('hrule',
     'a\n\n***\n\nb\n',
     'a\n\n--------------\n\nb\n'),
    # block HTML is passed through as raw HTML
    ('html_block',
     '<div>\nhello\n</div>\n',
     '.. raw:: html\n\n   <div>\n   hello\n   </div>\n'),
    ('emphasis',
     'x *a* y **b** z `c`\n',
     'x *a* y **b** z ``c``\n'),
]


class ConvertTest(unittest.TestCase):

    def test_cases(self):
        for name, md, expected in CASES:
            with self.subTest(name):
                self.assertEqual(md2rst.convert(md), expected)

    def test_main_writes_lf(self):
        """main() opens the output with newline='\\n', so that it has LF line ends on Windows too."""
        real_open = open
        modes = []

        def recording_open(file, mode='r', *args, **kwargs):
            modes.append((mode, kwargs.get('newline')))
            return real_open(file, mode, *args, **kwargs)

        with tempfile.TemporaryDirectory() as tmp:
            src = os.path.join(tmp, 'in.md')
            dst = os.path.join(tmp, 'out.rst')
            with open(src, 'w', encoding='utf-8') as f:
                f.write('- a\n- b\n')
            with mock.patch('builtins.open', recording_open):
                self.assertEqual(md2rst.main(['md2rst.py', src, dst]), 0)
            with open(dst, 'rb') as f:
                self.assertEqual(f.read(), b'-  a\n-  b\n')
        self.assertIn(('w', '\n'), modes)


if __name__ == '__main__':
    unittest.main()
