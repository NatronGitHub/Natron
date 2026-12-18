# -*- coding: utf-8 -*-
"""KaTeX math in the HTML of the Natron documentation.

Math is written with the standard ``:math:`` role and ``.. math::``
directive; this extension only chooses how the HTML shows it:

- With sphinxcontrib-katex (Documentation/source/requirements.txt), KaTeX draws
  the math in the browser. sphinxcontrib-katex ships KaTeX's JavaScript; the
  KaTeX style sheet and fonts come from the katex package of
  ``Documentation/node_modules`` (``npm ci``), copied to ``_static/katex/`` so
  that a local or offline build works without a network connection. Without
  ``node_modules``, or if its KaTeX is not the version sphinxcontrib-katex
  expects, the style sheet comes from the jsDelivr CDN instead.
- Without sphinxcontrib-katex (e.g. the SDKs that build the installers), Sphinx
  keeps its default renderer, MathJax (``sphinx.ext.mathjax``), which loads
  from its CDN; offline, the reader sees the LaTeX source.

The LaTeX (PDF) builder typesets math itself, and the ePub shows the LaTeX
source unless the e-book reader runs the scripts. The log says which renderer
is used ("katex:" lines). The documentation always builds.
"""

import json
import os
import shutil
import tempfile

from sphinx.util import logging

try:
    import sphinxcontrib.katex as sphinx_katex
except ImportError:
    sphinx_katex = None

logger = logging.getLogger(__name__)

# Documentation/, where "npm ci" puts node_modules/
_DOCUMENTATION = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), "..", ".."))
_KATEX = os.path.join(_DOCUMENTATION, "node_modules", "katex")
_KATEX_CSS = "katex/katex.min.css"  # under _static/
# The fonts that browsers and Natron's documentation server use (not .ttf).
_FONT_EXTENSIONS = (".woff2", ".woff")


def _is_browser_builder(builder):
    """HTML output read in a web browser, which runs the KaTeX JavaScript."""
    return builder.format == "html" and not builder.name.startswith("epub")


def _local_katex_problem():
    """Why the KaTeX of node_modules can't be used, or None if it can."""
    try:
        with open(os.path.join(_KATEX, "package.json"), encoding="utf-8") as f:
            version = json.load(f).get("version")
    except (OSError, ValueError):
        return "%s not found" % _KATEX
    if version != sphinx_katex.katex_version:
        return ("%s is KaTeX %s, sphinxcontrib-katex %s expects %s"
                % (_KATEX, version, sphinx_katex.__version__,
                   sphinx_katex.katex_version))
    return None


def _builder_inited(app):
    """Point katex_css_path at a local copy (before sphinxcontrib.katex adds it)."""
    app.natron_katex_static = None
    if not _is_browser_builder(app.builder):
        return
    reason = _local_katex_problem()
    if reason is not None:
        logger.info("katex: %s; the HTML loads the KaTeX style sheet from %s "
                    "(run 'npm ci' in Documentation/ for a local copy)",
                    reason, app.config.katex_css_path)
        return
    dist = os.path.join(_KATEX, "dist")
    static = tempfile.mkdtemp(prefix="natron_katex.")
    os.makedirs(os.path.join(static, "katex", "fonts"))
    shutil.copyfile(os.path.join(dist, "katex.min.css"),
                    os.path.join(static, _KATEX_CSS))
    for name in sorted(os.listdir(os.path.join(dist, "fonts"))):
        if name.endswith(_FONT_EXTENSIONS):
            shutil.copyfile(os.path.join(dist, "fonts", name),
                            os.path.join(static, "katex", "fonts", name))
    app.config.html_static_path.append(static)
    app.config.katex_css_path = _KATEX_CSS
    app.natron_katex_static = static
    logger.info("katex: HTML math drawn by KaTeX %s, style sheet and fonts "
                "from %s", sphinx_katex.katex_version, dist)


def _build_finished(app, exception):
    if app.natron_katex_static:
        shutil.rmtree(app.natron_katex_static, ignore_errors=True)


def setup(app):
    if sphinx_katex is None:
        logger.info("katex: sphinxcontrib-katex is not installed; the HTML "
                    "math is drawn by MathJax instead (pip install -r "
                    "Documentation/source/requirements.txt for KaTeX)")
        return {"version": "1.0", "parallel_read_safe": True,
                "parallel_write_safe": True}
    app.setup_extension("sphinxcontrib.katex")
    app.config.html_math_renderer = "katex"
    # Before sphinxcontrib.katex's own builder-inited handler (priority 500),
    # which adds katex_css_path to the pages.
    app.connect("builder-inited", _builder_inited, priority=400)
    app.connect("build-finished", _build_finished)
    return {"version": "1.0", "parallel_read_safe": True,
            "parallel_write_safe": True}
