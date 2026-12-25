#!/usr/bin/env python3
"""Unit tests of collect-changelog.py: the parser and the inserter.

Run from anywhere:
    python3 -m unittest discover -s tools/utils -p 'test_*.py'
"""

import contextlib
import datetime
import importlib.util
import io
import json
import os
import subprocess
import unittest

_HERE = os.path.dirname(os.path.abspath(__file__))
_DATA = os.path.join(_HERE, 'testdata', 'collect_changelog')


def _load_module():
    # The script's name has a hyphen, so it can't be imported by name.
    spec = importlib.util.spec_from_file_location(
        'collect_changelog', os.path.join(_HERE, 'collect-changelog.py'))
    assert spec is not None and spec.loader is not None
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


cc = _load_module()


def _read(name):
    with open(os.path.join(_DATA, name), encoding='utf-8') as f:
        return f.read()


def _pr(name, number, merged_at, repo=cc.MAIN_REPO):
    return cc.PullRequest(repo, number, _read(name), merged_at)


class ParseTest(unittest.TestCase):

    def test_colon_headings_and_continuation(self):
        section = cc.parse_changelog_section(_read('pr_colon_headings.md'))
        self.assertTrue(section.found)
        self.assertFalse(section.none)
        self.assertEqual(
            [(e.heading, e.text) for e in section.entries],
            [('Changes', '- Node graph: undoing a backdrop resize restores '
              'its exact size.'),
             ('Changes', '- Preferences: an existing change. #1666'),
             ('Known issues',
              '- A third known issue, with its own reference. #1801')])
        self.assertEqual(section.unparsed, [])

    def test_subheadings_code_blocks_and_comments(self):
        section = cc.parse_changelog_section(_read('pr_subheadings.md'))
        self.assertEqual(
            [(e.heading, e.text) for e in section.entries],
            [('New features', '- Python: `Effect.foo()` does bar.'),
             ('Release notes',
              '- A heading that CHANGELOG.md does not have.')])
        self.assertEqual(section.unparsed,
                         ['+ a bullet with the wrong marker'])

    def test_none(self):
        section = cc.parse_changelog_section(_read('pr_none.md'))
        self.assertTrue(section.found)
        self.assertTrue(section.none)
        self.assertEqual(section.entries, [])

    def test_none_with_a_reason(self):
        for line in ('none (tests only)', 'None (both bugs are in weekly '
                     'builds only).', 'none: tests only', '- none (CI)'):
            with self.subTest(line=line):
                section = cc.parse_changelog_section(
                    f'### CHANGELOG\n\n{line}\n\nAssisted-by: X/Y\n')
                self.assertTrue(section.none)
                self.assertEqual(section.unparsed, [])
        # A line about an option named None is a line, not "none".
        section = cc.parse_changelog_section(
            '### CHANGELOG\nPlugins:\n- None: an option.\n')
        self.assertFalse(section.none)
        self.assertEqual(len(section.entries), 1)
        # A line that only starts with the word is not "none".
        section = cc.parse_changelog_section(
            '### CHANGELOG\nChanges:\n- None of the nodes crash. #5\n'
            'nonexistent\n')
        self.assertFalse(section.none)
        self.assertEqual(section.unparsed, ['nonexistent'])
        self.assertEqual(len(section.entries), 1)

    def test_missing(self):
        self.assertFalse(
            cc.parse_changelog_section(_read('pr_missing.md')).found)
        self.assertFalse(cc.parse_changelog_section('').found)

    def test_crlf_and_bold_heading(self):
        body = 'x\r\n### CHANGELOG\r\n**Changes:**\r\n- A line. #5\r\n'
        section = cc.parse_changelog_section(body)
        self.assertEqual([(e.heading, e.text) for e in section.entries],
                         [('Changes', '- A line. #5')])

    def test_sub_bullets_colon_subheading_and_rules(self):
        body = ('### CHANGELOG\n#### Changes:\n- Viewer: a.\n  - detail.\n'
                '- Python: b.\n***\n- Not in the section.\n')
        section = cc.parse_changelog_section(body)
        self.assertEqual([(e.heading, e.text) for e in section.entries],
                         [('Changes', '- Viewer: a. - detail.'),
                          ('Changes', '- Python: b.')])
        self.assertEqual(section.unparsed, [])

    def test_indented_bullets(self):
        # The shape of openfx-arena's descriptions: each bullet is an entry.
        body = ('### CHANGELOG\n\n#### Changes\n * Text: a.\n'
                ' * ReadSVG: b,\n   on two lines.\n   - detail.\n'
                ' * ReadPSD: c.\n- Polaroid: d.\n\t- detail.\n')
        section = cc.parse_changelog_section(body)
        self.assertEqual([(e.heading, e.text) for e in section.entries],
                         [('Changes', '- Text: a.'),
                          ('Changes', '- ReadSVG: b, on two lines. - detail.'),
                          ('Changes', '- ReadPSD: c.'),
                          ('Changes', '- Polaroid: d. - detail.')])
        self.assertEqual(section.unparsed, [])

    def test_wrap_at_the_bullets_indentation(self):
        # A lazy continuation line continues its entry; an indented heading
        # does not.
        body = ('### CHANGELOG\n\nChanges:\n  - Viewer: a that\n  wraps.\n'
                '  - Python: b that\n wraps.\n Plugins:\n  - Blur: c.\n')
        section = cc.parse_changelog_section(body)
        self.assertEqual([(e.heading, e.text) for e in section.entries],
                         [('Changes', '- Viewer: a that wraps.'),
                          ('Changes', '- Python: b that wraps.'),
                          ('Plugins', '- Blur: c.')])
        self.assertEqual(section.unparsed, [])
        # Nor does an indented bold line that isn't a known heading: it is
        # reported.
        section = cc.parse_changelog_section(
            '### CHANGELOG\n\nChanges:\n * A.\n **Tests**\n * B.\n')
        self.assertEqual([e.text for e in section.entries], ['- A.', '- B.'])
        self.assertEqual(section.unparsed, ['**Tests**'])

    def test_horizontal_rule_ends_the_section(self):
        for rule in ('***', '* * *', '- - -', '_ _ _', '*  * * *', '---'):
            section = cc.parse_changelog_section(
                f'### CHANGELOG\nChanges:\n- A.\n\n{rule}\n- B.\n')
            self.assertEqual([e.text for e in section.entries], ['- A.'], rule)
            self.assertEqual(section.unparsed, [], rule)

    def test_heading_aliases(self):
        for name, heading in (('Fixed', 'Changes'), ('Changed', 'Changes'),
                              ('Plug-ins', 'Plugins')):
            for line in (f'### {name}', f'**{name}**', f'{name}:'):
                section = cc.parse_changelog_section(
                    f'### CHANGELOG\n\n{line}\n- A.\n')
                self.assertEqual(
                    [(e.heading, e.text) for e in section.entries],
                    [(heading, '- A.')], line)

    def test_several_headings(self):
        body = ('### CHANGELOG\nChanges:\n- Real.\n'
                '<details>\n### CHANGELOG\nnone\n</details>\n')
        prs = [cc.PullRequest(cc.MAIN_REPO, 9, body, '2026-11-24T10:00:00Z')]
        _, problems = cc.collect(prs, _read('CHANGELOG.md'))
        self.assertEqual([(p.pr, p.message) for p in problems],
                         [('#9', '2 "### CHANGELOG" headings; only the last '
                           'one is read')])

    def test_trailing_assisted_by_line(self):
        # The description ends with the Assisted-by line (#2200).
        body = ('### CHANGELOG\n\nChanges:\n- A line. #5\n\n'
                'Assisted-by: Claude Code/claude-opus-5-5\n\n')
        section = cc.parse_changelog_section(body)
        self.assertEqual([(e.heading, e.text) for e in section.entries],
                         [('Changes', '- A line. #5')])
        self.assertEqual(section.unparsed, [])
        none = cc.parse_changelog_section(
            '### CHANGELOG\nnone\nAssisted-by: Claude Code/claude-opus-5-5\n')
        self.assertTrue(none.none)
        self.assertEqual(none.unparsed, [])

    def test_assisted_by_line_inside_the_section(self):
        # Only the trailing ones are dropped: one followed by a CHANGELOG
        # line is reported.
        body = ('### CHANGELOG\nChanges:\n- A.\nAssisted-by: X\n- B.\n')
        section = cc.parse_changelog_section(body)
        self.assertEqual([e.text for e in section.entries], ['- A.', '- B.'])
        self.assertEqual(section.unparsed, ['Assisted-by: X'])

    def test_other_formats(self):
        section = cc.parse_changelog_section(_read('pr_other_formats.md'))
        self.assertEqual([(e.heading, e.text) for e in section.entries], [
            ('Changes', '- Viewer: a fix.'),
            ('Changes', '- Viewer: a fix that goes on on the next line.'),
            ('New features', '- Python: a function.'),
            ('Changes', '- Roto: a change.'),
            ('Changes', '- Tracker: another default.'),
        ])
        self.assertEqual(section.unparsed, ['**Not a heading**'])
        self.assertFalse(section.none)
        self.assertTrue(
            cc.parse_changelog_section('### CHANGELOG\n\n* none\n').none)

    def test_heading_with_a_colon_ends_the_section(self):
        for heading in ('### Tests:', '## Notes:', '# Notes:', '## Fixes:'):
            section = cc.parse_changelog_section(
                f'### CHANGELOG\n\nChanges:\n- A.\n\n{heading}\n- B.\n')
            self.assertEqual([(e.heading, e.text) for e in section.entries],
                             [('Changes', '- A.')], heading)
            self.assertEqual(section.unparsed, [], heading)
        section = cc.parse_changelog_section(
            '### CHANGELOG\n\n### Fixes:\n- A.\n#### Added:\n- B.\n')
        self.assertEqual([(e.heading, e.text) for e in section.entries],
                         [('Changes', '- A.'), ('New features', '- B.')])

    def test_line_before_any_heading(self):
        section = cc.parse_changelog_section('### CHANGELOG\n- Orphan.\n')
        self.assertEqual([(e.heading, e.text) for e in section.entries],
                         [(None, '- Orphan.')])


