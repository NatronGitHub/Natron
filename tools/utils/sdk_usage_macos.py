#!/usr/bin/env python3
"""Report which ports of the macOS MacPorts SDK a Natron DMG uses.

A port of the SDK is used when:
- the DMG bundles or links one of its Mach-O files (otool -L; the files of
  the DMG and their @rpath, @loader_path and @executable_path references are
  matched by their path from the .framework directory, else by file name);
- the build uses its data or static libraries (BUILD_INPUT_PORTS);
- the build scripts run one of its tools (TOOL_PORTS), with the ports that
  the registry records as their library and run dependencies;
- the build scripts run one of its programs (TOOL_FILES), with the ports of
  the libraries that they link (otool -L, through the SDK).
Every other active port is reported with the shortest chain of dependencies
that pulls it in from a requested port: the registry's library and run
dependencies, and, when a `port` command is given, the build dependencies of
the port index (`port info`: that MacPorts' ports tree must have every port
of the SDK, overlay ports included; the report lists the ones it lacks).

The ports and their files come from the SDK's registry
(PREFIX/var/macports/registry/registry.db), which records the paths of an SDK
installed under /opt/local; --prefix is where the SDK is now (/opt/local, or
an extracted SDK archive).

The report is Markdown, on the standard output or in --output. The script
only reports: its exit status is 0 unless it can't run.

Limits:
- When several ports have a library of that name, the one with the shortest
  path wins (prefix/lib over prefix/libexec/<port>/lib). For a COMMERCIAL
  DMG, which bundles the -lgpl ports' copies (ffmpeg-lgpl, libraw-lgpl,
  libheif-lgpl, from libexec), the report counts the GPL ports as used and
  the -lgpl ones as unused.
- An @rpath reference of a TOOL_FILES library is resolved with that
  library's own LC_RPATH commands, not also with those of the programs that
  load it as dyld does; @executable_path is taken as the library's
  directory. A library found only that way would be left out.

With --owners FILE, it prints instead the ports that own each file that FILE
lists (one path per line, a package's libraries and programs), for
tools/license/source-archive.sh collect: "port<TAB>file" for every port that
has a file of that name under PREFIX's lib, libexec, bin, Library/Frameworks
or share (several lines when several ports have one), "-<TAB>file" when none
has.

Usage:
    sdk_usage_macos.py [--prefix DIR] [--port PORT] [--output FILE] DMG|DIR
    sdk_usage_macos.py [--prefix DIR] [--output FILE] --owners FILE
Example (the SDK of the build, at /opt/local):
    tools/utils/sdk_usage_macos.py --port /opt/local/bin/port Natron.dmg
"""

import argparse
import collections
import os
import re
import shutil
import sqlite3
import struct
import subprocess
import sys
import tempfile
import time

# Ports that the build scripts run, and where. The ports of their registered
# dependencies are used too. Ports of the DMG (python311...) need no entry.
TOOL_PORTS = {
    'cmake': 'builds Natron and the plug-ins (tools/jenkins/build-natron.sh,'
             ' build-plugins.sh)',
    'coreutils': 'gtimeout and gsort (TIMEOUT and GSORT in'
                 ' tools/jenkins/common.sh)',
    'git': 'GIT in tools/jenkins/common.sh, for checkout-repository.sh'
           ' (else the system git)',
    'gsed': 'GSED in tools/jenkins/common.sh, for build-OSX-installer.sh',
    'ninja': 'the CMake generator of those builds',
    'pkgconfig': 'pkg_check_modules in the CMake builds',
    'py311-dmgbuild': 'makes the DMG (tools/jenkins/build-OSX-installer.sh)',
    'py311-sphinx': 'sphinx-build, the documentation in the DMG'
                    ' (tools/jenkins/gen-natron-doc.sh)',
}

# Programs that the build scripts run, in ports much bigger than them: the
# ports of the libraries that they link are used, not the registered
# dependencies of their ports (qt5-qttools' clang-19, for qdoc). Paths
# relative to the prefix.
TOOL_FILES = {
    'libexec/qt5/bin/macdeployqt': 'tools/jenkins/build-OSX-installer.sh',
    'Library/Frameworks/Python.framework/Versions/3.11/lib/python3.11/'
    'site-packages/shiboken2_generator/shiboken2':
        'generates the Python bindings (Engine/, Gui/CMakeLists.txt)',
}

