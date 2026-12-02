.. _devel-faq:

Recipes
=======

Short answers to frequent questions. More answers are in the
`Natron forum <https://discuss.pixls.us/tags/natron-python>`_, especially in the
`All About Natron Python Scripting <https://discuss.pixls.us/t/all-about-natron-python-scripting/13031>`_
topic. To start from the beginning, see :ref:`quickstart`.

Get the location of the Natron executable
-----------------------------------------

::

    import sys
    print(sys.executable)

Get all the widgets of a modal dialog
-------------------------------------

A :doc:`modal dialog <PythonReference/NatronGui/PyModalDialog>` is a
`QDialog <https://doc.qt.io/qtforpython-6/PySide6/QtWidgets/QDialog.html>`_, and so a
`QObject <https://doc.qt.io/qtforpython-6/PySide6/QtCore/QObject.html>`_: its
`children() <https://doc.qt.io/qtforpython-6/PySide6/QtCore/QObject.html#PySide6.QtCore.QObject.children>`_
method returns its widgets.

Check the versions of Natron, Python and Qt
-------------------------------------------

See :ref:`debuggingPython-versions`.
