#!/usr/bin/env python3
"""Check that every local file that an SDK recipe names is in git, and that git checks out the
files of the Windows package repository byte for byte.

The SDKs and the Windows package repository are built from recipes that name files next to them:
patches, scripts and config files. A file that is on the author's disk but not in git (forgotten,
or matched by a .gitignore pattern) builds locally and fails in CI, often hours into a run. This
script lists the local files that the recipes name and reports those that `git ls-files` doesn't
list:
- tools/MINGW-packages/*/PKGBUILD: the `source` entries that are not URLs (makepkg's rule: no
  `::` and no `://`) and the `install` and `changelog` files, read by sourcing the PKGBUILD in bash
  for each MSYS2 environment that Natron builds (UCRT64 and CLANGARM64), as makepkg does, and the
  public key keys/pgp/<fingerprint>.asc of each of its `validpgpkeys` (import_pgp_keys.sh);
- tools/MacPorts/**/Portfile: the `patchfiles`, `patchfiles-append` and `patchfiles-prepend`
  entries (in files/, unless the Portfile sets `patch_sites`) and the `${filespath}/...` paths;
- the scripts of tools/jenkins (the Linux SDK's and the installers'): the `$INC_PATH/...` paths
  (INC_PATH is tools/jenkins/include).
A name with a variable (`${OPENJPEG2_VERSION}`, a loop variable, a Tcl `${name}`) or a shell
wildcard is a pattern: some file in git must match it.
The Portfiles are read with a few regular expressions, not a Tcl parser: names given otherwise
(`xinstall -W ${filespath} name`, `[file join ${filespath} name]`, a `patchfiles-append` inside
a one-line block) are not checked. tools/docker has no Dockerfile to check: build.sh writes its
own, whose COPY sources are build outputs.

makepkg checks the sha256 of each local source of a PKGBUILD, and the package repository's scripts
read their data files with awk (git_sources_mirror.txt's sha256 fields), so git must not convert
the line endings of tools/MINGW-packages: on a Windows runner (core.autocrlf true), a file with the
`text` attribute is checked out with CRLF line endings, and a sum no longer matches. Every file
there must have `text` unset in .gitattributes.

Usage: check_recipe_files.py [ROOT]   (ROOT: the repository, default: the one of this script)
Exit status: 0 if every file is in git and checked out unchanged, 1 if not, 2 on an error.
"""

from __future__ import annotations

import fnmatch
import os
import pathlib
import re
import subprocess
import sys

# The MSYS2 environments of tools/MINGW-packages (natron_repo_common.sh), as makepkg-mingw sets
# them.
MSYS2_ENVS = (
    {'MSYSTEM': 'UCRT64', 'MINGW_PREFIX': '/ucrt64', 'CARCH': 'x86_64',
     'MINGW_PACKAGE_PREFIX': 'mingw-w64-ucrt-x86_64'},
    {'MSYSTEM': 'CLANGARM64', 'MINGW_PREFIX': '/clangarm64', 'CARCH': 'aarch64',
     'MINGW_PACKAGE_PREFIX': 'mingw-w64-clang-aarch64'},
)

# Prints the PKGBUILD's local files, NUL-separated: makepkg's source rule (lib/source.sh:
# get_filename, get_url: "name::url" and "proto://..." are downloads), plus install and changelog,
# and the keys/pgp file of each validpgpkeys fingerprint (import_pgp_keys.sh imports them).
_PKGBUILD_SCRIPT = r'''
exec 3>&1 > /dev/null
emit() { for s in "$@"; do case $s in *::*|*://*) ;; *) printf '%s\0' "$s" >&3;; esac; done; }
source ./PKGBUILD || exit 3
emit "${source[@]}"
v="source_${CARCH}[@]"; emit "${!v}"
[ -n "$install" ] && emit "$install"
[ -n "$changelog" ] && emit "$changelog"
for k in "${validpgpkeys[@]}"; do emit "keys/pgp/$k.asc"; done
exit 0
'''

_VAR = re.compile(r'\$\{[^}]*\}|\$[A-Za-z_][A-Za-z0-9_]*|\[[^\]]*\]')


def _pattern(name: str) -> str:
    """Returns the fnmatch pattern of a name: a variable or Tcl substitution matches anything."""
    return _VAR.sub('*', name)


def pkgbuild_files(pkgbuild: pathlib.Path, bash: str = 'bash') -> set[str]:
    """Returns the local files that a PKGBUILD names, for every MSYS2 environment.

    Args:
        pkgbuild: the PKGBUILD.
        bash: the bash that sources it.

    Returns:
        The names, relative to the PKGBUILD's directory.

    Raises:
        RuntimeError: bash could not source the PKGBUILD.
    """
    names: set[str] = set()
    for env in MSYS2_ENVS:
        out = subprocess.run([bash, '--noprofile', '--norc', '-c', _PKGBUILD_SCRIPT],
                             cwd=pkgbuild.parent,
                             env={'PATH': os.environ.get('PATH', '/usr/bin:/bin'), **env},
                             capture_output=True, check=False)
        if out.returncode != 0:
            raise RuntimeError(f'{pkgbuild}: bash could not source it for {env["MSYSTEM"]} '
                               f'(status {out.returncode}): {out.stderr.decode(errors="replace")}')
        names.update(n for n in out.stdout.decode().split('\0') if n)
    return names


