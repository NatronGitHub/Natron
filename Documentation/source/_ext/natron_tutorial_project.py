# -*- coding: utf-8 -*-
"""The download note of a User Guide tutorial's project.

A tutorial page of the User Guide, ``guide/tutorials-<page>.rst``, that has a
project generator next to it, ``guide/make_<page>-tutorial.py``, shows where
to download the project with::

    .. tutorial-project:: <page>

The directive writes a note that links ``<page>-tutorial.zip`` on the
``tutorials-<X.Y>`` release, which Natron's linux_packages workflow re-makes
at each ``v<X.Y>.*`` tag from the generators (see the Maintainer Guide's
"GitHub builds" page), and the generator in the sources of this branch. It
warns when the generator is missing, so that a page never links a project
that no release has.
"""

import os

from docutils import nodes
from docutils.statemachine import StringList
from sphinx.util import logging
from sphinx.util.docutils import SphinxDirective

logger = logging.getLogger(__name__)

_RELEASES = "https://github.com/NatronGitHub/Natron/releases/download/tutorials-{version}/{zip}"
_SOURCE = ("https://github.com/NatronGitHub/Natron/blob/RB-{version}/"
           "Documentation/source/guide/{generator}")
_TEXT = """\
Download the project of this tutorial: `{zip} <{zip_url}>`__, for Natron
{version} or later. Unzip it: its ``README.txt`` says which project file to
open, what the project holds, and which files it reads that are not in the
zip file, with where to download them and where to put them. All the file
paths in the project are relative to it.

Each Natron {version} release makes this project with the script
`{generator} <{source_url}>`__. To make it yourself, run it from a copy of
Natron's sources, where it finds the helpers that it shares with the other
tutorials, in an empty folder:
``NatronRenderer -t <sources>/Documentation/source/guide/{generator} </dev/null``.
"""


class TutorialProject(SphinxDirective):
    """The ``tutorial-project`` directive: the note of a tutorial's project."""

    required_arguments = 1
    has_content = False

    def run(self):
        """Writes the note of the tutorial named by the argument.

        The page is read again when its generator is added or removed, so
        that an incremental build gives the warning too.

        Returns:
            The note, in a list of one node.
        """
        name = self.arguments[0]
        generator = "make_%s-tutorial.py" % name
        folder = os.path.join(self.env.srcdir, "guide")
        self.env.note_dependency(os.path.join(folder, generator))
        if not os.path.isfile(os.path.join(folder, generator)):
            logger.warning("tutorial-project: no generator %s in %s", generator, folder,
                           location=self.get_location())
        version = self.config.version
        text = _TEXT.format(
            version=version, generator=generator,
            zip="%s-tutorial.zip" % name,
            zip_url=_RELEASES.format(version=version, zip="%s-tutorial.zip" % name),
            source_url=_SOURCE.format(version=version, generator=generator))
        note = nodes.note()
        self.state.nested_parse(StringList(text.splitlines(), self.get_source_info()[0]),
                                self.content_offset, note)
        return [note]


def setup(app):
    """Registers the directive.

    Args:
        app: The Sphinx application.

    Returns:
        The extension's metadata: it is safe for parallel reading and writing.
    """
    app.add_directive("tutorial-project", TutorialProject)
    return {"parallel_read_safe": True, "parallel_write_safe": True}
