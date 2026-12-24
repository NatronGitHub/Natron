.. _maint-evolutions:

Potential evolutions of Natron
==============================

TL;DR
-----

The unreleased Natron 3.0 holds four pieces of work that 2.x lacks: a new
render engine, a layer-stack compositing node, a second expression language
and OpenColorIO displays in the Viewer. None of its code can be
merged, but each idea can be rebuilt on 2.x. The documents of this section
say how, what it would cost and what the maintainer has to decide. The
render engine comes first, because the three others depend on it, or are
designed so that they do not.

Summary
-------

Natron 3.0 is the work of 2016 to 2018 on the ``master`` branch. It split
from 2.x in June 2016 and was never released. It still builds with qmake,
Qt 4, Python 2 and ``boost::shared_ptr``, and its engine differs from
RB-2.6's by hundreds of thousands of lines, so every port is a rewrite on
the RB-2.6 code, for Qt 5 with C++17 and Qt 6 with C++20. A survey of the
3.0 features weighed which of them are worth bringing to 2.x; the documents of
this section study four of those features in depth.

The render engine is the largest. 3.0 replaced the recursive ``renderRoI``
of 2.x with a render object per request, a dependency graph of tasks run
by a scheduler, per-frame render clones, cache keys hashed from values and
a tile cache. Four of these ideas, the single render object, the dependency
graph, the value-based keys and the tiles, can come to 2.x one at a time,
without changing the output; the scheduler and the clones are work for a
later major version, if ever.

The three other features do not need that engine. LayeredComp, the layer-stack
node, is a group whose hidden graph of Merge nodes renders like any other part
of the graph, so only its graph builder would change with the engine. ExprTk
expressions change how a parameter computes its value, not how images render;
they also ease the contention on the Python Global Interpreter Lock (GIL),
which a more parallel engine would make worse. OCIO in the Viewer was built in
3.0 on the Viewer-as-a-group of the new engine; the 2.6 design calls
OpenColorIO from the existing Viewer instead.

ExprTk and OCIO in the Viewer are each a few weeks of work and fit RB-2.6.
LayeredComp is two to three months and could go to RB-2.6 or RB-2.7. The
engine pieces are spread over RB-2.6, RB-2.7 and later.

Introduction
------------

Each document follows the same plan: how 3.0 does it, what 2.6 has today,
the designs that are possible and the one recommended, then the work plan
and the decisions for the maintainer, which each document lists at its
end. The table gives the four documents, in reading order.

.. list-table:: The potential evolutions
   :header-rows: 1
   :widths: 24 46 30

   * - Document
     - Subject
     - Effort and branch
   * - :ref:`maint-evol-render-engine`
     - The 3.0 render engine compared with 2.6's, a port in six pieces, and
       the rules that keep it possible.
     - From weeks to months per piece; RB-2.6, RB-2.7 and later.
   * - :ref:`maint-evol-layered-comp`
     - A layer-stack compositing node, built as a C++ group with a table of
       layers.
     - Two to three months; RB-2.6 or RB-2.7.
   * - :ref:`maint-evol-exprtk`
     - ExprTk expressions, evaluated without the GIL, next to
       Python expressions.
     - About three weeks; RB-2.6.
   * - :ref:`maint-evol-ocio-display`
     - The OpenColorIO displays, views and looks in the Viewer, when OCIO
       is turned on.
     - Three to four weeks; RB-2.6.

The render engine document frames the others. It describes both engines,
and its last section, :ref:`maint-evol-render-engine-rules`, lists the
habits that new 2.x code should follow now so that a later port stays
cheap. The three feature documents refer to it wherever their design
depends on the engine. Proposals for the current 2.x subsystems that don't
come from 3.0, such as the order in which the node cache drops images, are
in :ref:`maint-planned-features`.

.. mermaid::
   :alt: The render engine comparison frames the three feature documents.
         LayeredComp renders through the ordinary graph and changes only its
         graph builder with the engine. ExprTk is independent of the engine
         and eases the contention on the GIL that a parallel scheduler would
         make worse. OCIO in the Viewer avoids 3.0's Viewer group, which needs
         the 3.0 engine.
   :caption: How the four documents relate.

   flowchart TB
       RE["Render engine:<br/>3.0 compared with 2.6"]
       LC["LayeredComp:<br/>a group of Merge nodes"]
       EX["ExprTk expressions"]
       OC["OCIO in the Viewer"]
       RE -->|"only the graph builder<br/>changes with the engine"| LC
       RE -->|"independent; eases the<br/>GIL under a scheduler"| EX
       RE -->|"3.0's Viewer group<br/>is not ported"| OC

.. toctree::
    :maxdepth: 1

    evolutions/render-engine
    evolutions/layered-comp
    evolutions/exprtk
    evolutions/ocio-display