# Ports whose files the build uses and the DMG doesn't link: data, static
# libraries.
BUILD_INPUT_PORTS = {
    'gtest': 'a static library, for the Tests program of the macOS job of'
             ' ci.yml',
    'ImageMagick7': 'a static library (+natron), linked into Arena.ofx'
                    ' (openfx-arena CMakeLists.txt)',
    'poppler-data': 'share/poppler, copied by'
                    ' tools/jenkins/build-OSX-installer.sh',
}

REGISTERED_PREFIX = '/opt/local'

# Mach-O magic numbers, read big-endian (both byte orders, thin and fat).
_THIN_MAGICS = (0xfeedface, 0xfeedfacf, 0xcefaedfe, 0xcffaedfe)
_FAT_MAGICS = (0xcafebabe, 0xcafebabf)
_OTOOL_BATCH = 200
# the number of groups in the report's roll-up of the unused ports
_ROLL_UP = 15


def is_macho(path):
    """Returns True if the regular file at path is a Mach-O file."""
    try:
        with open(path, 'rb') as f:
            head = f.read(8)
    except OSError:
        return False
    if len(head) < 8:
        return False
    magic, count = struct.unpack('>II', head)
    # Java class files share the fat magic: their second word is a version.
    return magic in _THIN_MAGICS or (magic in _FAT_MAGICS and count < 20)


def match_key(path):
    """Returns the key that matches a library path with an SDK file.

    The path from the .framework directory for a file in a framework
    (QtCore.framework/Versions/5/QtCore, Python.framework/.../_ssl.so),
    else the file name.
    """
    i = path.rfind('.framework/')
    if i >= 0:
        return path[path.rfind('/', 0, i) + 1:]
    return os.path.basename(path)


def version_free(key):
    """Returns key with V as its framework version (Versions/Current)."""
    return re.sub(r'\.framework/Versions/[^/]+/', '.framework/Versions/V/',
                  key)


class Registry:
    """The active ports of a MacPorts registry: files and dependencies.

    Attributes:
      version: {port: version_revision+variants}.
      requested: the requested ports.
      files: {port: [registered paths]}.
      binary: {port: [registered paths of its Mach-O files]}.
      deps: {port: set of its library and run dependencies}.
      inactive: the names of the ports that have no active version.
      older: 'name version' of the inactive rows of active ports (older
        versions, stale rows when their image is gone).
    """

    def __init__(self, db_path):
        # a copy, with its write-ahead log: the SDK's registry may have
        # changes there, and may be read-only (sqlite writes its -shm file)
        tmp = tempfile.mkdtemp(prefix='sdk-usage-registry.')
        try:
            for suffix in ('', '-wal'):
                if os.path.exists(db_path + suffix):
                    shutil.copyfile(db_path + suffix,
                                    os.path.join(tmp, 'registry.db' + suffix))
            con = sqlite3.connect(os.path.join(tmp, 'registry.db'))
            try:
                self._load(con)
            finally:
                con.close()
        finally:
            shutil.rmtree(tmp)

    def _load(self, con):
        rows = con.execute(
            'SELECT id, name, version, revision, variants, requested'
            " FROM ports WHERE state = 'installed'").fetchall()
        names = {r[0]: r[1] for r in rows}
        self.version = {r[1]: '%s_%s%s' % (r[2], r[3], r[4] or '')
                        for r in rows}
        self.requested = {r[1] for r in rows if r[5]}
        self.files = collections.defaultdict(list)
        self.binary = collections.defaultdict(list)
        for pid, path, binary in con.execute(
                'SELECT id, actual_path, binary FROM files WHERE active = 1'):
            if pid in names:
                self.files[names[pid]].append(path)
                if binary or path.endswith(('.dylib', '.so')):
                    self.binary[names[pid]].append(path)
        self.deps = collections.defaultdict(set)
        for pid, dep in con.execute('SELECT id, name FROM dependencies'):
            if pid in names:
                self.deps[names[pid]].add(dep)
        rows = con.execute(
            'SELECT name, version, revision, variants FROM ports'
            " WHERE state != 'installed'").fetchall()
        self.inactive = sorted({r[0] for r in rows
                                if r[0] not in self.version}, key=str.lower)
        self.older = sorted(('%s %s_%s%s' % (r[0], r[1], r[2], r[3] or '')
                             for r in rows if r[0] in self.version),
                            key=str.lower)

    def ports(self):
        """Returns the names of the active ports, sorted."""
        return sorted(self.version)