class ReferenceTest(unittest.TestCase):

    def test_natron(self):
        self.assertEqual(cc.with_reference('- A.', cc.MAIN_REPO, 12),
                         '- A. #12')
        self.assertEqual(cc.with_reference('- A. #3', cc.MAIN_REPO, 12),
                         '- A. #3')
        # Another repository's issue is not a reference to the Natron PR.
        self.assertEqual(
            cc.with_reference('- A (openfx-io#343).', cc.MAIN_REPO, 12),
            '- A (openfx-io#343). #12')

    def test_plugin_repo(self):
        repo = 'NatronGitHub/openfx-io'
        self.assertEqual(cc.with_reference('- A.', repo, 7),
                         '- A. (openfx-io#7)')
        self.assertEqual(cc.with_reference('- A. #3', repo, 7),
                         '- A. openfx-io#3')
        self.assertEqual(cc.with_reference('- A (openfx-io#3).', repo, 7),
                         '- A (openfx-io#3).')
        self.assertEqual(cc.with_reference('- A, Natron#1500.', repo, 7),
                         '- A, Natron#1500. (openfx-io#7)')

    def test_named_repository_and_html_entity(self):
        arena = 'NatronGitHub/openfx-arena'
        self.assertEqual(
            cc.with_reference('- Text: as openfx-io #194.', arena, 7),
            '- Text: as openfx-io #194. (openfx-arena#7)')
        self.assertEqual(
            cc.with_reference('- Text: Natron #12, #3', arena, 7),
            '- Text: Natron #12, openfx-arena#3')
        self.assertEqual(
            cc.with_reference('- Text: draws &#40;.', arena, 7),
            '- Text: draws &#40;. (openfx-arena#7)')
        self.assertEqual(
            cc.with_reference('- Read: needs openfx-io #194', cc.MAIN_REPO, 7),
            '- Read: needs openfx-io #194 #7')

    def test_name_of_the_own_repository(self):
        for text in ('- A, Natron #12.', '- A, NatronGitHub/Natron #12.'):
            self.assertEqual(cc.with_reference(text, cc.MAIN_REPO, 7), text)
        self.assertEqual(
            cc.with_reference('- A, someone/Natron #12.', cc.MAIN_REPO, 7),
            '- A, someone/Natron #12. #7')
        for text in ('- A, openfx-io #12.', '- A, NatronGitHub/openfx-io #12.'):
            self.assertEqual(
                cc.with_reference(text, 'NatronGitHub/openfx-io', 7),
                '- A, openfx-io#12.')
        # Its own unspaced reference, in another case, is one too.
        self.assertEqual(cc.with_reference('- A, OpenFX-IO#12.',
                                           'NatronGitHub/openfx-io', 7),
                         '- A, OpenFX-IO#12.')

    def test_other_repository_names(self):
        for name in ('openfx', 'osmesa-install', 'OpenFX-IO'):
            text = f'- A, {name} #12.'
            self.assertEqual(cc.with_reference(text, cc.MAIN_REPO, 7),
                             f'{text} #7')
            self.assertEqual(
                cc.with_reference(text, 'NatronGitHub/openfx-misc', 7),
                f'{text} (openfx-misc#7)')
        # The own name, in another case.
        self.assertEqual(
            cc.with_reference('- A, natron #12.', cc.MAIN_REPO, 7),
            '- A, natron #12.')
        self.assertEqual(
            cc.with_reference('- A, natrongithub/OpenFX-IO #12.',
                              'NatronGitHub/openfx-io', 7),
            '- A, openfx-io#12.')

    def test_repository_with_its_owner(self):
        arena = 'NatronGitHub/openfx-arena'
        self.assertEqual(
            cc.with_reference('- A, NatronGitHub/openfx-io #194.', arena, 7),
            '- A, NatronGitHub/openfx-io #194. (openfx-arena#7)')
        self.assertEqual(
            cc.with_reference('- A, NatronGitHub/openfx-io #194.',
                              cc.MAIN_REPO, 7),
            '- A, NatronGitHub/openfx-io #194. #7')
        # not a repository
        self.assertEqual(
            cc.with_reference('- Roto/RotoPaint #12.', cc.MAIN_REPO, 7),
            '- Roto/RotoPaint #12.')


