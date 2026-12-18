# -*- coding: utf-8 -*-
"""SVG figures in the PDF of the Natron documentation.

The HTML and the ePub show SVG files as they are, but LaTeX can't include
them. For the LaTeX (PDF) build, each SVG image is converted to PDF with
``rsvg-convert`` (librsvg: the ``librsvg2-bin`` package on Debian and Ubuntu,
``librsvg`` in MacPorts and Homebrew). Without it, each SVG figure of the PDF
is replaced by its alternative text and a note, and the log says why ("svg:"
lines). The documentation always builds.
"""

import os
import shutil
import subprocess

from docutils import nodes
from sphinx.transforms.post_transforms.images import ImageConverter
from sphinx.util import logging

logger = logging.getLogger(__name__)

_NOTE = ("Figure (SVG). The online documentation at "
         "https://natron.readthedocs.io shows it.")


class _RsvgConverter(ImageConverter):
    """Converts SVG images to PDF with rsvg-convert."""

    conversion_rules = [("image/svg+xml", "application/pdf")]

    def is_available(self):
        """Returns whether rsvg-convert is on the PATH, and logs it."""
        if shutil.which("rsvg-convert"):
            logger.info("svg: SVG figures converted to PDF by rsvg-convert")
            return True
        logger.info("svg: rsvg-convert not found; the %s output shows the "
                    "alternative text of each SVG figure instead (install "
                    "librsvg to draw them)", self.app.builder.name)
        return False

    def convert(self, _from, _to):
        """Converts the SVG file _from to the PDF file _to.

        Returns whether the conversion succeeded.
        """
        p = subprocess.run(["rsvg-convert", "-f", "pdf", "-o", _to, _from],
                           capture_output=True, text=True)
        if p.returncode != 0 or not os.path.isfile(_to):
            logger.info("svg: rsvg-convert failed on %s: %s",
                        _from, (p.stderr or p.stdout).strip())
            return False
        return True


def _doctree_resolved(app, doctree, docname):
    """Replaces each SVG image left in the LaTeX output by its alt text.

    These are the images that were not converted. An image in inline
    content (a substitution, or a reference's target image) becomes inline
    text; any other becomes a paragraph.
    """
    del docname  # unused
    if app.builder.format != "latex":
        return
    images = (doctree.findall(nodes.image) if hasattr(doctree, "findall")
              else doctree.traverse(nodes.image))
    for node in list(images):
        if not node["uri"].lower().endswith(".svg"):
            continue
        text = nodes.emphasis("", node.get("alt", "") + " " + _NOTE)
        parent = node.parent
        if isinstance(parent, (nodes.TextElement, nodes.Inline)):
            node.replace_self(text)
        else:
            node.replace_self(nodes.paragraph("", "", text))


def setup(app):
    """Registers the extension with Sphinx."""
    app.add_post_transform(_RsvgConverter)
    app.connect("doctree-resolved", _doctree_resolved)
    return {"version": "1.0", "parallel_read_safe": True,
            "parallel_write_safe": True}