def build_index(binary_files):
    """Maps paths and match keys to {port: [paths]}, from {port: [paths]}."""
    index = collections.defaultdict(lambda: collections.defaultdict(list))
    for port, paths in binary_files.items():
        for path in paths:
            for key in {path, match_key(path), os.path.basename(path)}:
                index[key][port].append(path)
    return index


def resolve(index, path):
    """Returns {port: [its files]} for the library at path, or {} if none.

    An absolute path must be the file's (the files of the DMG are given by
    their relative paths); else the match key is tried, then the file name.
    When several ports have a file of that name (libraw and libraw-lgpl), the
    one with the shortest path wins (prefix/lib over prefix/libexec/...); a
    tie returns them all.
    """
    if path.startswith('/'):
        cands = index.get(path)
    else:
        cands = index.get(match_key(path)) or index.get(os.path.basename(path))
    if not cands:
        return {}
    depth = {port: min(p.count('/') for p in paths)
             for port, paths in cands.items()}
    shortest = min(depth.values())
    return {port: [p for p in cands[port] if p.count('/') == shortest]
            for port, n in depth.items() if n == shortest}


# the directories whose files owners() matches (source-archive.sh's choice)
OWNER_DIRS = tuple(REGISTERED_PREFIX + d + '/' for d in
                   ('/lib', '/libexec', '/bin', '/Library/Frameworks',
                    '/share'))


def owners(registry, bundled):
    """Returns [(port or '-', file)] for the files of a package.

    Every port that has a registered file of the same name under OWNER_DIRS
    owns it (all of them, unlike resolve(), which keeps the shortest path:
    source-archive.sh takes the sources of each candidate); '-' when none.
    """
    index = build_index({p: [f for f in files if f.startswith(OWNER_DIRS)]
                         for p, files in registry.files.items()})
    found = []
    for path in bundled:
        cands = index.get(os.path.basename(path))
        if cands:
            found += [(port, path) for port in sorted(cands)]
        else:
            found.append(('-', path))
    return found


def chains(ports, sources, edges):
    """Returns {port: [source, ..., port]}, the shortest chains of edges.

    edges maps a port to {dependency: kind}. A port that no source reaches
    has no entry.
    """
    parent = {p: None for p in sources if p in ports}
    queue = collections.deque(sorted(parent))
    while queue:
        p = queue.popleft()
        for d in sorted(edges.get(p, {})):
            if d in ports and d not in parent:
                parent[d] = p
                queue.append(d)
    result = {}
    for p in parent:
        chain = [p]
        while parent[chain[-1]] is not None:
            chain.append(parent[chain[-1]])
        result[p] = chain[::-1]
    return result


def format_chain(chain, edges):
    """Returns 'a -> b --build--> c' for the chain [a, b, c]."""
    parts = [chain[0]]
    for a, b in zip(chain, chain[1:]):
        parts.append(('--build--> ' if edges[a][b] == 'build' else '-> ') + b)
    return ' '.join(parts)


def first_of(names, count=3):
    """Returns the first count names, and how many more there are."""
    more = ' +%d' % (len(names) - count) if len(names) > count else ''
    return ', '.join(names[:count]) + more


def human(size):
    """Returns a size in bytes as text: '3.0 MB'."""
    if size < 1024:
        return '%d B' % size
    for unit in ('KB', 'MB', 'GB'):
        size /= 1024.0
        if size < 1024 or unit == 'GB':
            return '%.1f %s' % (size, unit)
    return ''


Result = collections.namedtuple(
    'Result', 'used unused unmatched ambiguous edges not_found')