class InsertTest(unittest.TestCase):

    def test_collect_fixture(self):
        prs = [
            _pr('pr_colon_headings.md', 1800, '2026-11-24T10:00:00Z'),
            _pr('pr_none.md', 1802, '2026-11-24T11:00:00Z'),
            _pr('pr_missing.md', 1803, '2026-11-24T12:00:00Z'),
            _pr('pr_subheadings.md', 1810, '2026-11-24T13:00:00Z'),
            _pr('pr_plugin.md', 351, '2026-11-24T14:00:00Z',
                repo='NatronGitHub/openfx-io'),
        ]
        new, problems = cc.collect(prs, _read('CHANGELOG.md'))
        self.assertEqual(new, _read('expected_CHANGELOG.md'))
        self.assertEqual(
            [(p.pr, p.message) for p in problems],
            [('#1803', 'no "### CHANGELOG" section'),
             ('#1810', 'line not parsed: + a bullet with the wrong marker'),
             ('#1810', 'heading "Release notes" is not a section of the '
              'topmost version of CHANGELOG.md: - A heading that '
              'CHANGELOG.md does not have. #1810')])

    def test_internal_label_and_none_drop_lines(self):
        body = '### CHANGELOG\nChanges:\n- Preferences: z.\n'
        prs = [cc.PullRequest(cc.MAIN_REPO, 5, body, '2026-11-24T10:00:00Z',
                              ('commercial',)),
               cc.PullRequest(cc.MAIN_REPO, 6, body + 'none\n',
                              '2026-11-24T11:00:00Z')]
        old = _read('CHANGELOG.md')
        new, problems = cc.collect(prs, old, cc.INTERNAL_LABELS)
        self.assertNotIn('Preferences: z.', new)
        self.assertEqual([p.pr for p in problems], ['#5', '#6'])
        new, _ = cc.collect(prs[:1], old)
        self.assertIn('- Preferences: z. #5', new)
        # An internal PR without a section (e.g. Dependabot) is no problem.
        bot = cc.PullRequest(cc.MAIN_REPO, 7, 'Bump x.', '2026-11-24T12:00:00Z',
                             ('dependencies',))
        self.assertEqual(cc.collect([bot], old, cc.INTERNAL_LABELS)[1], [])

    def test_plugin_repo_changes_and_features_go_to_plugins(self):
        body = ('### CHANGELOG\nFixed:\n- ReadFFmpeg: a fix.\n'
                '#### New features\n- WriteFFmpeg: a feature.\n'
                'Known issues:\n- ReadFFmpeg: an issue.\n'
                'Build:\n- x86-64-v2.\n')
        pr = cc.PullRequest('NatronGitHub/openfx-io', 3, body,
                            '2026-11-24T10:00:00Z')
        new, problems = cc.collect([pr], _read('CHANGELOG.md'))
        plugins = new.split('### Plugins', 1)[1].split('\n## ', 1)[0]
        self.assertIn('- ReadFFmpeg: a fix. (openfx-io#3)', plugins)
        self.assertIn('- WriteFFmpeg: a feature. (openfx-io#3)', plugins)
        self.assertNotIn('an issue', plugins)
        self.assertIn('- ReadFFmpeg: an issue. (openfx-io#3)',
                      new.split('### Known issues', 1)[1].split('### ', 1)[0])
        self.assertEqual([(p.pr, p.message.split(':')[0]) for p in problems],
                         [('openfx-io#3', 'heading "Build" is not a section '
                           'of the topmost version of CHANGELOG.md')])
        # A Natron PR's Changes stay in Changes.
        natron = cc.PullRequest(cc.MAIN_REPO, 4, body, '2026-11-24T10:00:00Z')
        new, _ = cc.collect([natron], _read('CHANGELOG.md'))
        self.assertNotIn('a fix', new.split('### Plugins', 1)[1])

    def test_unknown_heading_line_shared_by_two_prs(self):
        # The same line (with its own reference, so no PR number is added)
        # in two PRs: each PR is reported, not the first one twice.
        body = '### CHANGELOG\nRelease notes:\n- Shared. #1700\n'
        prs = [cc.PullRequest(cc.MAIN_REPO, 8, body, '2026-11-24T10:00:00Z'),
               cc.PullRequest(cc.MAIN_REPO, 9, body, '2026-11-24T11:00:00Z')]
        _, problems = cc.collect(prs, _read('CHANGELOG.md'))
        self.assertEqual([p.pr for p in problems], ['#8', '#9'])

    def test_idempotent(self):
        prs = [_pr('pr_colon_headings.md', 1800, '2026-11-24T10:00:00Z')]
        once, _ = cc.collect(prs, _read('CHANGELOG.md'))
        twice, _ = cc.collect(prs, once)
        self.assertEqual(once, twice)

    def test_heading_case_and_empty_section(self):
        text = '# History\n\n## Version 3\n\n### Changes\n\n### Plugins\n'
        new, missing, _ = cc.insert_entries(
            text, [('changes', '- A. #1'), ('PLUGINS', '- B. #2')])
        self.assertEqual(missing, [])
        self.assertEqual(new, '# History\n\n## Version 3\n\n### Changes\n\n'
                         '- A. #1\n\n### Plugins\n\n- B. #2\n')

    def test_only_topmost_version(self):
        text = ('## Version 3\n\n### Changes\n\n- New.\n\n'
                '## Version 2\n\n### Plugins\n\n- Old.\n')
        new, missing, _ = cc.insert_entries(
            text, [('Plugins', '- P.'), ('Changes', '- Old.')])
        self.assertEqual(missing, [('Plugins', '- P.')])
        self.assertEqual(new, '## Version 3\n\n### Changes\n\n- New.\n'
                         '- Old.\n\n## Version 2\n\n### Plugins\n\n- Old.\n')


