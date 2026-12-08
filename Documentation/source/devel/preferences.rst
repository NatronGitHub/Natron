.. _pythonPreferences:

Preferences from Python
=======================

The preferences of Natron (:menuselection:`Edit --> Preferences...`, in the *Natron* menu on
macOS, described in :doc:`/_prefs`) are parameters too.
:func:`natron.getSettings()<NatronEngine.PyCoreApplication.getSettings>` returns them as an
:doc:`AppSettings<PythonReference/NatronEngine/AppSettings>` object, whose
:func:`getParam(scriptName)<NatronEngine.AppSettings.getParam>` returns one preference and
:func:`getParams()<NatronEngine.AppSettings.getParams>` all of them. This lists their script
names and labels::

    settings = NatronEngine.natron.getSettings()
    for param in settings.getParams():
        print(param.getScriptName(), "-", param.getLabel())

A preference is read and set like any parameter::

    settings = NatronEngine.natron.getSettings()
    settings.getParam("autoSaveDelay").set(10)
    print(settings.getParam("autoSaveDelay").get())   # 10

A preference set from Python applies to the running Natron only. To keep it for the next runs,
call :func:`saveSettings()<NatronEngine.AppSettings.saveSettings>`, which writes all the
preferences to the preferences file (the *Save* button of the Preferences window only writes the
preferences changed in the window). Natron
doesn't write the preferences file when it runs with :option:`--no-settings`, :option:`--setting`
or :option:`--test`: ``saveSettings()`` does nothing then.

The usual place to set preferences is ``init.py`` (see :ref:`startupScripts`), which runs at each
start, so the preference doesn't need to be saved; on the command line, :option:`--setting` sets a
preference for one run. The preferences used by Python scripts are in the *Python* tab, e.g. the
default project callbacks (``defOnProjectLoaded``, ``defOnProjectSave``, ...) and
``afterProjectCreated`` (see :ref:`callbacks`).

.. warning::

    :func:`restoreDefaultSettings()<NatronEngine.AppSettings.restoreDefaultSettings>` puts every
    preference back to its default value and, unless Natron runs with one of the options above,
    deletes the preferences file.