def analyze(registry, bundle_files, references, links=None, realpath=None,
            build_edges=None, tool_ports=None, tool_files=None,
            input_ports=None):
    """Classifies the active ports of registry.

    Args:
      registry: a Registry.
      bundle_files: the paths of the Mach-O files in the DMG, relative to it.
      references: the libraries that they load (otool -L).
      links: maps a registered path to the registered paths of the libraries
        that it links; None: the tool files are left out.
      realpath: maps a registered path to the one that it is a symbolic link
        to, if it is one; None: no links.
      build_edges: {port: set of build dependencies}, or None.
      tool_ports, input_ports: {port: where}, TOOL_PORTS and
        BUILD_INPUT_PORTS by default.
      tool_files: {registered path: where}, the TOOL_FILES by default.

    Returns:
      A Result: used maps a port to the reasons it is used, unused maps a
      port to its chain (None if no requested port pulls it in), unmatched
      lists the DMG's files and absolute references of no port, ambiguous
      maps a library to its ports, edges maps a port to {dependency: 'build'
      or 'lib/run'}, not_found lists the entries of tool_ports, input_ports
      and tool_files that match no port or file of the SDK.
    """
    realpath = realpath or (lambda path: path)
    tool_ports = TOOL_PORTS if tool_ports is None else tool_ports
    input_ports = BUILD_INPUT_PORTS if input_ports is None else input_ports
    if tool_files is None:
        tool_files = {REGISTERED_PREFIX + '/' + f: w
                      for f, w in TOOL_FILES.items()}
    ports = set(registry.ports())
    index = build_index(registry.binary)
    used = collections.defaultdict(list)

    # the DMG's files, and their references to other files (a relative
    # reference to a file of the DMG is that file)
    in_bundle = {version_free(match_key(f)) for f in bundle_files}
    libraries = set(bundle_files) | {
        r for r in references
        if not (r.startswith('@') and version_free(match_key(r)) in in_bundle)}
    bundled = collections.defaultdict(set)
    unmatched, ambiguous = [], {}
    for lib in sorted(libraries):
        found = resolve(index, lib)
        if not found:
            if not lib.startswith('@'):
                unmatched.append(lib)
            continue
        if len(found) > 1:
            ambiguous[lib] = sorted(found)
        owners = set(found)
        # the target of a symbolic link (e.g. a meta-port's links to its versioned port's files)
        for f in {realpath(f) for files in found.values() for f in files}:
            owners.update(index.get(f, {}))
        for p in owners:
            bundled[p].add(os.path.basename(lib))
    for p, names in bundled.items():
        used[p].append('bundled: ' + first_of(sorted(names)))

    not_found = sorted(p for p in set(input_ports) | set(tool_ports)
                       if p not in ports)
    not_found += sorted(f for f in tool_files if not index.get(f))
    for p, where in sorted(input_ports.items()):
        if p in ports:
            used[p].append('build input: ' + where)
    for p, where in sorted(tool_ports.items()):
        if p in ports:
            used[p].append('tool: ' + where)
    run_edges = {p: dict.fromkeys(deps, 'lib/run')
                 for p, deps in registry.deps.items()}
    for p, chain in sorted(chains(ports, tool_ports, run_edges).items()):
        if len(chain) > 1:
            used[p].append('needed by tool ' + format_chain(chain, run_edges))

    if links is not None:
        for tool, where in sorted(tool_files.items()):
            name = os.path.basename(tool)
            for p in index.get(tool, {}):
                used[p].append('tool %s: %s' % (name, where))
            todo, seen = [tool], {tool}
            while todo:
                for lib in links(todo.pop()):
                    lib = realpath(lib)
                    if lib in seen:
                        continue
                    seen.add(lib)
                    todo.append(lib)
                    for p in index.get(lib, {}):
                        if 'linked by tool ' + name not in used[p]:
                            used[p].append('linked by tool ' + name)

    edges = collections.defaultdict(dict)
    for p, deps in (build_edges or {}).items():
        for d in deps:
            edges[p][d] = 'build'
    for p, deps in run_edges.items():
        edges[p].update(deps)
    found_chains = chains(ports, registry.requested, edges)
    unused = {p: found_chains.get(p) for p in ports if p not in used}
    return Result(dict(used), unused, unmatched, ambiguous, dict(edges),
                  not_found)