class ReorganizeTest(unittest.TestCase):

    def test_component_of(self):
        self.assertEqual(cc.component_of('- Python: `a()` does b.'), 'Python')
        self.assertEqual(
            cc.component_of('- Preferences > Plug-ins > Host: the x.'),
            'Preferences')
        self.assertEqual(cc.component_of('- Unix (Linux, macOS): no abort.'),
                         'Unix')
        self.assertEqual(cc.component_of('- RotoPaint, Tracker: labels.'),
                         'RotoPaint')
        # A colon after code, or after a whole sentence, is no component.
        self.assertIsNone(cc.component_of(
            '- Natron no longer crashes after `app.closeProject()`: it was.'))
        self.assertIsNone(cc.component_of(
            '- The bundled Eigen library is updated to 3.4.1, a bug-fix '
            'release: fixes.'))
        self.assertIsNone(cc.component_of('- No component at all. #1'))
        # Several plug-ins may share a line, so the head can be long.
        self.assertEqual(cc.component_of(
            '- AdjustRoD 2, CheckerBoard 2, ColorBars 2, Constant, Solid, '
            'CopyRectangle 3, Crop 2, Radial 3, Rectangle 3: edges.'),
            'AdjustRoD 2')

    def test_long_plugin_heads_sort_by_name(self):
        text = '\n'.join([
            '## Version 3', '', '### Plugins', '',
            '- Shuffle 4: a. openfx-misc#2',
            '- Transform, TransformMasked, CornerPin, CornerPinMasked, '
            'Card3D, Reformat, DirBlur: b. openfx-misc#3',
            '- AdjustRoD 2, CheckerBoard 2, ColorBars 2, Constant, Solid, '
            'CopyRectangle 3, Crop 2, Radial 3, Rectangle 3: c. openfx-misc#1',
            '', ''])
        new, _, _ = cc.insert_entries(text, [])
        self.assertEqual([line[:12] for line in new.splitlines()[4:7]],
                         ['- AdjustRoD ', '- Shuffle 4:', '- Transform,'])

    def test_groups_and_merges(self):
        text = '\n'.join([
            '## Version 3', '', '### Changes', '',
            '- Some general change. #1',
            '- Preferences: a. #2',
            '- File dialog: b. #3',
            '- Viewer overlays: c. #4',
            '- Python: d. #5',
            '- Auto-save: e. #6',
            '- Python: d. #7',
            '- Backdrop: f. #8',
            '', '### Plugins', '',
            '- Shadertoy: g (openfx-misc#10).',
            '- WriteFFmpeg: h. (openfx-io#11)',
            '- Some plug-in fix without a bundle. #12',
            '- ReadFFmpeg: i. (openfx-io#13)',
            '- G\'MIC: j (openfx-gmic#14).',
            '', '', '## Version 2', '', '### Changes', '', '- Old.', ''])
        new, missing, _ = cc.insert_entries(
            text, [('Changes', '- Python: k. #9')])
        self.assertEqual(missing, [])
        self.assertEqual(new, '\n'.join([
            '## Version 3', '', '### Changes', '',
            '- Python: d. #5 #7',
            '- Python: k. #9',
            '- Viewer overlays: c. #4',
            '- Backdrop: f. #8',
            '- Preferences: a. #2',
            '- Auto-save: e. #6',
            '- File dialog: b. #3',
            '- Some general change. #1',
            '', '### Plugins', '',
            '- ReadFFmpeg: i. (openfx-io#13)',
            '- WriteFFmpeg: h. (openfx-io#11)',
            '- Shadertoy: g (openfx-misc#10).',
            '- G\'MIC: j (openfx-gmic#14).',
            '- Some plug-in fix without a bundle. #12',
            '', '', '## Version 2', '', '### Changes', '', '- Old.', '']))


class EditorialContentTest(unittest.TestCase):

    def test_section_with_subheadings_is_not_regrouped(self):
        text = '\n'.join([
            '## Version 3', '', '### Changes', '',
            'A preamble.', '', 'Its second paragraph.', '',
            '- Viewer: b. #2', '', '#### Python', '', '- Python: a. #1', '',
            '### Plugins', '', '- WriteFFmpeg: c (openfx-io#3).', ''])
        new, missing, kept = cc.insert_entries(
            text, [('Changes', '- Build: d. #4'),
                   ('Plugins', '- ReadFFmpeg: e (openfx-io#5).')])
        self.assertEqual((missing, kept), ([], ['Changes']))
        self.assertEqual(new, '\n'.join([
            '## Version 3', '', '### Changes', '',
            'A preamble.', '', 'Its second paragraph.', '',
            '- Viewer: b. #2', '', '#### Python', '', '- Python: a. #1', '',
            '- Build: d. #4', '',
            '### Plugins', '', '- ReadFFmpeg: e (openfx-io#5).',
            '- WriteFFmpeg: c (openfx-io#3).', '']))

    def test_subheading_right_after_an_item(self):
        text = '\n'.join([
            '## Version 3', '', '### Plugins', '',
            '- WriteFFmpeg: a. (openfx-io#1)', '#### openfx-misc',
            '- Shadertoy: b (openfx-misc#2).', '- ReadFFmpeg: c (openfx-io#3).',
            '', '### Changes', '', '- Python: a. #1', '', '#### Sub', '',
            '- Viewer: b. #2', ''])
        new, _, kept = cc.insert_entries(text, [])
        self.assertEqual(kept, ['Plugins', 'Changes'])
        self.assertEqual(new, text)


