"""The analysis and the report of sdk_usage_linux.py and sdk_usage_windows.py.

Each of those scripts loads an Sdk (the packages of the SDK, their files and
their dependencies) and lists the binary files of a package and the
libraries that they load; analyze() then sorts the SDK's packages into used
and unused ones, as sdk_usage_macos.py does for the MacPorts SDK, whose
chains, format_chain, first_of and human it shares.

A package of the SDK is used when:
- the package bundles or links one of its binary files (matched by file
  name: the bundled copies keep the names of the SDK's files);
- the build uses its data or static libraries (the script's input table);
- the build scripts run one of its tools (the script's tool table), with the
  packages that those tools' files link, recursively.
Every other package is reported with the shortest chain of dependencies that
pulls it in, from a requested package (Windows: the explicitly installed
ones), else from a used package (Linux, whose SDK requests nothing).
"""

import collections
import os
import sys

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
# pylint: disable=wrong-import-position
from sdk_usage_macos import chains, first_of, format_chain, human  # noqa: E402

# the number of groups in the report's roll-up of the unused packages
_ROLL_UP = 15


class Sdk:
    """The packages of an SDK.

    Attributes:
      version: {package: version}.
      files: {package: [paths]}.
      sizes: {package: the size of its files, in bytes}.
      binary: {package: [paths of its binary files]} (libraries, programs).
      edges: {package: {dependency: kind}}, kind 'lib' (a library that its
        files link), 'lib/run' (a registered dependency) or 'build' (a
        build dependency).
      requested: the packages that the SDK asks for by name (may be empty).
      key: maps a file path to the key that matches it with a bundled file
        (its name; lowercase on Windows).
    """

    def __init__(self, version, files, sizes, binary, edges, requested,
                 key=os.path.basename):
        self.version = version
        self.files = files
        self.sizes = sizes
        self.binary = binary
        self.edges = edges
        self.requested = set(requested)
        self.key = key
        self.index = collections.defaultdict(
            lambda: collections.defaultdict(list))
        for package, paths in binary.items():
            for path in paths:
                self.index[key(path)][package].append(path)

    def packages(self):
        """Returns the names of the packages, sorted."""
        return sorted(self.version)

    def resolve(self, name):
        """Returns {package: [its files]} for the library name, or {}.

        When several packages have a file of that name, the one with the
        shortest path wins (lib/ over a subdirectory); a tie returns them
        all.
        """
        cands = self.index.get(self.key(name))
        if not cands:
            return {}
        depth = {p: min(f.count('/') for f in paths)
                 for p, paths in cands.items()}
        shortest = min(depth.values())
        return {p: [f for f in cands[p] if f.count('/') == shortest]
                for p, n in depth.items() if n == shortest}


Result = collections.namedtuple(
    'Result', 'used unused unmatched ambiguous not_found meta')


def analyze(sdk, bundle_files, references, tool_packages, input_packages,
            sdk_build_packages=None):
    """Classifies the packages of sdk.

    Args:
      sdk: an Sdk.
      bundle_files: the paths of the binary files of the package, relative
        to it.
      references: the names of the libraries that they load.
      tool_packages, input_packages: {package or (alternatives): where}: the
        packages whose tools the build scripts run, and those whose data or
        static libraries the build uses. An entry with alternatives (gcc or
        clang) uses those of them that the SDK has.
      sdk_build_packages: {package: where}, the packages that only build
        the SDK itself (its tools, or the headers or static libraries of
        other packages), or None.

    Returns:
      A Result: used maps a package to the reasons it is used, unused maps a
      package to its chain (None if nothing pulls it in), unmatched lists
      the package's files and references of no SDK package, ambiguous maps
      a library to its packages, not_found lists the entries of
      tool_packages, input_packages and sdk_build_packages that match no
      package of the SDK, meta lists the packages with no files when
      the SDK has requested packages (meta-packages: neither used nor
      unused, they only pull in others; without requested packages, a
      package with no files is unused).
    """
    packages = set(sdk.packages())
    used = collections.defaultdict(list)
    in_bundle = {sdk.key(f) for f in bundle_files}
    names = {sdk.key(f): os.path.basename(f) for f in bundle_files}
    for r in references:
        names.setdefault(sdk.key(r), r)
    bundled = collections.defaultdict(set)
    unmatched, ambiguous = [], {}
    for k in sorted(names):
        found = sdk.resolve(k)
        if not found:
            unmatched.append(names[k] + ('' if k in in_bundle
                                         else ' (linked, not bundled)'))
            continue
        if len(found) > 1:
            ambiguous[names[k]] = sorted(found)
        for p in found:
            bundled[p].add(names[k])
    for p, libs in bundled.items():
        used[p].append('bundled: ' + first_of(sorted(libs)))

    def present(entry):
        return [p for p in (entry if isinstance(entry, tuple) else (entry,))
                if p in packages]

    not_found = sorted(' or '.join(e) if isinstance(e, tuple) else e
                       for e in list(input_packages) + list(tool_packages)
                       + list(sdk_build_packages or {})
                       if not present(e))
    for entry, where in input_packages.items():
        for p in present(entry):
            used[p].append('build input: ' + where)
    for entry, where in (sdk_build_packages or {}).items():
        for p in present(entry):
            used[p].append('builds the SDK: ' + where)
    tools = []
    for entry, where in tool_packages.items():
        for p in present(entry):
            used[p].append('tool: ' + where)
            tools.append(p)
    run_edges = {p: {d: k for d, k in deps.items() if k != 'build'}
                 for p, deps in sdk.edges.items()}
    for p, chain in sorted(chains(packages, tools, run_edges).items()):
        if len(chain) > 1:
            used[p].append('needed by tool ' + format_chain(chain, run_edges))
    roots = sdk.requested & packages or set(used)
    found_chains = chains(packages, roots, sdk.edges)
    # A package manager's meta-package (Windows) installs no file on
    # purpose; a build step (Linux, no requested packages) with an empty
    # manifest installed nothing, and is a removal candidate.
    meta = sorted(p for p in packages
                  if sdk.requested and p not in used
                  and not sdk.files.get(p))
    unused = {p: found_chains.get(p) for p in packages
              if p not in used and p not in meta}
    return Result(dict(used), unused, unmatched, ambiguous, not_found, meta)