def _by_name(p):
    return (p.lower(), p)


def report(name, registry, result, sizes, build_source=None):
    """Returns the Markdown report of the result of analyze.

    Args:
      name: the DMG's name, for the title.
      registry: the Registry given to analyze.
      result: the Result of analyze.
      sizes: {port: the size of its files}.
      build_source: one sentence on where the build dependencies came
        from, or None if there are none.
    """
    used, unused, unmatched, ambiguous, edges, not_found = result
    out = ['# macOS SDK ports used by %s' % name, '',
           '%d active ports in the SDK: %d used, %d unused (%s).' % (
               len(registry.ports()), len(used), len(unused),
               human(sum(sizes[p] for p in unused))), '',
           build_source or 'Build dependencies: none (no `port` command):'
           ' the chains follow only library and run dependencies.']
    if not_found:
        out += ['', '**Configured tools or build inputs that the SDK does'
                ' not have** (update TOOL_PORTS, TOOL_FILES or'
                ' BUILD_INPUT_PORTS in sdk_usage_macos.py): %s.'
                % ', '.join('`%s`' % e for e in not_found)]

    # the unused ports, grouped by the requested port that pulls them in
    groups = collections.defaultdict(list)
    for p, chain in unused.items():
        groups[chain[0] if chain else None].append(p)
    out += ['', '## Unused ports by the requested port that pulls them in',
            '', 'The %d biggest groups (the requested port itself included'
            ' when it is unused).' % _ROLL_UP, '',
            '| Requested port | Unused ports | Size |', '|---|---:|---:|']
    groups = sorted(groups.items(),
                    key=lambda g: (-sum(sizes[p] for p in g[1]),
                                   _by_name(g[0] or '')))
    for root, members in groups[:_ROLL_UP]:
        out.append('| %s | %d | %s |' % (
            root or '(none: no requested port depends on them)',
            len(members), human(sum(sizes[p] for p in members))))
    rest = [p for _, members in groups[_ROLL_UP:] for p in members]
    if rest:
        out.append('| %d others | %d | %s |' % (
            len(groups) - _ROLL_UP, len(rest),
            human(sum(sizes[p] for p in rest))))

    out += ['', '## Unused ports', '',
            'Biggest first (file sizes). The chain is the shortest one from a'
            ' requested port (`->`: a library or run dependency, `--build-->`:'
            ' a build dependency). A used port that depends on an unused one'
            ' keeps it, unless that port changes (a variant); "(build)": a'
            ' build dependency, which an SDK update needs to rebuild that'
            ' port.', '',
            '| Port | Size | Pulled in by | Used ports that depend on it |',
            '|---|---:|---|---|']
    dependents = collections.defaultdict(set)
    for p, deps in edges.items():
        if p in used:
            for d, kind in deps.items():
                dependents[d].add(p + (' (build)' if kind == 'build' else ''))
    for p in sorted(unused, key=lambda p: (-sizes[p],) + _by_name(p)):
        chain = unused[p]
        if chain is None:
            why = 'no requested port depends on it'
        elif len(chain) == 1:
            why = 'requested'
        else:
            why = format_chain(chain, edges)
        out.append('| %s %s | %s | %s | %s |' % (
            p, registry.version[p], human(sizes[p]), why,
            first_of(sorted(dependents[p], key=_by_name))))
    out += ['', '## Used ports', '', '| Port | Size | Why |', '|---|---:|---|']
    for p in sorted(used, key=_by_name):
        out.append('| %s %s | %s | %s |' % (
            p, registry.version[p], human(sizes[p]), '; '.join(used[p])))
    if ambiguous:
        out += ['', '## Libraries of several ports', '',
                'All of them count as used.', '']
        out += ['- `%s`: %s' % (lib, ', '.join(ps))
                for lib, ps in sorted(ambiguous.items())]
    out += ['', '## Mach-O files of the DMG that no port provides', '',
            'Natron and its plug-ins, and anything else not from a port.', '',
            '<details><summary>%d files</summary>' % len(unmatched), '']
    out += ['- `%s`' % f for f in unmatched]
    out += ['', '</details>']
    if registry.inactive:
        out += ['', 'Inactive ports (no active version): %s.'
                % ', '.join(registry.inactive)]
    if registry.older:
        out += ['', '%d older versions of active ports are still in the'
                ' registry (stale rows, not counted): %s.'
                % (len(registry.older), first_of(registry.older))]
    return '\n'.join(out) + '\n'