class LastCollectionTest(unittest.TestCase):

    def test_trailers_from_several_commits(self):
        def fake_run(args, **unused_kwargs):
            del args  # Unused.
            return ('\x01aaa\x002026-11-30T10:00:00+00:00\x00'
                    'CHANGELOG: collect #10..#12\x00CHANGELOG: collect '
                    '#10..#12\n\nMerged-until: NatronGitHub/Natron '
                    '2026-11-30T09:00:00Z\n'
                    '\x01bbb\x002026-11-27T10:00:00+00:00\x00'
                    'Fix a typo\x00Fix a typo\n\nCHANGELOG: collect in body\n'
                    '\x01ccc\x002026-11-25T10:00:00+00:00\x00'
                    'CHANGELOG: collect #1..#5\x00CHANGELOG: collect #1..#5'
                    '\n\nMerged-until: NatronGitHub/Natron 2026-11-25T09:00:00Z'
                    '\nMerged-until: NatronGitHub/openfx-io '
                    '2026-11-25T08:00:00Z\n')
        saved = cc._run
        cc._run = fake_run
        try:
            until = cc.last_collection(
                'origin/RB-2.6', 'CHANGELOG.md',
                [cc.MAIN_REPO, 'NatronGitHub/openfx-io',
                 'NatronGitHub/openfx-gmic'])
        finally:
            cc._run = saved
        self.assertEqual(until, {
            cc.MAIN_REPO: cc.to_utc('2026-11-30T09:00:00Z'),
            'NatronGitHub/openfx-io': cc.to_utc('2026-11-25T08:00:00Z'),
            'NatronGitHub/openfx-gmic': cc.to_utc('2026-11-30T10:00:00Z'),
        })

    def test_newest_commit_squashed_is_an_error(self):
        saved = cc._run
        cc._run = lambda args, **kwargs: (
            '\x01bbb\x002026-11-30T10:00:00+00:00\x00CHANGELOG: collect '
            '#3..#9 (#1900)\x00CHANGELOG: collect #3..#9 (#1900)\n'
            '\x01aaa\x002026-11-25T10:00:00+00:00\x00CHANGELOG: collect '
            '#1..#2\x00CHANGELOG: collect #1..#2\n\nMerged-until: '
            'NatronGitHub/Natron 2026-11-25T10:00:00Z\n')
        try:
            with self.assertRaises(SystemExit):
                cc.last_collection('origin/RB-2.6', 'CHANGELOG.md',
                                   [cc.MAIN_REPO])
        finally:
            cc._run = saved

    def test_no_main_trailer_is_an_error(self):
        saved = cc._run
        cc._run = lambda args, **kwargs: (
            '\x01aaa\x002026-11-30T10:00:00+00:00\x00CHANGELOG: collect '
            '(#20)\x00CHANGELOG: collect (#20)\n')
        try:
            with self.assertRaises(SystemExit):
                cc.last_collection('origin/RB-2.6', 'CHANGELOG.md',
                                   [cc.MAIN_REPO])
        finally:
            cc._run = saved


class FetchTest(unittest.TestCase):
    """The merged PRs: GitHub's search, completed by the branch's commits."""

    _SINCE = '2026-12-01T00:00:00Z'

    @staticmethod
    def _raw(number, merged_at):
        return {'number': number, 'body': f'PR {number}', 'labels': [],
                'mergedAt': merged_at}

    def _fetch(self, search, history, views, failures=()):
        """Runs fetch_merged_prs on fake gh outputs.

        history: (number, base, state, mergedAt) of the commits' PRs;
        failures: the numbers for which `gh pr view` fails.
        """
        calls = []

        def fake_run(args, **unused_kwargs):
            calls.append(args)
            if args[:3] == ['gh', 'pr', 'list']:
                return json.dumps(search)
            if args[:3] == ['gh', 'api', 'graphql']:
                return ''.join('\t'.join(map(str, h)) + '\n'
                               for h in history)
            if args[:3] == ['gh', 'pr', 'view']:
                if int(args[3]) in failures:
                    raise subprocess.CalledProcessError(
                        1, args, stderr='HTTP 403: API rate limit exceeded\n')
                return json.dumps(views[int(args[3])])
            raise AssertionError(f'unexpected command {args}')

        saved = cc._run
        cc._run = fake_run
        stderr = io.StringIO()
        try:
            with contextlib.redirect_stderr(stderr):
                prs = cc.fetch_merged_prs('NatronGitHub/openfx-io', 'master',
                                          cc.to_utc(self._SINCE), 1000)
        finally:
            cc._run = saved
        return prs, calls, stderr.getvalue()

    def test_history_adds_what_the_search_missed(self):
        search = [self._raw(10, '2026-12-02T10:00:00Z'),
                  self._raw(13, '2026-12-05T10:00:00Z')]
        history = [
            (13, 'master', 'MERGED', '2026-12-05T10:00:00Z'),
            # missed by the search: a merge, and a rebase merge (twice: one
            # line per commit)
            (12, 'master', 'MERGED', '2026-12-04T10:00:00Z'),
            (11, 'master', 'MERGED', '2026-12-03T10:00:00Z'),
            (11, 'master', 'MERGED', '2026-12-03T10:00:00Z'),
            (10, 'master', 'MERGED', '2026-12-02T10:00:00Z'),
            # not merged into master after the starting point
            (20, 'RB-2.7', 'MERGED', '2026-12-02T10:00:00Z'),
            (21, 'master', 'OPEN', 'null'),
            (22, 'master', 'MERGED', '2026-11-30T10:00:00Z'),
        ]
        views = {11: self._raw(11, '2026-12-03T10:00:00Z'),
                 12: self._raw(12, '2026-12-04T10:00:00Z')}
        prs, calls, stderr = self._fetch(search, history, views)
        self.assertEqual([p.label for p in prs],
                         ['openfx-io#10', 'openfx-io#11', 'openfx-io#12',
                          'openfx-io#13'])
        self.assertEqual(prs[1].body, 'PR 11')
        self.assertIn('openfx-io#11: not in GitHub', stderr)
        self.assertIn('openfx-io#12: not in GitHub', stderr)
        viewed = sorted(int(c[3]) for c in calls
                        if c[:3] == ['gh', 'pr', 'view'])
        self.assertEqual(viewed, [11, 12])
        graphql = [c for c in calls if c[:3] == ['gh', 'api', 'graphql']]
        self.assertEqual(len(graphql), 1)
        # (two days before the starting point: HISTORY_MARGIN)
        for arg in ('owner=NatronGitHub', 'name=openfx-io',
                    'ref=refs/heads/master', 'since=2026-11-29T00:00:00Z',
                    '--paginate'):
            self.assertIn(arg, graphql[0])

    def test_a_failed_view_stops(self):
        history = [(30, 'master', 'MERGED', '2026-12-02T10:00:00Z')]
        with self.assertRaises(SystemExit) as context:
            self._fetch([], history, {}, failures=(30,))
        self.assertIn('openfx-io#30: gh pr view failed: HTTP 403: API rate '
                      'limit exceeded', str(context.exception))


