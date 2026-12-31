.. _maint-qt6:

Qt 6 Migration Plan
===================

Natron is released with **Qt 5** (it was migrated from Qt 4 earlier). Since
November 2026, RB-2.6 also compiles with **Qt 6**, Qt 5 unchanged. Finishing
**Qt 6** support, while keeping Qt 5 working, is the goal.
This chapter is the concrete migration plan, based on an audit of the current
source tree.

Which branch a Qt 6 change goes to is decided by its effect on Qt 5: RB-2.6
gets Qt 6 support only if Qt 5 keeps working exactly as before, and the
changes that need to break Qt 5 go to RB-2.7. The rules are in the
guidelines' :ref:`maint-guidelines-branches`.

.. note::

   Migration status and the occurrence counts below are those of the
   ``RB-2.6`` branch in December 2026 (counted with ``git grep``). A pull
   request that changes them updates them.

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

The Qt 6 build is the CMake one (``-DNATRON_QT6=ON``).

Concrete work items (audited)
-----------------------------

The following are the Qt6-incompatible usages found in the tree, and what was
done about them. Counts are occurrences; see the named files.

Done: removed Qt APIs that have a Qt 5.15 equivalent
    These were replaced **unconditionally**, so the Qt 5 build uses the same
    code:

    - ``QRegExp`` → ``QRegularExpression``. No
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

Done: Engine, Gui and the Python bindings compile with Qt 6
    The Qt 6 port, in three parts. Qt 5 builds and behaves as before.

    - Engine: Natron's ``QMutexLocker`` (``Global/QtLocks.h``) is a plain
      class that holds a ``QMutex`` or a ``QRecursiveMutex`` with Qt 5 and
      Qt 6 alike (Qt 6 no longer derives one from the other, and made its
      ``QMutexLocker`` a template); as with Qt's, a null mutex locks nothing.
      ``QtConcurrent::run`` on member functions goes through lambdas,
      ``Variant`` has its own ``QDebug`` operator, Qt is included before X11
      in ``OSGLContext_x11.cpp`` (since removed), and libmv's unused
      ``V0``/``V1``/``V2`` macros are gone.
    - ``QtCompat::QEnterEvent`` is the argument type of
      ``QWidget::enterEvent()`` overrides: ``QEnterEvent`` on Qt 6, ``QEvent``
      on Qt 5. ``Global/QtCompat.h`` forward-declares ``QEnterEvent``,
      so that the Qt 6 typedef also compiles in Engine, which doesn't link
      QtGui.
    - Gui: ``QKeyCombination``, ``QPointingDevice``, ``initFrom()`` and
      ``initViewItemOption()``, explicit ``QFileInfo`` construction,
      ``qsizetype``, and a typedef for the ``nativeEvent`` result (``long*`` on
      Qt 5, ``qintptr*`` on Qt 6), without which the Windows DDE handler would
      silently stop overriding Qt's.
    - Bindings and build: with ``NATRON_QT6=ON``, CMake generates
      and builds the Shiboken6/PySide6 bindings. ``typesystem_engine.xml`` declares
      ``PyList`` (PySide6 doesn't; the Qt 5 output is byte-identical), and
      CMake removes ``Py_LIMITED_API`` from the shiboken6 target, because
      Natron's embedded modules use the full CPython API.

    The Qt 6 build was checked on Windows (MSYS2, Qt 6.11, PySide6,
    Python 3.14): same plug-ins loaded, same unit-test results and a
    byte-identical render as the Qt 5 build. It was also compiled on Linux.
    The GUI was only launched, used to connect nodes and render.

Enum / ``QFlags`` scoping and the Python bindings
    Qt 6 (and PySide6) are stricter about scoped enums and ``QFlags``: flags
    passed as raw ``int`` may no longer convert implicitly. (Natron 2.5, with
    PySide 1 and Qt 4, did not recognize ``Qt.Alignment`` flags passed as
    ``int``; with PySide2 5.15 these flags convert.) The code where this
    matters is ``QtEnumConvert``, every place that stores Qt flags as ``int``
    (for example through ``QVariant``), and the flag types that the
    ``typesystem_*.xml`` files expose to Shiboken6/PySide6. These have not
    been checked against Qt 6 and PySide6 yet.

The PySide6 bindings at run time
    CMake generates them (see above). So far they have run the unit tests and
    a render only, not the tutorials or the PyPlugs, and the
    ``devel/PythonReference`` docs have not been checked against them.
    Most *run-time* (as opposed to compile-time) differences between
    PySide2 and PySide6 show up there.
    ``AppManager.cpp`` sets ``QT_API`` for QtPy to ``pyside6`` in Qt 6 builds
    (``pyside2`` in Qt 5 builds), so the QtPy bundled with a Qt 6 build must
    support PySide6.

Done: C++20 with Qt 6
    The RB-2.6 policy is C++17 with Qt 5 and C++20 with Qt 6. ``CMakeLists.txt``
    picks ``CMAKE_CXX_STANDARD`` from ``NATRON_QT6`` and passes the same
    standard to shiboken (``NATRON_SHIBOKEN_STD``), and the packaging scripts
    pick it from ``QT_VERSION_MAJOR``.

Done: module/include changes
    ``QOpenGLWidget`` lives in the ``OpenGLWidgets`` module in Qt 6: CMake
    appends it (App, Gui and Tests).

Lower-risk, non-blocking cleanups
    ``foreach`` / ``Q_FOREACH`` (~70 uses) still compile under Qt 6 but are
    deprecated; migrate to range-based ``for`` opportunistically. ``QStyle``
    state flags (12 uses) and ``Qt::SkipEmptyParts`` (already using the scoped
    form) are fine.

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

Sequence and state
------------------

The migration goes in this order. The remaining work is tracked in the RB-2.7
tracking issue.

1. **The unconditional API modernizations** (``QRegExp`` →
   ``QRegularExpression``, ``QDesktopWidget`` → ``QScreen``, ``setMargin``,
   ``QVariant::Type``): done. They improve the Qt 5 build too, and shrink the
   Qt 6 diff.
2. **A clean Qt 6 compile** with ``-DNATRON_QT6=ON``, the residual compile
   errors fixed with ``QtCompat.h`` shims or narrow ``#if QT_VERSION``
   guards: done.
3. **The PySide6 bindings:** CMake generates them. Their run-time state, and
   the enum and flag scoping that can affect them, are described above.
4. **The GUI on each OS** (file dialog, node graph, viewer, properties
   panels, curve editor and dope sheet, roto and tracker overlays, tablet
   input, multiple monitors, the Python console and panels): so far the
   Qt 6 GUI has only been launched and used to connect nodes and render.
5. **Qt 6 in CI.** On RB-2.7, the Linux job builds Qt 6 and PySide6. Its log
   is checked after each forward merge of RB-2.6, and the fixes go to RB-2.6,
   which has no Qt 6 job. Windows and macOS have no Qt 6 CI job yet; on
   Windows, the Qt 6 dependencies come from the ``natron-build-deps-qt6``
   meta-package of ``tools/MINGW-packages``.
6. **C++20 for the Qt 6 builds:** done.

Keeping Qt 5 working
--------------------

This applies to RB-2.6 and RB-2.7; Qt 5 is dropped only on RB-2.8.
Qt 5.15 is the floor. Every change above either uses an API present in both
5.15 and 6.x (so no guard is needed) or is guarded by ``QT_VERSION``. Do not
drop the Qt 5 path until the Qt 6 build has shipped and been validated on all
three platforms — the same discipline that governed the Qt4→Qt5 migration.
