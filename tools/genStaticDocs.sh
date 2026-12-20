#!/bin/bash
# regenerate static documentation.
# Should be used using a snapshot build, eg:
# env FONTCONFIG_FILE=/Applications/Natron.app/Contents/Resources/etc/fonts/fonts.conf OCIO=/Applications/Natron.app/Contents/Resources/OpenColorIO-Configs/nuke-default/config.ocio OFX_PLUGIN_PATH=/Applications/Natron.app/Contents/Plugins ./genStaticDocs.sh ~/Development/Natron-2.1/Renderer/build/Debug/NatronRenderer  /var/tmp/natrondocs ~/Development/Natron-2.1/Documentation

#set -v
#set -x
set -u
set -e

NATRON_BIN="${1:-}"
TMP_FOLDER="${2:-}"
DOC_FOLDER="${3:-}"

if [ -z "$NATRON_BIN" ] || [ -z "$TMP_FOLDER" ] || [ -z "$DOC_FOLDER" ]; then
    echo "Usage: script NATRON_RENDERER TMP_FOLDER DOC_FOLDER"
    exit 1
fi
# NATRON_BIN, a command name (found on PATH) or a relative path, is made absolute here: the plug-in
# path step below runs in TMP_FOLDER and needs the directory of NATRON_BIN
case "$NATRON_BIN" in
    */*) ;;
    *) NATRON_BIN="$(command -v "$NATRON_BIN")" || { echo "Error: $1 not found"; exit 1; } ;;
esac
case "$NATRON_BIN" in
    /*) ;;
    *) NATRON_BIN="$(CDPATH= cd -- "$(dirname "$NATRON_BIN")" && pwd)/$(basename "$NATRON_BIN")" ;;
esac
# before anything is deleted below
[ -x "$NATRON_BIN" ] || { echo "Error: $1 not found"; exit 1; }

# The Markdown that NatronRenderer exports is converted to reStructuredText by md2rst.py (next to this
# script), with Python 3 (PYTHON, default python3). It writes the same reStructuredText as pandoc 2.3.1,
# which the script used before, including the grid tables that the multi-line table cells need.
PYTHON="${PYTHON:-python3}"
MD2RST="$(CDPATH= cd -- "$(dirname "$0")" && pwd)/md2rst.py"
if ! "$PYTHON" -c 'import sys; sys.exit(sys.version_info < (3, 6))'; then
    echo "Error: $PYTHON is not Python 3.6 or later (set PYTHON to a Python 3 interpreter)"
    exit 1
fi

SED=sed
if [ "$(uname -s)" = "Darwin" ]; then
    SED=gsed
fi

if [ -d "$DOC_FOLDER/source" ]; then
    # the glob must stay outside the quotes, or stale node group pages are kept
    # _prefs.rst is kept: the export writes this machine's values into it (thread count, RAM, cache
    # location, GPU devices), so it is not regenerated until the export writes neutral ones (#2801)
    rm -rf "$DOC_FOLDER"/source/_group*.rst "$DOC_FOLDER/source/_nodes.rst" "$DOC_FOLDER/source/plugins" || true
fi

if [ ! -d "$TMP_FOLDER" ]; then
    mkdir -p "$TMP_FOLDER" || exit 1
fi
rm -rf "${TMP_FOLDER:?}"/* || true
if [ ! -d "$TMP_FOLDER/plugins" ]; then
    mkdir -p "$TMP_FOLDER/plugins" || exit 1
fi
if [ ! -d "$DOC_FOLDER" ]; then
    mkdir -p "$DOC_FOLDER" || exit 1
fi
if [ ! -d "$DOC_FOLDER/source/plugins" ]; then
    mkdir -p "$DOC_FOLDER/source/plugins" || exit 1
fi

# the default settings, and the caches in TMP_FOLDER: the cache version of the user's caches is not touched (#2276)
OPTS=("--no-settings" "--cache-dir" "$TMP_FOLDER/cache")
if [ -n "${OFX_PLUGIN_PATH:-}" ]; then
    echo "OFX_PLUGIN_PATH=${OFX_PLUGIN_PATH:-}, setting useStdOFXPluginsLocation=False"
    OPTS=(${OPTS[@]+"${OPTS[@]}"} "--setting" "useStdOFXPluginsLocation=False")
fi

touch "$TMP_FOLDER/dummy.ntp"
"$NATRON_BIN" ${OPTS[@]+"${OPTS[@]}"} --export-docs "$TMP_FOLDER" "$TMP_FOLDER/dummy.ntp"
rm "$TMP_FOLDER/dummy.ntp"

START_DIR="$PWD"
pushd "$TMP_FOLDER"

for i in *.md; do
    "$PYTHON" "$MD2RST" "$i" "$(echo "$i"|$SED 's/\.md$/.rst/')"
done
# CImgBlur's description ends with the compiler that built it ("This plugin was compiled ... using
# Clang version ..."), which changes with the machine that regenerates the pages: leave that line
# out (https://github.com/NatronGitHub/openfx-misc/issues/625).
if [ -f plugins/net.sf.cimg.CImgBlur.md ]; then
    $SED -i '/^This plugin was compiled .* using /d' plugins/net.sf.cimg.CImgBlur.md
fi
# A plug-in that names its own bundle (Shadertoy's presets directory) writes the path of this
# build's plug-ins: write the path of the macOS application instead, as the committed pages do.
# This is done on the Markdown, before the tables are laid out. The plug-in directories are
# Natron's bundled one (next to NATRON_BIN, ../Plugins) and the OFX_PLUGIN_PATH ones, each matched
# literally (with Natron's Markdown escapes), up to the .ofx.bundle that follows it. A relative
# OFX_PLUGIN_PATH entry is taken from the directory the script was started in, as the export did.
NATRON_BIN="$NATRON_BIN" START_DIR="$START_DIR" "$PYTHON" - plugins/*.md <<'EOF_PATHS'
import os
import re
import sys

APP_PLUGINS = r'/Applications/Natron\.app/Contents/Plugins/OFX/Natron/'


def escaped(path):
    """A pattern for path as Natron's Markdown export writes it (punctuation may be escaped)."""
    return ''.join((r'\\?' if not c.isalnum() and c != '/' else '') + re.escape(c) for c in path)


start = os.environ['START_DIR']
dirs = set()
# Natron finds its bundled plug-ins next to its real executable (../Plugins), which a symlink may hide, or which the
# Linux packages' launcher script, one level above it, runs (Plugins)
for exe in (os.environ['NATRON_BIN'], os.path.realpath(os.environ['NATRON_BIN'])):
    for bundled in (os.path.join(os.path.dirname(exe), os.pardir, 'Plugins'), os.path.join(os.path.dirname(exe), 'Plugins')):
        dirs.update((os.path.normpath(bundled), os.path.realpath(bundled)))
# the export writes an OFX_PLUGIN_PATH entry as given, relative or not
for d in os.environ.get('OFX_PLUGIN_PATH', '').split(os.pathsep):
    if d:
        full = os.path.join(start, d)
        dirs.update((d, os.path.normpath(full), os.path.realpath(full)))
dirs = sorted(d.rstrip('/') for d in dirs if d.strip('/'))
# the directory starts the path: not preceded by a path character (/private/tmp/x is not /tmp/x)
pattern = re.compile(r'(?<![\w./\\-])(?:%s)/(?:[^\s/]+/)*?([^\s/]+\\?\.ofx\\?\.bundle)'
                     % '|'.join(escaped(d) for d in dirs))
for name in sys.argv[1:]:
    with open(name, encoding='utf-8') as f:
        text = f.read()
    new = pattern.sub(lambda m: APP_PLUGINS + m.group(1), text)
    if new != text:
        with open(name, 'w', encoding='utf-8', newline='\n') as f:
            f.write(new)
EOF_PATHS
for i in plugins/*.md; do
    "$PYTHON" "$MD2RST" "$i" "$(echo "$i"|$SED 's/\.md$/.rst/')"
    PLUG="$(echo "$i"|$SED 's/.md//;s#plugins/##')"
    $SED -i "1i.. _${PLUG}:\n" plugins/"${PLUG}".rst
    # multiline table element hack: in tables (lines beginning
    # with '|') replace "| . " with "| | "
    # see comments in source code in functions:
    # - convertFromPlainTextToMarkdown()
    # - Node::makeDocumentation()
    $SED -i '/^| /s/| \. /| | /g' plugins/"${PLUG}".rst
    # add properties for the Controls tables
    $SED -i 's/^CONTROLSTABLEPROPS/.. tabularcolumns:: |>{\\raggedright}p{0.2\\columnwidth}|>{\\raggedright}p{0.06\\columnwidth}|>{\\raggedright}p{0.07\\columnwidth}|p{0.63\\columnwidth}|\n\n.. cssclass:: longtable/g' plugins/"${PLUG}".rst

done
popd

for y in "$TMP_FOLDER"/*.rst; do
    [ "$(basename "$y")" = "_prefs.rst" ] && continue
    cp "$y" "$DOC_FOLDER/source" || exit 1
done
for z in "$TMP_FOLDER"/plugins/*.rst; do
    # Replace custom link, example: [linux](|html::/guide/linux.html#linux||rst::linux<Linux>|)
    # removes html::* and convert rst::* to a proper RST link, example: :ref:`linux<Linux>`
    $SED -i 's/<|html::.*||/|/g;s/|rst::\(.*\)|>.*__/:ref:\`\1\`/g' "${z}"

    # We insert rst-style refs in markdown as :ref:`label`, and md2rst.py
    # transforms these to :ref:``label`` - let's remove those double quotes
    # see sources/plugins/net.sf.openfx.MergeIn.rst for an example
    $SED -i 's/:ref:``\([^`]*\)``/:ref:`\1`/g' "${z}"
    
    cp "$z" "$DOC_FOLDER/source/plugins" || exit 1
done

for x in "$TMP_FOLDER"/plugins/*.png; do 
    cp "$x" "$DOC_FOLDER/source/plugins" || exit 1
done
echo "*** DONE!"
echo "Temporary files (markdown and rst) are still in $TMP_FOLDER"
echo "You can now safely remove these using:"
echo rm -rf "$TMP_FOLDER"

# Local Variables:
# indent-tabs-mode: nil
# sh-basic-offset: 4
# sh-indentation: 4
# End:
