#!/bin/bash

set -e # Exit immediately if a command exits with a non-zero status
set -u # Treat unset variables as an error when substituting.
#set -x # Print commands and their arguments as they are executed.

source common.sh
source manageBuildOptions.sh
source manageLog.sh
updateBuildOptions

printStatusMessage "Building documentation..."

NATRON_DOC_PATH="${TMP_PATH}/Natron/Documentation"
pushd "$NATRON_DOC_PATH"

# The plug-in reference (Documentation/source/plugins, _group*.rst, _nodes.rst) is committed:
# it is regenerated from a build with all the plug-ins (see tools/README.md), not here.
# Set GENPLUGINDOCS=true to regenerate it with tools/genStaticDocs.sh (Python 3 and GNU sed) before
# building the HTML.
GENDOCS=true
GENPLUGINDOCS=false
GENPDF=false

if [ "$PKGOS" = "OSX" ]; then
    RES_DIR="${TMP_PORTABLE_DIR}.app/Contents/Resources"
else
    RES_DIR="$TMP_PORTABLE_DIR/Resources"
fi
[ ! -d "$RES_DIR/docs" ] && mkdir -p "$RES_DIR/docs"

if "$GENDOCS"; then

    NATRON_RENDERER_BIN="NatronRenderer"

    # generate the plugins doc first
    if "$GENPLUGINDOCS"; then
        if [ "$PKGOS" = "Linux" ]; then
            env LD_LIBRARY_PATH="${SDK_HOME}/lib" "$NATRON_DOC_PATH"/../tools/genStaticDocs.sh "$TMP_PORTABLE_DIR/bin/$NATRON_RENDERER_BIN" "$TMPDIR/natrondocs$$" .
        elif [ "$PKGOS" = "Windows" ]; then
            "$NATRON_DOC_PATH"/../tools/genStaticDocs.sh "$TMP_PORTABLE_DIR/bin/${NATRON_RENDERER_BIN}.exe" "$TMPDIR/natrondocs$$" .
        elif [ "$PKGOS" = "OSX" ]; then
            "$NATRON_DOC_PATH"/../tools/genStaticDocs.sh "${TMP_PORTABLE_DIR}.app/Contents/MacOS/$NATRON_RENDERER_BIN" "$TMPDIR/natrondocs$$" .
        fi
    fi

    if [ "$PKGOS" = "Linux" ]; then
        SPHINX_BIN="sphinx-build"
    elif [ "$PKGOS" = "Windows" ]; then
        SPHINX_BIN="sphinx-build.exe"
    elif [ "$PKGOS" = "OSX" ]; then
        #SPHINX_BIN="sphinx-build-${PYVER}"
        SPHINX_BIN="sphinx-build" # select with 'sudo port select --set sphinx py37-sphinx'
    fi
    # The OpenFX Programming Guide and Reference (Developers Guide) add about
    # 10 MB: leave them out of the bundled documentation (they are online).
    # The diagrams are drawn only if sphinxcontrib-mermaid is installed and
    # Documentation/node_modules exists (npm ci); otherwise they are shown as
    # source. The math is drawn by KaTeX if sphinxcontrib-katex is installed,
    # otherwise by MathJax (see Documentation/source/_ext/natron_katex.py).
    export NATRON_DOCS_OPENFX=0
    # The bundled documentation uses Sphinx's alabaster theme, which every SDK
    # has, with the palette of _static/natron.css (see source/conf.py).
    export NATRON_DOCS_BUNDLED=1
    # -j auto: read and write the pages on every core. The extensions of source/_ext declare
    # themselves parallel-safe, as do sphinxcontrib-mermaid and sphinxcontrib-katex. Sphinx
    # builds in parallel only where it can fork (macOS, Linux), and serially on Windows.
    $SPHINX_BIN -j auto -b html source html
    cp -R html "$RES_DIR/docs/"
fi


if "$GENPDF" && command -v pdflatex >/dev/null 2>&1 && [ ! -f "$RES_DIR/docs/Natron.pdf" ]; then
    $SPHINX_BIN -b latex source pdf
    pushd pdf
    # we have to run twice pdflatex, then makeindex, then pdflatex again
    pdflatex -shell-escape -interaction=nonstopmode -file-line-error Natron.tex | grep ".*:[0-9]*:.*"
    pdflatex -shell-escape -interaction=nonstopmode -file-line-error Natron.tex | grep ".*:[0-9]*:.*"
    makeindex Natron
    pdflatex -shell-escape -interaction=nonstopmode -file-line-error Natron.tex | grep ".*:[0-9]*:.*"
    popd
    cp pdf/Natron.pdf "$RES_DIR/docs/"
fi

popd

echo "Done!"

# Local variables:
# mode: shell-script
# sh-basic-offset: 4
# sh-indent-comment: t
# indent-tabs-mode: nil
# End:
