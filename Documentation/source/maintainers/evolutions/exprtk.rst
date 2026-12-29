.. _maint-evol-exprtk:

ExprTk expressions next to Python expressions
=============================================

TL;DR
-----

Natron 3.0 has a second expression language, ExprTk, next to Python: short
formulas such as ``Blur1.size.x * 2`` that are compiled once and evaluated
without the Python GIL, so that render threads can evaluate them in
parallel, and that cannot run arbitrary code. The two languages can coexist,
one per dimension of a parameter and freely within a project, and the
backport to 2.6 is non-breaking for existing projects, the Python API, the
plug-ins and the users. The one cost is the one every 2.6 serialization
change has: builds of 2.6 from before the change cannot open the projects
saved after it. The port is a rewrite on the 2.6 knob code, about three
weeks of work, as its own Engine/API pull request on RB-2.6.

Summary
-------

In 2.6, an expression is a Python function. Natron wraps the text that the
user typed into a function definition, runs it once to check it, and then,
every time the value is needed and not in the cache, calls that function,
which the parameter keeps. Every evaluation takes the Python Global
Interpreter Lock (GIL), so the expressions of all render threads run one
after the other, and a long Python script on the main thread holds them all
back. The result cache that 2.6 added makes most of these evaluations rare,
but not all of them: the Curve Editor, for example, draws the curve of an
expression at frames that the cache does not keep.

Natron 3.0 added ExprTk, a C++ library that compiles a mathematical
expression into a tree once and then evaluates it in well under a
microsecond plus the cost of the parameters it reads. 3.0 resolves the names
of nodes and parameters when it compiles the expression, which gives the
dependencies exactly, and keeps one compiled copy per thread, because an
ExprTk expression object holds state and is not thread safe. The language is
recorded for each dimension and view of a parameter, and saved next to the
expression. The 3.0 code cannot be taken as it is: it is written against the
3.0 knob API, it keeps compiled copies in a map that grows with every thread
that ever evaluated the expression, its Python API cannot set an ExprTk
expression at all, its documentation names a variable that its code does
not accept, it has no tests, and the ExprTk header it bundles is a 2019 copy
that lacks the runtime checks which upstream added since, the one against
endless loops in particular.

The recommendation is to port the language and its Natron-specific symbols
to 2.6, with a bounded pool of compiled copies per expression, names
resolved once on the main thread, the current upstream ExprTk header with
its file I/O package compiled out and loops either capped or disabled, a
language field in the value serialization with a ``BOOST_CLASS_VERSION``
bump, and an optional language argument in ``Param.setExpression``. Python
stays the default language, so nothing changes for a user who does not pick
ExprTk. A handful of choices are the maintainer's; they are listed at the
end.

Introduction
------------

The document first describes how Natron 3.0 implements ExprTk expressions,
because that is the design to port and its flaws are the ones to avoid. It
then describes how 2.6 implements its Python expressions today, since the
port must fit into that code: the text, the dependencies, the threads and
the GIL, the cache, the storage in ``.ntp`` files, the Python API and the
numeric fields. With both pictures in hand, the third part answers whether
the two languages can live on one parameter and in one project, how a knob
records its language, and whether the change breaks anything. The fourth
part weighs the benefits against the costs: speed, safety, binary size and
compile time, and error reporting. The fifth part is the plan: the design,
the steps, the tests, the user documentation, the risks, the effort and the
branch. The document ends with the decisions for the maintainer.

ExprTk is independent of 3.0's render engine
(:ref:`maint-evol-render-engine`): it changes how a parameter computes its
value, not how images are rendered, so it can come to 2.6 alone.

Code references point to fixed commits: `c53d0febc0 <m-tree_>`_ for
``master``, which holds the 3.0 work, `4ff1d0c1fc <r-tree_>`_ for RB-2.6,
and `1e4a80b5ec <u-tree_>`_ for the upstream ExprTk repository.

How Natron 3.0 does it
----------------------

ExprTk came to 3.0 on a branch of its own, merged on 2017-03-27 (merge commit
`58beb21c08 <c-merge_>`_, 30 files, about 2,300 lines added). Later commits
moved the ExprTk code into its own file, made the parse per thread, and
wrapped the user's text as a sub-expression. The code that matters is in two
files of the Engine: `Engine/ExprTk.cpp <m-exprtk_>`_ (about 2,000 lines)
holds everything that touches the library, and `Engine/KnobExpression.cpp
<m-knobexpr_>`_ (about 1,500 lines) holds the parts shared with Python
expressions.

The language and its symbols
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

ExprTk itself is a general expression language over ``double``: arithmetic,
comparisons, logic, dozens of mathematical functions, strings,
``if``/``else``, ``switch``, loops, local variables (``var x := 2;``) and a
``return`` statement. Its operators follow mathematics rather than C or
Python: ``^`` is the power, ``=`` and ``==`` are both the equality test,
``:=`` is the assignment, and ``and``, ``or``, ``not`` are words. 3.0's user
documentation, `compositing-exprs.rst <m-guide_>`_, copies the operator and
function tables of the ExprTk README.

On top of that language, 3.0 declares a few variables and functions, and
resolves every other name with an *unknown symbol resolver*: an object that
the parser calls for each name it does not know, and that may add a
variable or a function for it to the symbol table (`UnknownSymbolResolver
<m-usr_>`_, `SymbolResolver <m-symres_>`_). The resolver splits the name at
the dots and walks it from the node of the parameter: a token can be a node
of the current group, ``thisNode``, ``thisGroup``, ``inputN``, the project
(``app``), a table item, a parameter, ``thisKnob``, or a dimension. The
result is one of these:

.. list-table:: The names that 3.0 resolves in an ExprTk expression
   :header-rows: 1
   :widths: 30 70

   * - Name
     - What it gives
   * - ``frame``
     - The time at which the expression is evaluated (a scalar; it may be
       fractional under motion blur).
   * - ``view``
     - The name of the view, as a string variable. The user documentation
       says it is an index for non-string parameters; the code always
       declares a string.
   * - ``Blur1.size.x``, ``size.y``, ``input0.operator``
     - The value of another parameter's dimension at ``frame``, through a
       function object that calls ``getValueAtTime``. ``x``, ``y``, ``z``,
       ``w``, ``r``, ``g``, ``b``, ``a`` and ``0`` to ``3`` all name the
       dimensions by index.
   * - ``Blur1.size.x(frame + 1)``, ``…(frame, 'Right')``
     - The same value at another frame, and optionally another view.
   * - ``Merge1.operator.option``
     - The option ID of a choice parameter, as a string.
   * - ``thisNode``, ``thisGroup``, ``thisItem``, ``app``
     - Prefixes: the node of the parameter, its group, its table item (a
       Bezier or a track), the project settings.
   * - ``thisKnob``
     - The parameter itself. The documentation calls it ``thisParam``; the
       code only accepts ``thisKnob``.
   * - ``Blur1.size.dimension``
     - The dimension being evaluated, after a parameter.
   * - ``thisNode.name``, ``thisKnob.name``
     - The script-name of a node or parameter, as a string.
   * - ``input0.rod``
     - The region of definition of a node, as a vector of four scalars;
       the node is registered as a dependency.
   * - ``Blur1.size.exists``
     - 1 if the name resolves, 0 otherwise, instead of an error.
   * - ``curve(frame, dimension, view)``
     - The animation curve of the parameter itself, ignoring its
       expression.
   * - ``random(seed, min, max)``, ``randomInt(…)``
     - Pseudo-random numbers, reproducible for a given frame.
   * - ``noise1`` to ``noise4``, ``pnoise``, ``cellnoise``,
       ``turbulence``, ``fbm``, ``smoothstep``, ``remap``, ``mix``,
       ``hash``…
     - The functions of the Python ``ExprUtils`` class, with the same
       signatures.
   * - ``str(value, format, precision)``
     - A number formatted as a string.

A few examples show the style. A regular oscillation around :math:`c` with
amplitude :math:`A` and period :math:`T` frames,

.. math::

   v(t) = c + A \sin\left(\frac{2\pi t}{T}\right),

is written ``5 + 2 * sin(2 * pi * frame / 24)``. A parameter that follows
another one with a factor is ``Transform1.translate.x * 2``, and one that
lags it by two frames is ``Transform1.translate.x(frame - 2)``. The loop of
an animation over the frames :math:`[a, b]`,

.. math::

   v(t) = \operatorname{curve}\bigl(a + ((t - a) \bmod (b - a + 1))\bigr),

is ``curve(((frame - 1) % 10) + 1)`` for :math:`a = 1, b = 10`. The same
parameter reference in a 2.6 Python expression is
``Transform1.translate.get(frame - 2).x``.

How a knob stores its language
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

3.0 keeps one expression object per dimension and per view of a knob. The
base class `KnobExpr <m-knobexprclass_>`_ holds the text typed by the user,
the text actually compiled, and an ``ExpressionLanguageEnum`` (`Enums.h
<m-enum_>`_: ``eExpressionLanguageExprTk``, ``eExpressionLanguagePython``).
``KnobExprPython`` adds the "has a ``ret`` variable" flag and the
dependencies; ``KnobExprExprTk`` adds the compiled copies, a mutex, and the
dependencies found at compile time, as maps from the symbol name to a knob
dimension or to a node whose region of definition it reads. Every call site
switches on the language: `setExpressionInternal <m-setexpr_>`_ validates
with one parser or the other, and `Knob<T>::evaluateExpression
<m-evaluate_>`_ dispatches to ``executePythonExpression`` under the GIL or
to ``executeExprTkExpression`` without it.

Parsing, caching and evaluation
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

When the user sets an ExprTk expression, `validateExprTkExpression
<m-validate_>`_ builds two symbol tables (one for the resolved names, one for
``frame``, ``view`` and the functions), wraps the text as ``return[~{ … }]``
(`addStandardFunctions <m-wrap_>`_) so that a scalar and a string can be
returned the same way, compiles it, and evaluates it once. The resolver
records the dependencies during that compile, and ``setExpressionInternal``
turns them into listeners, so that a change of ``Blur1.size`` invalidates the
expression. Python expressions find their dependencies differently, by running
a modified copy of the expression; with ExprTk the compiler gives them
directly.

Evaluation is in `executeExprTkExpression <m-execute_>`_. The source
comment states the choice: an ExprTk expression is not thread safe, so 3.0
either had to compile it once and evaluate it under a lock, or compile it
once per thread and evaluate without one, and it chose the latter. The
compiled copies are kept in a ``std::map<QThread*, ExpressionDataPtr>``
under the expression's mutex. On the first evaluation in a thread the
expression is compiled again in that thread; later evaluations in the same
thread only update ``frame``, reset the state of ``random`` and
``randomInt`` (so that a frame always gives the same numbers), point the
knob functions at the evaluation time, and refresh the regions of definition
it reads. No lock is held while the expression runs. The upstream README
agrees with the reasoning: copying an expression shares its variables and
functions, and "the prescribed method for cloning an expression is to
compile it from its string form" (`readme.txt <u-readme-copy_>`_).

The design has three weaknesses worth not porting. The map is keyed by
``QThread*`` and never pruned, so it grows by one compiled copy for each
thread that ever evaluated the expression, and keeps copies for threads that
are gone. The per-thread compile runs the resolver in the render thread,
which walks the node graph by name there. And the bundled ExprTk has no
limit on loops, so ``while (true) {}`` hangs whichever thread evaluates it.

Results are cached in the knob per dimension, view and ``(time, view)``
(`KnobGetValueImpl.h <m-cache_>`_), the same cache for both languages, which
the user can turn off per parameter. The cache does not depend on the
language.

The ``=`` in numeric fields
~~~~~~~~~~~~~~~~~~~~~~~~~~~

A numeric field accepts a formula. In 3.0, `NumericKnobValidator
<m-spin_>`_ evaluates whatever is typed as an ExprTk expression: ``2 * 3``
sets the value 6, and ``=Blur1.size.x * 2`` (with a leading ``=``) sets the
expression itself, through an undoable ``SetExpressionCommand``. Both are
always ExprTk; a Python expression can only be set from the expression
dialog, which has a language menu (`EditScriptDialog.cpp <m-dialog_>`_) and
remembers the last language chosen.

