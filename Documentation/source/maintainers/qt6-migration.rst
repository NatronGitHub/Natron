.. _maint-qt6:

Qt 6 Migration Plan
===================

Natron is released with **Qt 5** (it was migrated from Qt 4 earlier). Since
PRs #1186, #1187 and #1188 (November 2026), RB-2.6 also compiles with **Qt 6**,
Qt 5 unchanged. Finishing **Qt 6** support, while keeping Qt 5 working, is the
goal (issue `#1011 <https://github.com/NatronGitHub/Natron/issues/1011>`_ "QT6
Support?" was closed once RB-2.6 built with Qt 6, and the Qt5 tracker
`#827 <https://github.com/NatronGitHub/Natron/issues/827>`_ once 2.6 shipped
Qt 5 pre-releases).
This chapter is the concrete migration plan, based on an audit of the current
source tree.

Which branch a Qt 6 change goes to is decided by its effect on Qt 5. RB-2.6
gets Qt 6 support only if Qt 5 keeps working exactly as before. RB-2.7 gets
the changes that need to break Qt 5, while keeping as much Qt 5 support as
possible as long as RB-2.6 is maintained. RB-2.8 drops Qt 5. See
:ref:`the branch rules in Contributing <maint-qt-branches>` for details.

.. note::

   Migration status and the occurrence counts below reflect an audit of the
   ``RB-2.6`` branch in mid-2026, updated after PRs #1186–#1188. They will change as the port progresses and as
   code is edited — treat the specific numbers as indicative and re-audit (a
   quick ``grep``) before relying on them. Move items to "done" as they land.

Groundwork already in place
---------------------------

The port is further along than it looks; the two hardest pieces are already
done:

- **The OpenGL viewer already uses** ``QOpenGLWidget``. ``ViewerGL``,
  ``Histogram``, ``CurveWidget``, ``DopeSheetView``, ``TimeLineGui`` and
  ``CustomParamInteract`` all derive from ``QOpenGLWidget``, not the Qt6-removed
  ``QGLWidget``. This is normally the single biggest Qt6 blocker for a GL-heavy
  app, and it is already handled.
- **The CMake build already has a Qt6 switch.** ``CMakeLists.txt`` exposes
  ``option(NATRON_QT6 "use Qt6" OFF)``. With it ``ON``, the build requires
  Qt 6.3 + ``OpenGLWidgets``, Shiboken6 and PySide6; with it ``OFF`` it uses
  Qt 5.15 + Shiboken2 + PySide2. So a dual-toolkit build is already modeled.
- **Binding scaffolding for PySide6 exists** (``PySide6_*_Python.h`` alongside
  ``PySide2_*_Python.h``).
- ``QtCompat.h`` **already carries** ``QT_VERSION_CHECK(6,0,0)`` **shims** and
  ``QT_NO_CAST_FROM_ASCII`` is already defined project-wide, so implicit
  ``const char*`` → ``QString`` conversions (a common Qt6 trap) are already
  disallowed.

The strategy: build both from one source
----------------------------------------

Keep a single code base that compiles under Qt 5 and Qt 6, guarded where
necessary by ``#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)``. Prefer, in order:

1. **APIs that exist unchanged in both** (most code needs no change).
2. **A shim in** ``Global/QtCompat.h`` when the two versions need different
   spellings — extend the existing pattern there rather than scattering version
   ``#if`` blocks through business logic.
3. **A localized** ``#if QT_VERSION`` **block** only when a shim is impractical.

The Qt 6 build is the CMake one (``-DNATRON_QT6=ON``); Natron has no qmake
build (`#1181 <https://github.com/NatronGitHub/Natron/issues/1181>`_).

Concrete work items (audited)
-----------------------------

The following are the Qt6-incompatible usages found in the tree, and what was
done about them. Counts are occurrences; see the named files.

Done: removed Qt APIs that have a Qt 5.15 equivalent (PR #1084)
    These were replaced **unconditionally**, so the Qt 5 build uses the same
    code:

    - ``QRegExp`` → ``QRegularExpression`` (about 33 uses in 16 files). No
      ``QRegExp`` is left. The semantic differences that matter are listed in
      the note below.
    - ``QDesktopWidget`` / ``QApplication::desktop()`` → ``QScreen``. The only
      live use was the logical DPI in ``GuiApplicationManager10.cpp``, which
      now reads ``QGuiApplication::primaryScreen()`` (falling back to 72 dpi
      when there is no screen, as ``QDesktopWidget`` did). The remaining
      mentions are in comments.
    - ``QLayout::setMargin(0)`` → ``setContentsMargins(0, 0, 0, 0)``.
    - ``QVariant::type()`` / ``QVariant::Url`` → ``userType()`` /
      ``QMetaType::QUrl``, and ``QFontMetrics::width()`` →
      ``horizontalAdvance()`` (Qt 5.11+).

Done: Engine, Gui and the Python bindings compile with Qt 6 (PRs #1186–#1188)
    The Qt 6 port of PR #1088, split in three parts. Qt 5 builds and behaves as
    before.

    - Engine (#1186): ``QtCompat::MutexLock`` in ``Global/QtCompat.h`` holds a
      ``QMutex`` or a ``QRecursiveMutex`` (Qt 6 no longer derives one from the
      other, and made ``QMutexLocker`` a template); like ``QMutexLocker``, a
      null mutex locks nothing. ``QtConcurrent::run`` on member functions goes
      through lambdas, ``Variant`` has its own ``QDebug`` operator, Qt is
      included before X11 in ``OSGLContext_x11.cpp`` (removed by #1984), and libmv's unused
      ``V0``/``V1``/``V2`` macros are gone.
    - ``QtCompat::QEnterEvent`` is the argument type of
      ``QWidget::enterEvent()`` overrides: ``QEnterEvent`` on Qt 6, ``QEvent``
      on Qt 5. #1186 forward-declares ``QEnterEvent`` in ``Global/QtCompat.h``,
      so that the Qt 6 typedef also compiles in Engine, which doesn't link
      QtGui.
    - Gui (#1187): ``QKeyCombination``, ``QPointingDevice``, ``initFrom()`` and
      ``initViewItemOption()``, explicit ``QFileInfo`` construction,
      ``qsizetype``, and a typedef for the ``nativeEvent`` result (``long*`` on
      Qt 5, ``qintptr*`` on Qt 6), without which the Windows DDE handler would
      silently stop overriding Qt's.
    - Bindings and build (#1188): with ``NATRON_QT6=ON``, CMake generates
      and builds the Shiboken6/PySide6 bindings. ``typesystem_engine.xml`` declares
      ``PyList`` (PySide6 doesn't; the Qt 5 output is byte-identical), and
      CMake removes ``Py_LIMITED_API`` from the shiboken6 target, because
      Natron's embedded modules use the full CPython API.

    The Qt 6 build was checked in PR #1088 on Windows (MSYS2, Qt 6.11, PySide6,
    Python 3.14): same plug-ins loaded, same unit-test results and a
    byte-identical render as the Qt 5 build. It was also compiled on Linux.
    The GUI was only launched, used to connect nodes and render.

To do: enum / ``QFlags`` scoping and the Python bindings
    Qt 6 (and PySide6) are stricter about scoped enums and ``QFlags``: flags
    passed as raw ``int`` may no longer convert implicitly. (Issue
    `#854 <https://github.com/NatronGitHub/Natron/issues/854>`_, "Qt.Alignment
    Flags Unrecognized (As Int)", was the PySide 1 / Qt 4 form of this in
    Natron 2.5, and is closed: with PySide2 5.15 these flags convert.) Audit
    ``QtEnumConvert`` and any place that stores Qt flags as ``int`` (e.g. through ``QVariant``), and make sure
    the ``typesystem_*.xml`` files expose the flag types correctly to
    Shiboken6/PySide6. Regenerate the bindings with the Qt6 toolchain.

To do: validate the PySide6 bindings at run time
    CMake generates them (see above), but they have only been exercised by the
    unit tests and a render. Validate them against the tutorials and PyPlugs,
    and check the ``devel/PythonReference`` docs against them. This is where
    most *run-time* (as opposed to compile-time) surprises will appear.
    ``AppManager.cpp`` sets ``QT_API`` for QtPy to ``pyside6`` in Qt 6 builds
    (``pyside2`` in Qt 5 builds,
    `#1262 <https://github.com/NatronGitHub/Natron/issues/1262>`_): the QtPy
    bundled with a Qt 6 build must support PySide6.

Done: C++20 with Qt 6 (PRs #1469 and #1148)
    The RB-2.6 policy is C++17 with Qt 5 and C++20 with Qt 6. ``CMakeLists.txt``
    picks ``CMAKE_CXX_STANDARD`` from ``NATRON_QT6`` and passes the same
    standard to shiboken (``NATRON_SHIBOKEN_STD``; PR
    `#1469 <https://github.com/NatronGitHub/Natron/pull/1469>`_), and the packaging scripts from
    ``QT_VERSION_MAJOR`` (PR
    `#1148 <https://github.com/NatronGitHub/Natron/pull/1148>`_).

Done: module/include changes
    ``QOpenGLWidget`` lives in the ``OpenGLWidgets`` module in Qt 6: CMake
    appends it (App, Gui and Tests).

Lower-risk, non-blocking cleanups
    ``foreach`` / ``Q_FOREACH`` (~70 uses) still compile under Qt 6 but are
    deprecated; migrate to range-based ``for`` opportunistically. ``QStyle``
    state flags (11) and ``Qt::SkipEmptyParts`` (already using the scoped form)
    are fine.

Verified replacement snippets
-----------------------------

The replacements below were **compiled against both Qt 5.15 and Qt 6** (Qt
5.15.19 and Qt 6.11.1 on macOS, ``clang++ -std=c++17 -fsyntax-only``, exit code
0 on both). They use only APIs present in both versions, so they can be applied
**unconditionally** — no ``#if QT_VERSION`` guard is needed, and the Qt 5 build
keeps working. The ``QtCompat::wildcardToRegularExpression()`` snippet was
checked against Qt 5.15.19's ``QRegExp::Wildcard`` on a set of patterns and
strings; it only uses ``QRegularExpression`` APIs that exist since Qt 5.12.

``QApplication::desktop()->screenGeometry()`` → primary ``QScreen``::

    // before (Qt 5, removed in Qt 6):
    QDesktopWidget* d = app->desktop();
    QRect g = d->screenGeometry();
    // after (Qt 5.15 and Qt 6):
    QRect g = QGuiApplication::primaryScreen()->geometry();

``desktop()->availableGeometry()`` for a widget's screen → ``QWidget::screen()``::

    // after: use the screen the widget is actually on (Qt 5.14+ and Qt 6)
    QScreen* s = widget->screen();
    QRect g = s ? s->availableGeometry()
                : QGuiApplication::primaryScreen()->availableGeometry();

``QRegExp`` exact match (e.g. the frame-range check in ``CLArgs.cpp``)::

    // before:  QRegExp re("[0-9\\-,]*"); bool ok = re.exactMatch(s);
    // after:   anchor the pattern (exactMatch has no direct equivalent)
    QRegularExpression re(QString::fromUtf8("\\A[0-9\\-,]*\\z"));
    bool ok = re.match(s).hasMatch();

``QRegExp`` capture (e.g. the backup-suffix regex in ``Project.cpp``)::

    // before:  QRegExp rx("\\.~(\\d+)~$"); rx.lastIndexIn(s); QString n = rx.cap(1);
    // after (\z: PCRE's $ also matches before a final newline):
    QRegularExpression rx(QString::fromUtf8("\\.~(\\d+)~\\z"));
    QRegularExpressionMatch m = rx.match(s);
    QString n = m.hasMatch() ? m.captured(1) : QString();

``QRegExp`` wildcard (``QRegExp::Wildcard`` in the Find Node and Render Stats
filters)::

    // before:  QRegExp expr(pattern, Qt::CaseInsensitive, QRegExp::Wildcard);
    //          bool matched = expr.exactMatch(text);
    // after (anchored, '*' and '?' also match '/'):
    QRegularExpression expr(QtCompat::wildcardToRegularExpression(pattern),
                            QRegularExpression::CaseInsensitiveOption);
    bool matched = expr.match(text).hasMatch();

Do **not** use ``QRegularExpression::wildcardToRegularExpression()`` for these:
it is path-aware (``*`` and ``?`` do not match ``/``, so ``*Grade*`` would not
match ``Color/Grade``), and it reads ``[!a]`` as a negated set, even with Qt
6.6's ``NonPathWildcardConversion``. It is fine for file names, as in
``FileSystemModel.cpp``. Where the wildcard was only built as ``*c*h*a*r*`` from
typed text (Tab menu, Preferences plug-in filter), join
``QRegularExpression::escape()`` of each character with ``.*`` instead.

``QLayout::setMargin(0)`` (in ``MessageBox.cpp``) → ``setContentsMargins``::

    layout->setContentsMargins(0, 0, 0, 0);

.. note::

   ``QRegExp`` offered two matching modes: ``indexIn()`` found the pattern
   *anywhere* in the string, while ``exactMatch()`` required the *whole* string
   to match. ``QRegularExpression::match()`` is find-anywhere and has no
   ``exactMatch`` equivalent. So where the old code used ``indexIn``, the direct
   ``match()`` is correct; where it used ``exactMatch``, anchor the pattern with
   ``\A…\z`` (or ``QRegularExpression::anchoredPattern()``).

   Other differences to keep in mind: ``\w``, ``\b`` and ``\d`` are
   ASCII-only unless ``QRegularExpression::UseUnicodePropertiesOption`` is set
   (QRegExp was Unicode-aware); ``$`` also matches before a final newline (use
   ``\z``); and ``.`` does not match newlines unless
   ``QRegularExpression::DotMatchesEverythingOption`` is set.

Suggested sequence
------------------

1. **Land the unconditional API modernizations first** (``QRegExp`` →
   ``QRegularExpression``, ``QDesktopWidget`` → ``QScreen``, ``setMargin``,
   ``QVariant::Type``). Done in PR #1084. These improve the Qt 5 build too and
   shrink the eventual Qt6 diff.
2. *(Dropped: bringing the qmake build to Qt 6 parity. The qmake build was
   removed, and CMake's* ``NATRON_QT6`` *is the Qt 6 build.)*
3. **Get a clean Qt 6 compile** with ``-DNATRON_QT6=ON``, fixing residual
   compile errors with ``QtCompat.h`` shims or narrow ``#if QT_VERSION`` guards.
   Done in PRs #1186–#1188.
4. **Generate the PySide6 bindings** (done with CMake in PR #1188), **then
   validate them** with the tutorials and PyPlugs, and resolve the enum/flag
   issues at run time. To do.
5. **Validate the GUI end-to-end** on each OS: file dialog, node graph, viewer,
   properties panels, curve editor/dope sheet, roto/tracker overlays, tablet
   input, multiple monitors, and the Python console/panels. Mirror the
   checklist the Qt5 tracker (#827) used. To do: so far the Qt 6 GUI has only
   been launched and used to connect nodes and render.
6. **Build Qt 6 in CI.** Linux: done on RB-2.7, whose Linux job builds Qt 6
   and PySide6; its log is checked after each forward merge of RB-2.6, and the
   fixes go to RB-2.6, which has no Qt 6 job. To do: Windows and macOS on
   RB-2.7, weekly or on demand (on Windows, with the ``natron-build-deps-qt6``
   meta-package of ``tools/MINGW-packages``).
7. **Switch Qt 6 builds to C++20.** Done in PRs #1469 and #1148.

Qt 6 work that keeps Qt 5 unchanged goes to RB-2.6, and reaches RB-2.7 by the
forward merge. Work that would change or break Qt 5 goes to RB-2.7 only.

Keeping Qt 5 working
--------------------

This applies to RB-2.6 and RB-2.7; Qt 5 is dropped only on RB-2.8.
Qt 5.15 is the floor. Every change above either uses an API present in both
5.15 and 6.x (so no guard is needed) or is guarded by ``QT_VERSION``. Do not
drop the Qt 5 path until the Qt 6 build has shipped and been validated on all
three platforms — the same discipline that governed the Qt4→Qt5 migration.
