.. currentmodule:: NatronEngine
.. _AppSettings:

AppSettings
***********


Synopsis
--------

This class gathers all settings of Natron. You can access them exactly like you would for
the :doc:`Effect` class. See :ref:`pythonPreferences` for an introduction.

Functions
^^^^^^^^^

- def :meth:`getParam<NatronEngine.AppSettings.getParam>` (scriptName)
- def :meth:`getParams<NatronEngine.AppSettings.getParams>` ()
- def :meth:`restoreDefaultSettings<NatronEngine.AppSettings.restoreDefaultSettings>` ()
- def :meth:`saveSettings<NatronEngine.AppSettings.saveSettings>` ()

Member functions description
^^^^^^^^^^^^^^^^^^^^^^^^^^^^


.. method:: AppSettings.getParam(scriptName)


    :param scriptName: :class:`str`
    :rtype: :class:`Param<NatronEngine.Param>`

Returns a :doc:`Param` by its *scriptName*. See :ref:`this<autoVar>` section for a detailed
explanation of what is the *script-name*.




.. method:: AppSettings.getParams()


    :rtype: :class:`sequence`

Returns a sequence with all :doc:`Param` composing the settings.




.. method:: AppSettings.restoreDefaultSettings()


Restores all settings to their default value shipped with Natron, and deletes the preferences
file, except when Natron runs with :option:`--no-settings`, :option:`--setting` or :option:`--test`.





.. method:: AppSettings.saveSettings()



Saves all the settings on disk so that they will be restored with their current value
on the following runs of Natron. The settings set from Python are not saved otherwise. Does
nothing when Natron runs with :option:`--no-settings`, :option:`--setting` or :option:`--test`.