def _tcl_words(text: str, start: int) -> list[str]:
    """Returns the words of the Tcl command that starts at `start`, up to its end.

    The command ends at the end of a line that doesn't end with a backslash, or at a word that
    starts with `#`, `;` or `}` (a comment, the next command, the end of the block). List braces
    are dropped.
    """
    words: list[str] = []
    for line in text[start:].splitlines():
        for word in line.rstrip().rstrip('\\').split():
            if word[0] in '#;}':
                return [w for w in words if w]
            words.append(word.strip('{}"'))
        if not line.rstrip().endswith('\\'):
            break
    return [w for w in words if w]


def portfile_files(portfile: pathlib.Path) -> set[str]:
    """Returns the local files that a Portfile names, relative to the Portfile's directory."""
    text = portfile.read_text(errors='replace')
    names: set[str] = set()
    remote_patches = re.search(r'^\s*patch_sites\b', text, re.M) is not None
    if not remote_patches:
        for m in re.finditer(r'^[ \t]*patchfiles(?:-append|-prepend)?(?=\s)', text, re.M):
            names.update('files/' + word for word in _tcl_words(text, m.end()))
    for m in re.finditer(r'\$\{filespath\}/([^\s"\]}\\;]+)', text):
        names.add('files/' + m.group(1))
    return names


def linux_sdk_files(script: pathlib.Path, inc_path: str) -> set[str]:
    """Returns the `$INC_PATH/...` files that a script names, relative to the repository."""
    text = script.read_text(errors='replace')
    names = set()
    for m in re.finditer(r'\$\{?INC_PATH\}?"?/((?:[A-Za-z0-9_.+*?-]|\$\{[A-Za-z0-9_]+\}|'
                         r'\$[A-Za-z_][A-Za-z0-9_]*|/)+)', text):
        names.add(f'{inc_path}/{m.group(1).rstrip("/.")}')
    return names


def missing(root: pathlib.Path, tracked: set[str], bash: str = 'bash') -> list[str]:
    """Returns one line per named file that is not in `tracked` (paths relative to root).

    Raises:
        RuntimeError: a PKGBUILD could not be sourced.
    """
    problems = []
    tracked_dirs = {str(d) for p in tracked for d in pathlib.PurePosixPath(p).parents}

    def check(recipe: pathlib.Path, base: str, names: set[str]) -> None:
        rel = recipe.relative_to(root).as_posix()
        for name in sorted(names):
            path = str(pathlib.PurePosixPath(base) / name) if base else name
            path = str(pathlib.PurePosixPath(path))
            pattern = _pattern(path)
            if pattern != path or any(c in path for c in '*?['):
                if not any(fnmatch.fnmatchcase(p, pattern) or fnmatch.fnmatchcase(p, pattern + '/*')
                           for p in tracked):
                    problems.append(f'{rel}: names {name}, and no file in git matches {pattern}')
            elif path not in tracked and path not in tracked_dirs:
                problems.append(f'{rel}: names {name}, which is not in git ({path})')

    def recipes(pattern: str) -> list[pathlib.Path]:
        return sorted(root / p for p in tracked if fnmatch.fnmatchcase(p, pattern))

    for pkgbuild in recipes('tools/MINGW-packages/*/PKGBUILD'):
        check(pkgbuild, pkgbuild.parent.relative_to(root).as_posix(),
              pkgbuild_files(pkgbuild, bash))
    for portfile in recipes('tools/MacPorts/*Portfile'):
        if portfile.name == 'Portfile':
            check(portfile, portfile.parent.relative_to(root).as_posix(), portfile_files(portfile))
    for script in recipes('tools/jenkins/*.sh'):
        check(script, '', linux_sdk_files(script, 'tools/jenkins/include'))
    return problems


def package_repository_files(tracked: set[str]) -> list[str]:
    """Returns the tracked files of the Windows package repository's recipes, tools/MINGW-packages.

    Args:
        tracked: the tracked paths, relative to the repository.

    Returns:
        The paths under tools/MINGW-packages, sorted.
    """
    return sorted(p for p in tracked if p.startswith('tools/MINGW-packages/'))


def converted(root: pathlib.Path, paths: list[str]) -> list[str]:
    """Returns one line per path whose line endings git may convert on checkout (`text` not unset).

    Args:
        root: the git repository.
        paths: the paths to check, relative to root.

    Raises:
        subprocess.CalledProcessError: git check-attr failed.
    """
    if not paths:
        return []
    out = subprocess.run(['git', 'check-attr', '-z', '--stdin', 'text'], cwd=root,
                         input='\0'.join(paths).encode() + b'\0', capture_output=True,
                         check=True).stdout.decode().split('\0')
    # NUL-separated triples: path, attribute, value
    return [f'{path}: its `text` attribute is {value}, so a Windows checkout may convert its line '
            'endings, which breaks a makepkg sha256 check or a sum that a script reads (unset '
            '`text` in .gitattributes)'
            for path, _, value in zip(out[0::3], out[1::3], out[2::3]) if value != 'unset']


def main(argv: list[str] | None = None) -> int:
    argv = sys.argv[1:] if argv is None else argv
    root = pathlib.Path(argv[0] if argv else pathlib.Path(__file__).resolve().parent.parent)
    try:
        out = subprocess.run(['git', 'ls-files', '-z'], cwd=root, capture_output=True,
                             check=True).stdout.decode()
        tracked = {p for p in out.split('\0') if p}
        problems = missing(root, tracked)
        problems += converted(root, package_repository_files(tracked))
    except (OSError, subprocess.CalledProcessError, RuntimeError) as e:
        print(f'error: {e}', file=sys.stderr)
        return 2
    for line in problems:
        print(line)
    if problems:
        print(f'{len(problems)} problem(s): add the files that are not in git (git add -f if a '
              '.gitignore pattern matches them, then fix the pattern), and unset `text` for the '
              'files that git may convert')
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