Serialization
~~~~~~~~~~~~~

3.0 saves projects in YAML. Each dimension with an expression is a small
map whose key gives the language: ``pyExpr`` for a one-line Python
expression, ``pyMultiExpr`` for one that sets ``ret``, ``exprtk`` for ExprTk
(`KnobSerialization.cpp, save <m-ser-save_>`_ and `load <m-ser-load_>`_).
The animation curve is saved as well, so that the parameter still has its
keyframes if the expression fails to load. 2.x projects, which 3.0 reads
through its compatibility code, get Python for every expression
(`SerializationCompat.h <m-ser-compat_>`_). None of this can be reused in
2.6, which keeps its Boost XML and binary formats, but the principle can:
the language is a property of each saved expression, and old files mean
Python.

The Python API
~~~~~~~~~~~~~~

There is none for ExprTk. ``AnimatedParam.setExpression(expr,
hasRetVariable, dimension, view)`` passes ``eExpressionLanguagePython``
unconditionally (`PyParameter.cpp <m-py_>`_), and ``getExpression`` does not
say which language an expression is in. A script can neither set nor detect
an ExprTk expression; it can only enable or disable the result cache of a
parameter.

The bundled exprtk.hpp and upstream
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

3.0 bundles a single header, `libs/exprtk/exprtk.hpp <m-hpp_>`_ (38,270
lines, "1999-2018" in its banner), with the README and a licence file. It
was last updated on 2019-03-01. ExprTk is developed by its author, Arash
Partow, at https://github.com/ArashPartow/exprtk, which publishes one
snapshot a year; its head is `1e4a80b5ec <u-tree_>`_ (2025-01-01), with tags
``0.0.1`` (2021-12-31) to ``0.0.3`` (2024-01-01). The current header has
46,766 lines. Comparing the two:

.. list-table:: The ExprTk of 3.0 against upstream
   :header-rows: 1
   :widths: 24 38 38

   * - Topic
     - 3.0 (2019 copy)
     - Upstream (2025-01-01)
   * - Licence
     - MIT, "the most current version of the MIT License" in the banner;
       ``tools/license/components/LICENSE-exprtk.txt`` says "Copyright 2017
       Arash Partow".
     - MIT, with a ``license.txt`` (`license.txt <u-license_>`_, "Copyright
       (c) 1999-2025 Arash Partow") and an SPDX line in the banner. MIT is
       compatible with Natron's GPL; the licence file must be updated.
   * - Resolver API
     - The extended unknown symbol resolver, ``process(name, symbol_table,
       error)``, which 3.0 uses.
     - The same interface (`exprtk.hpp <u-usr_>`_), so 3.0's resolver ports
       without change. Function objects now use ``exprtk_override`` and
       ``exprtk_final``, which expand to ``override`` and ``final`` in C++11
       and later.
   * - File I/O
     - The ``exprtk::rtl::io::file`` package exists; it is reachable only
       if the host adds it to a symbol table, which 3.0 does not.
     - Unchanged: the package is opt-in (`readme.txt, section 22
       <u-readme-rtl_>`_), and the ``exprtk_disable_rtl_io_file`` define
       removes it and its ``<fstream>`` code altogether (`exprtk.hpp
       <u-fileio_>`_). The same holds for the basic I/O (``print``) and
       vector packages.
   * - Runtime checks
     - None.
     - A loop runtime check that bounds the iterations of every loop, a
       compilation timeout check, and a vector bounds check, each
       registered on the parser (`exprtk.hpp <u-rtc_>`_, `readme.txt,
       section 24 <u-readme-rtc_>`_); parser settings also bound the
       recursion depth and the size of local vectors.
   * - Compile time and size
     - Needed ``-Wa,-mbig-obj`` on MinGW (commit `ca056e414b <c-bigobj_>`_:
       "too many sections"); `global.pri <m-pri_>`_ later commented the
       flag out, because ld then never returned, and forced ``-O3`` around
       the include with a pragma instead.
     - About 22 % more lines. Upstream gives no bigobj advice; its build
       options (`readme.txt, section 28 <u-readme-opts_>`_) can remove
       features to cut compile time and size, but
       ``exprtk_disable_enhanced_features`` costs "massive performance
       degradation", so only the I/O and vector packages are worth
       removing.

The backport should therefore vendor the current upstream header, not 3.0's
copy: the API that 3.0's code uses is unchanged, the licence is the same,
and the runtime checks close the one way an ExprTk expression can hang
Natron.

How it is tested
~~~~~~~~~~~~~~~~

It is not. The 3.0 unit tests (``Tests/`` on ``master``) contain no ExprTk
or expression-language test, and the Natron-Tests render suite has no
project that uses ExprTk. Whatever 3.0's code does was checked by hand.

How Natron 2.6 does expressions
-------------------------------

2.6 has Python expressions only. The user guide says so (`compositing-exprs
<r-guide_>`_), and the code is in ``Engine/Knob.cpp`` and
``Engine/KnobImpl.h``, described in :ref:`maint-knobs`.

The expression text
~~~~~~~~~~~~~~~~~~~

Each dimension of a knob has one `Expr <r-expr_>`_: the text typed by the
user, the text Natron runs, an error message if the expression is invalid,
the ``hasRet`` flag, and the list of dependencies, all under the knob's
``std::mutex expressionMutex``. Knobs in 2.6 are not split per view, so
there is no per-view expression.

`KnobHelper::validateExpression <r-validate_>`_ turns the text into a
function. A one-line expression becomes ``ret = <text>``; a multi-line one
must set ``ret`` itself. The body is indented, preceded by the variable
declarations of `declarePythonVariables <r-declare_>`_ (``app``,
``thisApp``, ``thisGroup``, ``thisNode``, ``thisParam``, ``random``,
``randomInt``, ``curve``, ``dimension``, and the nodes of the group that the
expression names), and defined as ``def expressionN(frame, view):``, which
returns ``ret``. Validation calls it once at the current frame and converts
the result to the knob's type, and the ``Expr`` keeps a reference to the
function, which every later evaluation calls. Where the parameter has a
Python attribute of its own, the function is also an attribute of it, for
example ``app1.Blur1.size.expression0``, where scripts may call it.

The dependencies
~~~~~~~~~~~~~~~~

Python gives no list of the parameters an expression reads, so 2.6 finds
them by running a rewritten copy of the expression
(`parseListenersFromExpression <r-listeners_>`_): every ``getValue``,
``getValueAtTime``, ``getDerivativeAtTime``, ``getIntegrateFromTimeToTime``
and ``get`` call is replaced by ``addAsDependencyOf(thisParam, …)``, which
registers the parameter as a listener, and the copy is run in a copy of
``__main__``'s globals. A parameter that the expression reaches in any other
way (``getattr``, a computed name) is not found. The listeners invalidate
the cached results and feed the render set-up, which gives the nodes an
expression depends on the render arguments of the frame being rendered.

Evaluation, threads and the GIL
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Every evaluation goes through `Knob<T>::evaluateExpression <r-evaluate_>`_,
which takes the GIL with a ``PythonGILLocker``, seeds the random generator
from the time and the dimension, and calls `executeExpression
<r-execute_>`_. That calls the function with the time and the view, as
validation does: ``frame`` is an ``int`` at a whole frame, or within 4
ulp of one (``"F" + str(frame)`` and ``list[frame]`` work), and the exact
``float`` time at a sub-frame. Its variables are its own, so that the
expression does not overwrite the user's variables in ``__main__``, and
`catchErrors <r-catch_>`_ turns a Python exception into the knob's error
message. Each evaluation therefore runs the variable declarations of the
function, and the expression, whose own parameter reads are calls through
the Shiboken bindings.

The GIL makes all of this serial. Any thread may evaluate an expression: the
main thread for the GUI, render threads when a plug-in reads a parameter,
the threads of an OpenFX plug-in's multi-thread suite. They wait for each
other, and for any Python running on the main thread. The engine releases
the GIL where it waits for renders while holding it (`AppInstance.cpp
<r-gilrelease_>`_), which avoids deadlocks but not the serialization. A
render engine that runs more of the graph in parallel, as 3.0's does
(:ref:`maint-evol-render-engine`), would make this serialization weigh
more, not less.

The cache
~~~~~~~~~

2.6 caches the results of an expression per dimension, under a key that
describes the context of the evaluation (`ExpressionResultKey
<r-key_>`_): the frame and view of the evaluation, the holder's current
frame and view, and the frame and view of the render on this thread (or the
timeline's frame and view 0 outside a render). The context is in the key
because a Python expression may call ``get()`` without a frame, which reads
the parameter at the node's current time rather than at ``frame``.
`getValueFromExpression <r-getvalue_>`_ looks up the cache, evaluates on a
miss without holding the value mutex, and stores the result only if no
dependency changed meanwhile (a generation counter, `cacheExpressionResult
<r-cacheres_>`_). Outside a render, a frame other than the timeline's is
not cached at all, so that drawing the curve of an expression in the Curve
Editor, which evaluates it at every sampled frame, does not fill the cache;
those evaluations always run Python.

Storage in .ntp files
~~~~~~~~~~~~~~~~~~~~~

Each dimension's ``ValueSerialization`` saves the static value, then the
``Expression`` text and the ``ExprHasRet`` flag (`save <r-ser-save_>`_,
`load <r-ser-load_>`_). The value saved is ``getValue()``, which evaluates
the expression at the current frame. The current
``VALUE_SERIALIZATION_VERSION`` is 7 (`KnobSerialization.h
<r-ser-version_>`_), declared with ``BOOST_CLASS_VERSION``. Expressions are
restored after all the knobs of the project exist, and an expression that
fails at load (a node created later, a PyPlug not yet loaded) is kept and
retried by ``checkInvalidExpressions``. The same serialization is used for
the text (XML) and binary project formats, for copied nodes and for node
presets. The Python project format and the PyPlug export write
``param.setExpression(expr, hasRet, dimension)`` calls instead
(`NodeGroup.cpp <r-export_>`_).

The Python API
~~~~~~~~~~~~~~

``Param.setExpression(expr, hasRetVariable, dimension=0)`` and
``getExpression(dimension)``, which returns the text and the ``hasRet``
flag (`PyParameter.h <r-py_>`_). The expression's functions ``random``,
``randomInt`` and ``curve`` are methods of the parameter, and
``ExprUtils`` (`PyExprUtils.h <r-exprutils_>`_) holds the noise and step
functions.

The numeric fields
~~~~~~~~~~~~~~~~~~

A numeric field in 2.6 works like 3.0's, in Python. `NumericKnobValidator
<r-spin_>`_ runs ``validateExpression`` on whatever is typed, so ``2 * 3``
sets 6 (by defining and calling a Python function), and a leading ``=``
sets the text as a one-line Python expression with an undoable "Set
expression" command (`SetExpressionCommand <r-undo_>`_). While a field whose
dimension has an expression has the keyboard focus, it shows the expression
rather than the value (`KnobSpinBox::focusInEvent <r-focus_>`_), with the
cursor at the end, so that the user can read and edit it; the field is
green and its slider disabled while the expression is set. What pressing
Return in such a field should commit is outside this document; whatever
the answer, the language question below applies to it in the same way,
since the field needs to know which language the edited text is in.

Can the two languages coexist?
------------------------------

They can, at every level, because the language only matters where an
expression is compiled and evaluated, and both are local to one dimension.

On one parameter
~~~~~~~~~~~~~~~~

Each dimension has at most one expression, so each dimension has one
language, and nothing stops two dimensions of a parameter from using
different ones: ``translate.x`` can be ExprTk and ``translate.y`` Python,
exactly as 3.0 allows. What they cannot share is a single text, since
``Transform1.translate.x`` means the value in ExprTk and a Python object in
Python. The "all dimensions" actions of the GUI set one language on all the
dimensions they touch.

In one project
~~~~~~~~~~~~~~

Expressions of both languages read parameters through the same
``getValueAtTime``, so an ExprTk expression can read a parameter driven by
a Python expression and the other way round. The only interaction is the
GIL: an ExprTk expression that reads a Python-driven parameter evaluates
that Python expression, under the GIL, on a cache miss. The user guide
should say that the speed of ExprTk is lost along such a chain. Recursion
is already guarded per thread for both languages: an expression that reads
its own parameter gets the value without the expression.

How a knob records its language
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

In memory, ``Expr`` gets a ``language`` member, an
``ExpressionLanguageEnum`` in ``Global/Enums.h`` with
``eExpressionLanguagePython`` first, so that a default-constructed
expression is Python. In files there are two ways to record it.

The first, which this document recommends, adds an ``ExprLang`` field after
``ExprHasRet`` in ``ValueSerialization`` and bumps
``VALUE_SERIALIZATION_VERSION`` from 7 to 8. Loading a file of version 7 or
less gives Python, so every existing project loads as before. This follows
the project guidelines, which require a ``BOOST_CLASS_VERSION`` bump for a
serialization change (:ref:`maint-guidelines`).

The second keeps the version and marks an ExprTk expression inside the
existing ``Expression`` string, with a prefix that can never be valid
Python. An older 2.6 would then load such a project, show the ExprTk
expressions as invalid Python expressions, and use the saved values; saving
it again would keep the text. It is tempting, but it puts the language
in-band, it relies on the marker never being valid Python, it hides a format
change from the version number, and its benefit is limited to pre-release
builds of 2.6 (next section). It is not recommended.

The Python project format and the PyPlug export write the language only for
an ExprTk expression, as an extra argument of ``setExpression``; a file
without ExprTk expressions is written exactly as today and still runs in
older builds.

How projects load in older versions
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

Natron 2.5 and earlier cannot open any project saved by 2.6, in any format,
since an earlier ``NodeSerialization`` change: the user guide already says
so. ExprTk changes nothing for them.

Builds of 2.6 from before the change (2.6.0-alpha1 and later snapshots)
cannot open any project saved after it, with or without ExprTk
expressions, because Boost writes the class version once per archive and the
old code finds an unexpected element after ``ExprHasRet``. This is the same
as for every serialization bump made during 2.6's development. One detail
makes it look worse than it is: the "saved with a more recent version"
message is only shown when the major, minor or revision number of the
saving version is higher (`Project.cpp <r-toorecent_>`_), and all 2.6 builds
are 2.6.0, so an older 2.6 build reports the project as unrecognized or
damaged instead. That is worth fixing on its own, for every bump, for
example by comparing the serialization versions as well.

Projects saved by an older 2.6 or by 2.5 load in the new build unchanged,
with Python expressions.

Is the backport non-breaking?
~~~~~~~~~~~~~~~~~~~~~~~~~~~~~

.. list-table:: What the backport changes for each contract
   :header-rows: 1
   :widths: 22 78

   * - Contract
     - Answer
   * - Project files, old to new
     - Non-breaking. Files of version 7 or less load with Python
       expressions, as today, in the text and binary formats; Python
       projects and PyPlugs call ``setExpression`` without a language and
       get Python.
   * - Project files, new to old
     - 2.5 is unaffected (it cannot read 2.6 projects already). Older 2.6
       builds cannot read any project saved after the bump, as after every
       2.6 serialization bump. Python projects and PyPlugs without ExprTk
       are unchanged; with ExprTk, an older build stops at the first
       ``setExpression`` that has a language argument.
   * - Python API
     - Non-breaking: ``setExpression`` gains an optional trailing argument
       that defaults to Python, and ``getExpressionLanguage`` is new.
       ``getExpression`` keeps its return value. Every existing call keeps
       its meaning.
   * - ``BOOST_CLASS_VERSION``
     - One bump of ``ValueSerialization``, from 7 to 8, with a load path
       for every older version, as the guidelines require.
   * - Plug-ins
     - Non-breaking. OpenFX plug-ins only see parameter values; the OFX ABI
       and the host's suites are untouched.
   * - Users
     - Non-breaking. Python stays the default language of the dialog and of
       the fields; ExprTk is something a user picks. The only visible
       change for someone who never picks it is a language menu in the
       expression dialog.

The backport is non-breaking, with the one caveat of the second row, which
only concerns pre-release builds of 2.6.

Benefits and costs
------------------

Since the backport breaks nothing, the question becomes whether it is worth
its cost. The benefits are speed, safety and earlier error reports; the
costs are the build and what users must learn.

Speed
~~~~~

The speed is estimated here from the code, and the plan below measures
it. A Python evaluation in 2.6 calls a function that first runs about ten
variable assignments plus one ``hasattr`` test per node the expression names, and
then runs the expression, each of whose parameter reads is a call through
Shiboken that builds a Python tuple. That is of the order of tens of
microseconds, :math:`t_\mathrm{py} \approx 20` to :math:`60\,\mu\mathrm{s}`
for a typical one-line expression. An ExprTk evaluation updates ``frame``,
walks a tree of a few nodes, and calls ``getValueAtTime`` for each
parameter it reads, which takes a mutex and interpolates a curve:
:math:`t_\mathrm{tk} \approx 0.2` to :math:`2\,\mu\mathrm{s}`. Both
estimates could be off by a factor of a few; the ratio,
one to two orders of magnitude per evaluation, is the robust part.

The GIL adds a second effect. With :math:`P` threads evaluating :math:`N`
expressions between them, the wall time is about

.. math::

   T_\mathrm{py} \approx N\,t_\mathrm{py}
   \qquad\text{and}\qquad
   T_\mathrm{tk} \approx \frac{N\,t_\mathrm{tk}}{P},

because Python expressions run one at a time whatever :math:`P` is, while
ExprTk expressions run in parallel. ExprTk also has a compile cost, but it
is paid once per pooled copy of an expression rather than on every miss.

The cache limits where this shows. During a render, a dimension's expression
is evaluated once per frame and context, and pixel processing dominates the
time of most frames. The gain is real where evaluations are many or
uncached: projects with hundreds of expressions, light comps during
playback, renders of several frames in parallel, the Curve Editor drawing an
expression's curve, and above all the GUI, whose Python (scripts,
callbacks, the expression dialog) no longer waits for render threads that
evaluate expressions.

Safety
~~~~~~

A Python expression is Python: opening a project runs every expression it
contains, and an expression can import modules, read and write files and
start processes. Even typing ``2 * 3`` in a numeric field defines and runs a
Python function. An ExprTk expression can only compute: Natron registers no
I/O package, and compiling the file I/O package out with
``exprtk_disable_rtl_io_file`` (and the basic I/O with
``exprtk_disable_rtl_io``) makes that structural. The one remaining way to
misuse it is an endless loop, closed by the upstream loop runtime check or
by disabling loops in the parser settings, and the parser's depth limits
close deep recursion. The safety is per expression, not per project: a
project can still contain Python expressions and Python callbacks, so
ExprTk does not make untrusted projects safe to open by itself. It makes it
possible to write projects, presets and PyPlugs whose expressions run no
code.

Binary size and compile time
~~~~~~~~~~~~~~~~~~~~~~~~~~~~

``exprtk.hpp`` is a 47,000-line template library, and the translation unit
that instantiates it for ``double`` is among the most expensive of the Engine
to compile, in time and memory; 3.0 needed big-object support on MinGW.
The plan keeps the cost in one file, ``Engine/ExprTk.cpp``, the only one that
includes the header, so that it is paid once per build and not on every Engine
change, and removes the I/O and vector packages. It measures the compile time
and the growth of the Engine library on the three platforms. On Windows, 2.6
builds with MSYS2 GCC (UCRT64) and with Clang (CLANGARM64), never with MSVC;
the pull request must check whether either needs ``-Wa,-mbig-obj`` and whether
the GCC link problem that 3.0 saw in 2017 still exists, in the Windows CI
jobs.

Error reporting
~~~~~~~~~~~~~~~

ExprTk reports errors at compile time, with the position, the kind and a
message for each (`parseExprtkExpression <m-parseerr_>`_), and since the
resolver resolves every name then, a misspelled node or parameter is an
error when the expression is set rather than when it is first evaluated.
A Python expression is also evaluated once when it is set, which catches
most errors, but a branch that is not taken at that frame, or a name that
only fails later, gives a traceback at render time, in the error log. At
run time, ExprTk has few errors to report: a domain error gives a NaN or an
infinity rather than an exception. The two languages fit
the same channel in 2.6, the knob's invalid-expression state and message.

What users must learn
~~~~~~~~~~~~~~~~~~~~~

The cost that is not technical is that the two languages look alike and
differ in details. The user guide must show them side by side.

.. list-table:: The same intent in the two languages
   :header-rows: 1
   :widths: 30 35 35

   * - Intent
     - ExprTk
     - Python (2.6)
   * - Another parameter
     - ``Blur1.size.x``
     - ``Blur1.size.get().x``
   * - At another frame
     - ``Blur1.size.x(frame - 2)``
     - ``Blur1.size.get(frame - 2).x``
   * - Power
     - ``x ^ 2``
     - ``x ** 2`` (``^`` is the bitwise xor)
   * - Equality
     - ``x = 1`` or ``x == 1``
     - ``x == 1``
   * - Remainder of a negative number
     - ``-1 % 10`` is :math:`-1`
     - ``-1 % 10`` is :math:`9`
   * - Condition
     - ``if (x > 1, a, b)`` or ``x > 1 ? a : b``
     - ``a if x > 1 else b``
   * - Several lines
     - Statements separated by ``;``, the last one's value is returned
     - Set ``ret``, with the Multi-line option
   * - Random numbers
     - ``random()``, reproducible per frame
     - ``random()``, reproducible per frame, but a different sequence

The plan
--------

The benefits outweigh the costs if the port avoids 3.0's flaws, so the plan
starts with a design that fixes them, then lists the steps, the tests, the
documentation, the risks, the effort and the branch.

The design for 2.x
~~~~~~~~~~~~~~~~~~

The port keeps 3.0's language and symbols, and changes how the compiled
expressions are kept and how names are resolved. The diagram shows the
evaluation path once both languages are in place; only the ExprTk branch is
new.

.. mermaid::
   :alt: getValue checks whether the dimension has an expression; if not, it
         returns the curve or static value. If it has one, it looks up the
         result cache under the ExpressionResultKey and returns a hit. On a
         miss it dispatches on the language. Python takes the GIL and runs
         the expression function. ExprTk checks out a
         compiled copy from the expression's pool, compiling one if the
         pool is empty, sets frame, view and dimension, resets random,
         evaluates, and checks the copy back in. Both results are converted
         to the knob type and clamped, then stored in the cache if no
         dependency changed meanwhile.
   :caption: Evaluating a parameter with an expression, in both languages.

   flowchart TB
       A["Knob#lt;T#gt;::getValue(dim)"] --> B{"has an<br/>expression?"}
       B -- no --> V["curve or static value"]
       B -- yes --> C{"result cached for this<br/>ExpressionResultKey?"}
       C -- yes --> R["return the cached value"]
       C -- no --> L{"Expr::language"}
       L -- Python --> P1["take the GIL"]
       P1 --> P2["call expressionN(frame, view)"]
       P2 --> P3["Python reads other<br/>parameters with get()"]
       P3 --> K["convert to T, clamp"]
       L -- ExprTk --> E1["check out a compiled copy<br/>(compile if none)"]
       E1 --> E2["set frame, view, dimension;<br/>reset random()"]
       E2 --> E3["value(): knob functions<br/>call getValueAtTime()"]
       E3 --> E4["check the copy back in"]
       E4 --> K
       K --> S["store in the cache if the<br/>generation is unchanged"]
       S --> R2["return the value"]

**Language.** ``ExpressionLanguageEnum`` in ``Global/Enums.h``, exposed to
Python, and a ``language`` member in ``Expr``. Every function that sets,
validates, copies, clears or renames an expression carries the language
along with the ``hasRet`` flag, which is meaningless for ExprTk and always
false there. ``replaceNodeNameInExpression`` already rewrites the text when
a node is renamed; it works for ExprTk as it is, and the expression is
compiled again.

**Names.** The resolver runs once, on the main thread, when the expression
is set (or restored, or retried by ``checkInvalidExpressions``). It produces
the list of symbols with what each resolves to: a knob dimension, an option
ID, a script-name string, or an error. The list fills ``Expr::dependencies``
and registers the listeners with ``addListener``, as
``addAsDependencyOf`` does for Python, so that the render set-up, the cache
invalidation and the dependency display work unchanged and now see exact
dependencies. The compiles that happen later in render threads use a
resolver that only reads that list, so a render thread never walks the node
graph by name. The 2.6 symbols are 3.0's, adapted: ``thisParam`` (with
``thisKnob`` as an alias, for the 3.0 code), ``thisNode``, ``thisGroup``,
``thisApp`` and ``app``, ``inputN``, the dimension names, ``.option``,
``.name``, ``.exists``, ``frame``, ``view`` and ``dimension`` as numbers
like in 2.6 Python, ``curve(frame, dimension)``, ``random``,
``randomInt``, the ``ExprUtils`` functions and ``str``. ``thisItem`` is
left out: the parameters of Roto shapes and strokes, the only ones that
have it in 2.6, keep their Python expressions. The view argument of a parameter read is
dropped (2.6 parameters are not split per view), and ``rod`` is left for
later, because reading a region of definition from inside an expression
evaluated during a render needs its own review.

**Compiled copies.** Each ExprTk expression owns a pool: a vector of
compiled copies, each with its own symbol table, ``frame``, ``view`` and
``dimension`` variables, function objects (with their ``random`` state) and
``exprtk::expression``, guarded by a ``std::mutex`` that is held only to
take a copy out or put it back. An evaluation takes a copy (or compiles one
if none is free), evaluates it without any lock, and returns it. The pool
holds at most as many copies as there were concurrent evaluations, and it
is dropped with the expression; a change of the expression bumps a
generation, and copies of an older generation are discarded when they come
back. No lock is held while evaluating, so the knob lock order, which a 2.6
test checks, is unchanged.

**Library.** The current upstream header in ``libs/exprtk`` with its README
and licence, included only by ``Engine/ExprTk.cpp``, with
``exprtk_disable_rtl_io_file``, ``exprtk_disable_rtl_io`` and
``exprtk_disable_rtl_vecops``, a loop runtime check (or loops disabled),
and the parser's depth limits. Its licence goes to
``tools/license/components/``.

**Serialization and Python.** ``ExprLang`` after ``ExprHasRet``,
``VALUE_SERIALIZATION_VERSION`` 8, Python for older files. In Python,
``setExpression(expr, hasRetVariable, dimension=0, language=Python)`` and
``getExpressionLanguage(dimension)``, both in the ``Py*`` facade and the
typesystem; the exporters write the language only for ExprTk.

**GUI.** A language menu in the expression dialog, which hides the
Multi-line option for ExprTk and shows ExprTk's errors with their positions.
The numeric fields and the Curve Editor's expression field pass a language
too; which one is a decision (below). A preference for the default
language, Python by default, keeps the current behaviour.

The steps
~~~~~~~~~

The work is one Engine/API pull request on RB-2.6, separate from any GUI or
documentation follow-up, with one commit per step and its tests:

1. Vendor the upstream ExprTk header and its licence, add
   ``Engine/ExprTk.cpp`` to ``Engine/CMakeLists.txt``, and measure the
   compile time and the library size.
2. Add ``ExpressionLanguageEnum`` and ``Expr::language``, and carry the
   language through set, validate, copy, clear and rename, with Python
   everywhere.
3. Port the symbol resolver, the Natron functions and the evaluation, with
   the pool and the main-thread resolution, and dispatch on the language in
   ``evaluateExpression`` and ``evaluateExpression_pod``.
4. Serialize the language (``VALUE_SERIALIZATION_VERSION`` 8), in the text
   and binary formats, and write it in the Python project and PyPlug
   exports.
5. Extend the Python API and the typesystem.
6. Add the language menu to the expression dialog and to the fields, and
   the default-language preference.
7. Document the language for users and in the Python reference, and update
   :ref:`maint-knobs`.

The tests
~~~~~~~~~

The unit tests (``Tests/``, google-test) need a new
``ExprTkExpression_Test.cpp`` and additions to the existing expression
tests. They cover: each symbol of the table above; the values returned to
double, int, boolean, choice (by option ID) and string parameters; a
misspelled name rejected when the expression is set; a parameter that reads
itself; the dependencies registered at set time, and the cache invalidated
when one changes (next to ``KnobExpressionCache_Test.cpp``); an ExprTk
expression reading a Python-driven parameter and the reverse; a loop that
does not end rejected or stopped, and file I/O absent; a rename of a node
that the expression names; evaluation from several threads at once while
another thread holds the GIL, which must finish within a deadline, proving
that ExprTk evaluation does not take it; the serialization round trip in
XML and binary, and the loading of a version-7 file as Python (next to
``ProjectPythonRoundTrip_Test.cpp`` for the Python format); the Python API,
including the default language of a call without one. A timed test in
``TestsPerf`` compares the cost of the two languages per evaluation and with
several threads, which replaces the estimates above with numbers. A
GUI test covers the dialog's language menu and the fields.

The documentation for users
~~~~~~~~~~~~~~~~~~~~~~~~~~~

The user guide's expressions page gets an ExprTk section, adapted from 3.0's
page and corrected against the 2.6 code (``thisParam``, numeric ``view``,
no tables, no ``rod`` for now), with the comparison table of the previous
section and a note on speed along mixed chains. The Python reference gets
the new argument and method, and the Developers Guide's Python expressions
page points to ExprTk for formulas that need no Python.

The risks
~~~~~~~~~

The largest risk is confusion between two similar languages; the default
stays Python, and the dialog shows which language an expression is in. The
compile cost and the Windows object-size limits are the main build risks,
measured in the first step, before anything else depends on them. Load
order is a known case: an expression naming a node that does not exist yet
fails to compile, and 2.6 already retries such expressions. Renaming a node
rewrites the text by substitution, which may touch a string literal that
contains the old name, as it may today in Python. ExprTk has one maintainer
and one release a year; vendoring a fixed version and keeping 3.0's
resolver interface limits the exposure, and the library is small enough to
patch locally if needed. Finally, the pre-release forward-compatibility
caveat above, and the misleading "damaged project" message, apply to this
bump as to the others.

The effort
~~~~~~~~~~

.. list-table:: A rough effort, in working days
   :header-rows: 1
   :widths: 70 30

   * - Step
     - Days
   * - Library, CMake, build measurements on three platforms
     - 1–2
   * - Language plumbing through the knob code
     - 2
   * - Resolver, functions, pool, evaluation
     - 4–5
   * - Serialization and exports
     - 1
   * - Python API and typesystem
     - 1
   * - GUI: dialog, fields, preference
     - 2
   * - Tests, including the threaded and timed ones
     - 3
   * - Documentation
     - 1–2
   * - Total
     - 15–18, about three weeks

The branch
~~~~~~~~~~

RB-2.6. Nothing in the port depends on Qt 5 or Qt 6, so Qt 5 keeps working
and the forward merge to RB-2.7 needs no Qt 6 counterpart. It is an Engine
and Python API change with new build files, so it belongs to the CI tier and
goes through the full CI, Windows jobs included.

Decisions for the maintainer
----------------------------

Five choices are open. First, the file format: the recommended
``ExprLang`` field with a version bump, or the in-band marker without one.
Second, the language of a numeric field: Python, as today, or ExprTk, as in
3.0, for the calculator (``2 * 3``) and for ``=``; and whether the
default-language preference should start at Python. Third, loops in ExprTk
expressions: capped by the runtime check, or disabled. Fourth, whether
``NATRON_SYSTEM_LIBS`` should also look for a system ExprTk header. Fifth,
the form of the Python API: an optional ``language`` argument of
``setExpression``, as proposed, or a separate method.

.. 3.0 (master) code

.. _m-tree: https://github.com/NatronGitHub/Natron/tree/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7
.. _m-exprtk: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ExprTk.cpp
.. _m-knobexpr: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/KnobExpression.cpp
.. _m-guide: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Documentation/source/guide/compositing-exprs.rst
.. _m-usr: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ExprTk.cpp#L1478
.. _m-symres: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ExprTk.cpp#L969
.. _m-knobexprclass: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/KnobPrivate.h#L87
.. _m-enum: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Global/Enums.h#L830
.. _m-setexpr: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/KnobExpression.cpp#L930
.. _m-evaluate: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/KnobImpl.h#L507
.. _m-validate: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ExprTk.cpp#L1742
.. _m-wrap: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ExprTk.cpp#L1618
.. _m-execute: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ExprTk.cpp#L1823
.. _m-parseerr: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/ExprTk.cpp#L1663
.. _m-cache: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/KnobGetValueImpl.h#L62
.. _m-spin: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Gui/SpinBoxValidator.cpp#L85
.. _m-dialog: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Gui/EditScriptDialog.cpp#L142
.. _m-ser-save: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Serialization/KnobSerialization.cpp#L224
.. _m-ser-load: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Serialization/KnobSerialization.cpp#L661
.. _m-ser-compat: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Serialization/SerializationCompat.h#L1061
.. _m-py: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/Engine/PyParameter.cpp#L1393
.. _m-hpp: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/libs/exprtk/exprtk.hpp
.. _m-pri: https://github.com/NatronGitHub/Natron/blob/c53d0febc083e46e6bd50cc0a2de64e4fa8a8fc7/global.pri#L91
.. _c-merge: https://github.com/NatronGitHub/Natron/commit/58beb21c080bd925f1147911cf15bf1ef46bec8b
.. _c-bigobj: https://github.com/NatronGitHub/Natron/commit/ca056e414b899994d1cae2b7254930d23388f328

.. 2.6 (RB-2.6) code

.. _r-tree: https://github.com/NatronGitHub/Natron/tree/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3
.. _r-guide: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Documentation/source/guide/compositing-exprs.rst
.. _r-expr: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Knob.cpp#L446
.. _r-validate: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Knob.cpp#L3036
.. _r-declare: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Knob.cpp#L2801
.. _r-listeners: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Knob.cpp#L2966
.. _r-evaluate: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/KnobImpl.h#L415
.. _r-execute: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Knob.cpp#L3537
.. _r-catch: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Knob.cpp#L3465
.. _r-gilrelease: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/AppInstance.cpp#L2810
.. _r-key: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Knob.h#L1905
.. _r-getvalue: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/KnobImpl.h#L513
.. _r-cacheres: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/KnobImpl.h#L488
.. _r-ser-save: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/KnobSerialization.h#L473
.. _r-ser-load: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/KnobSerialization.h#L617
.. _r-ser-version: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/KnobSerialization.h#L97
.. _r-export: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/NodeGroup.cpp#L3442
.. _r-py: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/PyParameter.h#L272
.. _r-exprutils: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/PyExprUtils.h
.. _r-spin: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/SpinBoxValidator.cpp#L77
.. _r-undo: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/KnobUndoCommand.cpp#L865
.. _r-focus: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Gui/SpinBox.cpp#L1100
.. _r-toorecent: https://github.com/NatronGitHub/Natron/blob/4ff1d0c1fc9247498cdbcbf44e2c1b8e134512f3/Engine/Project.cpp#L853

.. ExprTk upstream

.. _u-tree: https://github.com/ArashPartow/exprtk/tree/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0
.. _u-license: https://github.com/ArashPartow/exprtk/blob/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0/license.txt
.. _u-usr: https://github.com/ArashPartow/exprtk/blob/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0/exprtk.hpp#L23797
.. _u-fileio: https://github.com/ArashPartow/exprtk/blob/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0/exprtk.hpp#L44324
.. _u-rtc: https://github.com/ArashPartow/exprtk/blob/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0/exprtk.hpp#L2162
.. _u-readme-copy: https://github.com/ArashPartow/exprtk/blob/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0/readme.txt#L1234
.. _u-readme-rtl: https://github.com/ArashPartow/exprtk/blob/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0/readme.txt#L4350
.. _u-readme-rtc: https://github.com/ArashPartow/exprtk/blob/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0/readme.txt#L4745
.. _u-readme-opts: https://github.com/ArashPartow/exprtk/blob/1e4a80b5ec9b4832ed59c6faa65f625a01b18ef0/readme.txt#L5865
