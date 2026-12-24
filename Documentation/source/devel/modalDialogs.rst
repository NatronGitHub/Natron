.. _modalDialogs:

Modal dialogs
=============

Modal dialogs are windows (or popup) that inform the user about something or ask for some
information and that does not allow any other action to be performed while the dialog is opened.

This can be used as a quick way to retrieve user inputs.

Simple dialogs
---------------

The most simple dialogs in Natron are the information/warning/error/question dialog
which basically just take some text in input and may return a reply from the user


::

    NatronGui.natron.informationDialog("Info","Here is a relevant info")


.. figure::    infoDialog.png
    :width: 300px
    :align: center


::

    NatronGui.natron.warningDialog("Warning","Warning you might lose everything on your computer")


.. figure:: warnDialog.png
    :width: 300px
    :align: center



::

    NatronGui.natron.errorDialog("Error","Something went wrong, oops.")


.. figure:: errorDialog.png
    :width: 300px
    :align: center


::

    reply = NatronGui.natron.questionDialog("Question","Are you sure you paid the license for Natron ?;)")
    if reply == NatronEngine.Natron.StandardButtonEnum.eStandardButtonNo:
        ...
    elif reply == NatronEngine.Natron.StandardButtonEnum.eStandardButtonYes:
        ...


.. figure:: questionDialog.png
    :width: 300px
    :align: center

More refined dialogs
---------------------

To create dialogs that may request some information such as colors, frame range, coordinates
or text input, you can create :ref:`modal dialogs<pyModalDialog>`.

Basically you can add :ref:`user parameters<Param>`, and retrieve their value afterwards
when the user pressed **OK**.

You can start adding user parameters using all the ``createXParam`` functions inherited from the :doc:`PythonReference/NatronEngine/UserParamHolder` class.
See the documentation of the :ref:`PyModalDialog<pyModalDialog>` for more information::

    dialog = app.createModalDialog()
    myInteger = dialog.createIntParam("myInt", "This is an integer very important")
    myInteger.setAnimationEnabled(False)
    myInteger.setAddNewLine(False)

    # Create a boolean on the same line
    myBoolean = dialog.createBooleanParam("myBool", "Yet another important boolean")

    dialog.refreshUserParamsGUI()



You can also add custom Qt widgets (from PySide2 with Qt 5 builds of Natron, or PySide6 with Qt 6
builds; import them through `qtpy <https://github.com/spyder-ide/qtpy>`_ so that the same code works with both),
which are inserted **after** any user parameter(s),
using the :func:`addWidget(widget)<NatronGui.PyModalDialog.addWidget>` and :func:`insertWidget(index,widget)<NatronGui.PyModalDialog.insertWidget>` functions.
::

    from qtpy import QtWidgets

    label = QtWidgets.QLabel("This is a Qt label")
    dialog.addWidget(label)

To make the dialog show-up, use the ``exec()`` function on the dialog.
This function will return once the user pressed either "OK" or "Canceled"::

    if dialog.exec():
        # User pressed OK
        ...


.. figure:: customModalDialog.png
    :width: 400px
    :align: center


You can add a custom callback when a parameter changes, for instance to hide another parameter::

    # Callback called when a parameter of the dialog changes
    # paramName is the script-name of the parameter which just had its value changed
    def paramChangedCallback(paramName, app, userEdited):
        if paramName == "myBool":
            myInteger.setVisible(myBoolean.get())

    dialog.setParamChangedCallback("paramChangedCallback")