def build_source_line(port_cmd, ports, deps, missing, error):
    """Returns the report's sentence on where the build dependencies came
    from (the arguments and results of build_deps)."""
    text = ('Build dependencies: `%s info`, for %d of the %d active ports'
            % (port_cmd, len(set(deps) & set(ports)), len(ports)))
    if missing:
        text += ('; its ports tree lacks %d of them, which have none here:'
                 ' %s' % (len(missing), ', '.join(missing)))
    if error:
        text += ('; it failed (%s), so the ports after the failure have none'
                 ' here' % error)
    return text + '.'


def otool_references(files):
    """Returns the libraries that files load (otool -L), but the system's."""
    refs = set()
    for i in range(0, len(files), _OTOOL_BATCH):
        out = subprocess.run(['otool', '-L'] + files[i:i + _OTOOL_BATCH],
                             capture_output=True, text=True,
                             check=True).stdout
        for line in out.splitlines():
            if line.startswith('\t'):
                lib = line.split(' (compatibility', 1)[0].strip()
                if not lib.startswith(('/usr/lib/', '/System/')):
                    refs.add(lib)
    return refs


def bundle_macho_files(root):
    """Returns the Mach-O files under root (no symbolic links)."""
    found = []
    for dirpath, _, names in os.walk(root):
        for name in names:
            path = os.path.join(dirpath, name)
            if not os.path.islink(path) and is_macho(path):
                found.append(path)
    return sorted(found)


def parse_port_info(text):
    """Returns {port: set of dependencies} from `port info --line` output.

    Each line is a port's name, then one tab-separated field per option,
    each a comma-separated list of names (empty when the port has none).
    """
    deps = {}
    for line in text.splitlines():
        name, _, rest = line.partition('\t')
        if name:
            deps[name] = {w.strip() for w in rest.replace('\t', ',').split(',')
                          if w.strip()}
    return deps


_PORT_NOT_FOUND = re.compile(r'Error: Port (\S+) not found')


def build_deps(port_cmd, ports, run=subprocess.run):
    """Returns the build dependencies of ports, from the port index.

    `port info` stops at the first port that its ports tree doesn't have:
    that port is dropped and the command runs again on the ports it didn't
    print.

    Returns:
      (deps, missing, error): deps maps a port to the set of its fetch,
      extract, patch and build dependencies; missing lists the ports that
      the ports tree doesn't have; error is the last lines of an error that
      names no port (the ports left out of deps then have no build
      dependencies in the report), or None.
    """
    deps, missing, error = {}, [], None
    todo = list(ports)
    while todo:
        res = run(
            [port_cmd, '-q', 'info', '--line', '--name', '--depends_fetch',
             '--depends_extract', '--depends_patch', '--depends_build']
            + todo, capture_output=True, text=True, check=False)
        deps.update(parse_port_info(res.stdout))
        if res.returncode == 0:
            break
        found = _PORT_NOT_FOUND.search(res.stderr)
        if not found or found.group(1) not in todo:
            error = ' '.join(res.stderr.strip().splitlines()[-3:]) or (
                'exit status %d' % res.returncode)
            break
        missing.append(found.group(1))
        todo = [p for p in todo if p not in deps and p not in missing]
    return deps, sorted(missing), error


