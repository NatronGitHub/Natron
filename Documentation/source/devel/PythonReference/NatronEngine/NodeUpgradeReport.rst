.. currentmodule:: NatronEngine
.. _NodeUpgradeReport:

NodeUpgradeReport
*****************


Synopsis
--------

What :func:`Effect.upgradeToLatestVersion()<NatronEngine.Effect.upgradeToLatestVersion>` and
:func:`App.upgradeAllNodes()<NatronEngine.App.upgradeAllNodes>` did to a node: whether it was upgraded to the latest
major version of its plug-in, and what the upgrade changed.

Functions
^^^^^^^^^

- def :meth:`getDefaultsChanged<NatronEngine.NodeUpgradeReport.getDefaultsChanged>` ()
- def :meth:`getDescription<NatronEngine.NodeUpgradeReport.getDescription>` ()
- def :meth:`getInputsNotReconnected<NatronEngine.NodeUpgradeReport.getInputsNotReconnected>` ()
- def :meth:`getLinksNotRestored<NatronEngine.NodeUpgradeReport.getLinksNotRestored>` ()
- def :meth:`getNewParams<NatronEngine.NodeUpgradeReport.getNewParams>` ()
- def :meth:`getNewVersion<NatronEngine.NodeUpgradeReport.getNewVersion>` ()
- def :meth:`getNode<NatronEngine.NodeUpgradeReport.getNode>` ()
- def :meth:`getNodeName<NatronEngine.NodeUpgradeReport.getNodeName>` ()
- def :meth:`getOldVersion<NatronEngine.NodeUpgradeReport.getOldVersion>` ()
- def :meth:`getParamsConverted<NatronEngine.NodeUpgradeReport.getParamsConverted>` ()
- def :meth:`getParamsNotCarriedOver<NatronEngine.NodeUpgradeReport.getParamsNotCarriedOver>` ()
- def :meth:`getPluginID<NatronEngine.NodeUpgradeReport.getPluginID>` ()
- def :meth:`getReason<NatronEngine.NodeUpgradeReport.getReason>` ()
- def :meth:`isUpgraded<NatronEngine.NodeUpgradeReport.isUpgraded>` ()

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^

.. method:: NatronEngine.NodeUpgradeReport.getDefaultsChanged()

    :rtype: :class:`list` of :class:`str`

    The parameters that the old node had at their defaults, and whose defaults differ between the two versions, with
    both defaults (``"size (1 in version 1, 2 in version 2)"``): the new node has the old default as its value, so
    that it renders as the old node did, and the new default as its default. A menu whose old default option the new
    version lacks keeps the new default, and is listed in
    :meth:`getParamsNotCarriedOver()<NatronEngine.NodeUpgradeReport.getParamsNotCarriedOver>` instead; a menu that the
    plug-in fills from its inputs, with no options before the node is connected, keeps the old option and is not
    listed, since its new default is known only once the plug-in fills it. The node of a PyPlug gets what the new
    version of the PyPlug makes instead.

.. method:: NatronEngine.NodeUpgradeReport.getDescription()

    :rtype: :class:`str`

    The report as text, as NatronRenderer's ``--upgrade-nodes`` option prints it: one line for the node, then one
    indented line for each list of the report that isn't empty, e.g.::

        Merge1 (MergeOFX, net.sf.openfx.MergePlugin): upgraded from version 1 to version 3.
            New parameters, at their defaults: rangeFrom

.. method:: NatronEngine.NodeUpgradeReport.getInputsNotReconnected()

    :rtype: :class:`list` of :class:`str`

    The inputs of the old node that the new one lacks, with the nodes that were connected to them
    (``"Extra (Blur1)"``), and the inputs of the other nodes that refuse the new node because of its size, with the name
    of that node (``"Merge1.B (Blur1)"``): a node that doesn't support multi-resolution needs inputs of the same size.

.. method:: NatronEngine.NodeUpgradeReport.getLinksNotRestored()

    :rtype: :class:`list` of :class:`str`

    The links and expressions that the upgrade could not restore, each with why (``"Blur1.size: ..."``): those of
    other nodes that read a parameter of the old node that the new one lacks, or declares with another type or another
    number of dimensions, and those of the node itself that read such a parameter or are invalid in the new version.
    The expressions stay, and are invalid.

.. method:: NatronEngine.NodeUpgradeReport.getNewParams()

    :rtype: :class:`list` of :class:`str`

    The script names of the parameters of the new version that the old one lacks: the new node has their defaults.

.. method:: NatronEngine.NodeUpgradeReport.getNewVersion()

    :rtype: :class:`int`

    The latest installed major version of the plug-in, which the node has if it was upgraded.

.. method:: NatronEngine.NodeUpgradeReport.getNode()

    :rtype: :class:`Effect<NatronEngine.Effect>`

    The node now: the new node if it was upgraded, else the node itself, or None if it was deleted since.

.. method:: NatronEngine.NodeUpgradeReport.getNodeName()

    :rtype: :class:`str`

    The fully qualified script name of the node (``Group1.Merge1``), which the new node has too.

.. method:: NatronEngine.NodeUpgradeReport.getOldVersion()

    :rtype: :class:`int`

    The major version of the node before the upgrade.

.. method:: NatronEngine.NodeUpgradeReport.getParamsConverted()

    :rtype: :class:`list` of :class:`str`

    The parameters that the new version declares with another type, whose values, animation, expressions and links
    were converted to it, with both types (``"size (Int in version 1, Double in version 2)"``); ``", rounded"`` ends
    those with a value rounded to an integer. Integers and doubles of the same number of dimensions convert to each
    other (a value beyond the integer range becomes the nearest integer of the range), and so do a checkbox and a
    menu of two options, whose first option is off. A link of the parameter to another parameter is kept (an integer
    linked to a double reads it truncated, not rounded), but a link of another node's parameter to it is not restored
    when their types differ, and is listed in
    :meth:`getLinksNotRestored()<NatronEngine.NodeUpgradeReport.getLinksNotRestored>`.

.. method:: NatronEngine.NodeUpgradeReport.getParamsNotCarriedOver()

    :rtype: :class:`list` of :class:`str`

    The parameters of the old version that the new one lacks, or declares with another number of dimensions, or with
    another type that their values can't be converted to, and the menus left at a default option that the new one
    lacks, each with why: ``"size (not in version 2)"``. The new node has their defaults. Those that were at their
    default in the old node end with ``", at its default"``.

.. method:: NatronEngine.NodeUpgradeReport.getPluginID()

    :rtype: :class:`str`

    The ID of the plug-in of the node (of the decoder or encoder of a Read or Write node).

.. method:: NatronEngine.NodeUpgradeReport.getReason()

    :rtype: :class:`str`

    Why the node was not upgraded, e.g. because it is a node inside a PyPlug; empty if it was, or if it already had
    the latest version.

.. method:: NatronEngine.NodeUpgradeReport.isUpgraded()

    :rtype: :class:`bool`

    True if the node was replaced by a node of the latest major version.

.. versionadded:: 2.6