def _by_name(p):
    return (p.lower(), p)


def _named(sdk, p):
    """Returns 'package version', or the package alone if it has none."""
    return ('%s %s' % (p, sdk.version.get(p, ''))).strip()


def report(title, sdk, result, preamble=(), script='the script'):
    """Returns the Markdown report of the result of analyze.

    Args:
      title: the report's title.
      sdk: the Sdk given to analyze.
      result: the Result of analyze.
      preamble: lines after the counts (where the data came from, limits).
      script: the name of the script, whose tables a not_found entry asks
        to update.
    """
    used, unused, unmatched, ambiguous, not_found, meta = result
    sizes = sdk.sizes
    root_kind = 'requested' if sdk.requested else 'used'
    out = ['# ' + title, '',
           '%d packages in the SDK: %d used, %d unused (%s)%s.' % (
               len(sdk.version), len(used), len(unused),
               human(sum(sizes.get(p, 0) for p in unused)),
               ', %d meta-packages (no files: %s)'
               % (len(meta), first_of(meta)) if meta else '')]
    if preamble:
        out += [''] + list(preamble)
    if not_found:
        out += ['', '**Configured tools or build inputs that the SDK does'
                ' not have** (update the tables of %s): %s.'
                % (script, ', '.join('`%s`' % e for e in not_found))]

    groups = collections.defaultdict(list)
    for p, chain in unused.items():
        groups[chain[0] if chain else None].append(p)
    out += ['', '## Unused packages by the %s package that pulls them in'
            % root_kind, '',
            'The %d biggest groups.' % _ROLL_UP, '',
            '| %s package | Unused packages | Size |' % root_kind.capitalize(),
            '|---|---:|---:|']
    groups = sorted(groups.items(),
                    key=lambda g: (-sum(sizes.get(p, 0) for p in g[1]),
                                   _by_name(g[0] or '')))
    for root, members in groups[:_ROLL_UP]:
        out.append('| %s | %d | %s |' % (
            root or '(none: nothing %s depends on them)' % root_kind,
            len(members), human(sum(sizes.get(p, 0) for p in members))))
    rest = [p for _, members in groups[_ROLL_UP:] for p in members]
    if rest:
        out.append('| %d others | %d | %s |' % (
            len(groups) - _ROLL_UP, len(rest),
            human(sum(sizes.get(p, 0) for p in rest))))

    out += ['', '## Unused packages', '',
            'Biggest first. The chain is the shortest one from a %s package'
            ' (`->`: a library that its files link, or a run dependency;'
            ' `--build-->`: a build dependency). A used package that depends'
            ' on an unused one keeps it, unless that package changes;'
            ' "(build)": a build dependency.' % root_kind, '',
            '| Package | Size | Pulled in by |'
            ' Used packages that depend on it |',
            '|---|---:|---|---|']
    dependents = collections.defaultdict(set)
    for p, deps in sdk.edges.items():
        if p in used:
            for d, kind in deps.items():
                dependents[d].add(p + (' (build)' if kind == 'build' else ''))
    for p in sorted(unused, key=lambda p: (-sizes.get(p, 0),) + _by_name(p)):
        chain = unused[p]
        if chain is None:
            why = 'nothing %s depends on it' % root_kind
        elif len(chain) == 1:
            why = root_kind
        else:
            why = format_chain(chain, sdk.edges)
        out.append('| %s | %s | %s | %s |' % (
            _named(sdk, p), human(sizes.get(p, 0)), why,
            first_of(sorted(dependents[p], key=_by_name))))
    out += ['', '## Used packages', '', '| Package | Size | Why |',
            '|---|---:|---|']
    for p in sorted(used, key=_by_name):
        out.append('| %s | %s | %s |' % (
            _named(sdk, p), human(sizes.get(p, 0)), '; '.join(used[p])))
    if ambiguous:
        out += ['', '## Libraries of several packages', '',
                'All of them count as used.', '']
        out += ['- `%s`: %s' % (lib, ', '.join(ps))
                for lib, ps in sorted(ambiguous.items())]
    out += ['', '## Binary files of the package that no SDK package provides',
            '', 'Natron and its plug-ins, the system libraries, and anything'
            ' else not from the SDK.', '',
            '<details><summary>%d files</summary>' % len(unmatched), '']
    out += ['- `%s`' % f for f in unmatched]
    out += ['', '</details>']
    return '\n'.join(out) + '\n'