class SdkFiles:
    """The SDK's files, by their registered paths, where the SDK is now."""

    def __init__(self, prefix):
        self.prefix = prefix

    def on_disk(self, path):
        """Returns where the file registered at path is now."""
        if path.startswith(REGISTERED_PREFIX + '/'):
            return self.prefix + path[len(REGISTERED_PREFIX):]
        return path

    def realpath(self, path):
        """Follows the symbolic links (to registered paths) at path."""
        for _ in range(40):
            on_disk = self.on_disk(path)
            if on_disk == path or not os.path.islink(on_disk):
                break
            path = os.path.normpath(os.path.join(os.path.dirname(path),
                                                 os.readlink(on_disk)))
        return path

    def links(self, path):
        """Returns the libraries that the Mach-O file at path links."""
        on_disk = self.on_disk(path)
        if not is_macho(on_disk):
            return []
        refs = sorted(otool_references([on_disk]) - {path})
        lines = subprocess.run(['otool', '-l', on_disk], capture_output=True,
                               text=True, check=True).stdout.splitlines()
        rpaths = [lines[i + 2].split()[1] for i, line in enumerate(lines)
                  if line.strip() == 'cmd LC_RPATH' and i + 2 < len(lines)]
        here = os.path.dirname(path)
        found = []
        for ref in refs:
            if ref.startswith('@rpath/'):
                cands = [os.path.join(r, ref[len('@rpath/'):]) for r in rpaths]
            else:
                cands = [ref]
            for c in cands:
                c = os.path.normpath(c.replace('@loader_path', here)
                                     .replace('@executable_path', here))
                if os.path.exists(self.on_disk(c)):
                    found.append(c)
                    break
        return found

    def size(self, files):
        """Returns the total size of the registered files that exist."""
        total = 0
        for path in files:
            try:
                total += os.lstat(self.on_disk(path)).st_size
            except OSError:
                pass
        return total


def detach(mount):
    """Detaches the DMG mounted at mount, by force if it stays busy."""
    for attempt in range(5):
        if subprocess.run(['hdiutil', 'detach', '-quiet', mount],
                          check=False).returncode == 0:
            break
        time.sleep(attempt + 1)
    else:
        subprocess.run(['hdiutil', 'detach', '-quiet', '-force', mount],
                       check=False)
    try:
        os.rmdir(mount)
    except OSError:
        pass


def main(argv=None):
    """Writes the report on the DMG of the command line; returns 0."""
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('dmg', nargs='?',
                        help='the DMG, or a directory with the app')
    parser.add_argument('--prefix', default=REGISTERED_PREFIX,
                        help='where the SDK is (default %(default)s)')
    parser.add_argument('--port',
                        help='the port command, for the build dependencies'
                        ' (optional)')
    parser.add_argument('--output',
                        help='the report file (default: standard output)')
    parser.add_argument('--owners', metavar='FILE',
                        help='print the owners of the files that FILE lists'
                        ' instead of the report')
    args = parser.parse_args(argv)
    if (args.dmg is None) == (args.owners is None):
        parser.error('give a DMG or --owners FILE')
    registry = Registry(os.path.join(args.prefix,
                                     'var/macports/registry/registry.db'))
    if args.owners:
        with open(args.owners, encoding='utf-8') as f:
            bundled = [line.rstrip('\n') for line in f if line.strip()]
        text = ''.join('%s\t%s\n' % pair
                       for pair in owners(registry, bundled))
        if args.output:
            with open(args.output, 'w', encoding='utf-8') as f:
                f.write(text)
        else:
            sys.stdout.write(text)
        return 0
    mount = None
    root = args.dmg
    try:
        if os.path.isfile(args.dmg):
            mount = tempfile.mkdtemp(prefix='sdk-usage-dmg.')
            subprocess.run(['hdiutil', 'attach', '-quiet', '-readonly',
                            '-nobrowse', '-noautoopen', '-mountpoint', mount,
                            args.dmg], check=True)
            root = mount
        files = bundle_macho_files(root)
        references = otool_references(files)
        bundle_files = [os.path.relpath(f, root) for f in files]
    finally:
        if mount:
            detach(mount)
    build_edges = build_source = None
    if args.port:
        build_edges, missing, error = build_deps(args.port, registry.ports())
        build_source = build_source_line(args.port, registry.ports(),
                                         build_edges, missing, error)
    sdk = SdkFiles(args.prefix)
    result = analyze(registry, bundle_files, references, links=sdk.links,
                     realpath=sdk.realpath, build_edges=build_edges)
    sizes = {p: sdk.size(registry.files[p]) for p in registry.ports()}
    text = report(os.path.basename(args.dmg.rstrip('/')), registry, result,
                  sizes, build_source)
    if args.output:
        with open(args.output, 'w', encoding='utf-8') as f:
            f.write(text)
    else:
        sys.stdout.write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main())