class CommitMessageTest(unittest.TestCase):

    def test_trailers_round_trip(self):
        since = {
            cc.MAIN_REPO: cc.to_utc('2026-11-24'),
            'NatronGitHub/openfx-io': cc.to_utc('2026-11-24'),
            'NatronGitHub/openfx-misc': cc.to_utc('2026-11-24'),
        }
        prs = [
            cc.PullRequest(cc.MAIN_REPO, 1800, '', '2026-11-24T10:00:00Z'),
            cc.PullRequest('NatronGitHub/openfx-io', 351, '',
                           '2026-11-24T11:00:00Z'),
            cc.PullRequest(cc.MAIN_REPO, 1790, '', '2026-11-24T12:00:00Z'),
        ]
        message = cc.commit_message(prs, since)
        self.assertTrue(message.startswith('CHANGELOG: collect #1800..#1790\n'))
        utc = datetime.timezone.utc
        self.assertEqual(cc.parse_merged_until(message), {
            cc.MAIN_REPO: datetime.datetime(2026, 11, 24, 12, tzinfo=utc),
            'NatronGitHub/openfx-io':
                datetime.datetime(2026, 11, 24, 11, tzinfo=utc),
            'NatronGitHub/openfx-misc':
                datetime.datetime(2026, 11, 24, tzinfo=utc),
        })


if __name__ == '__main__':
    unittest.main()
