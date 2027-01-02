.. for help on writing/extending this file, see the reStructuredText cheatsheet
   http://github.com/ralsina/rst-cheatsheet/raw/master/rst-cheatsheet.pdf

Environment Variables
=====================

What are Environment Variables?
-------------------------------

`Environment variables <https://en.wikipedia.org/wiki/Environment_variable>`_ are global system variables accessible by all the processes running under the Operating System (OS). Environment variables are useful to store system-wide values such as the directories to search for the executable programs (``PATH``) and the OS version.

How do I set an environment variable?
-------------------------------------

Linux
^^^^^

To set an environment variable on Linux, enter the following command at a shell prompt, according to which shell you are using:

- bash/ksh/zsh: ``export variable=value``
- csh/tcsh: ``setenv variable value``

where variable is the name of the environment variable (such as ``OFX_PLUGIN_PATH``) and value is the value you want to assign to the variable, (such as ``/opt/OFX/Plugins``). To find out what environment variables are set, use the ``env`` command. To remove a variable from the environment, use the following commands:

- bash/ksh/zsh: ``export -n variable``
- csh/tcsh: ``unsetenv variable``

To set permanently an environment variable, add the command to your shell’s startup script in your home directory. For Bash, this is usually ``~/.bashrc``. Changes in these startup scripts don’t affect shell instances already started; try opening a new terminal window to get the new settings, or refresh the curent settings using ``source ~/.bashrc``.

Windows
^^^^^^^

You can create or change environment variables in the Environment Variables dialog box. If you are adding to the ``PATH`` environment variable or any environment variable that takes multiple values, you should separate each value with a semicolon (;).

Windows 8 and Windows 10
""""""""""""""""""""""""

To open the Environment Variables dialog box:

1. In Search, search for and then select: Edit environment variables for your account

To create a new environment variable:

1. In the User variables section, click New to open the New User Variable dialog box.
2. Enter the name of the variable and its value, and click OK. The variable is added to the User variables section of the Environment Variables dialog box.
3. Click OK in the Environment Variables dialog box.

To modify an existing environment variable:

1. In the User variables section, select the environment variable you want to modify.
2. Click Edit to open the Edit User Variable dialog box.
3. Change the value of the variable and click OK. The variable is updated in the User variables section of the Environment Variables dialog box.

When you have finished creating or editing environment variables, click OK in the Environment Variables dialog box to save the values.

Windows 7
"""""""""

To open the Environment Variables dialog box:

1. Click Start, then click Control Panel
2. Click User Accounts.
3. Click User Accounts again.
4. In the Task side pane on the left, click Change my environment variables to open the Environment Variables dialog box opens.

To create a new environment variable:

1. In the User variables section, click New to open the New User Variable dialog box.
2. Enter the name of the variable and its value, and click OK. The variable is added to the User variables section of the Environment Variables dialog box.
3. Click OK in the Environment Variables dialog box.

To modify an existing environment variable:

1. In the User variables section, select the environment variable you want to modify.
2. Click Edit to open the Edit User Variable dialog box opens.
3. Change the value of the variable and click OK. The variable is updated in the User variables section of the Environment Variables dialog box.

When you have finished creating or editing environment variables, click OK in the Environment Variables dialog box to save the values. You can then close the Control Panel.

macOS
^^^^^

To set an environment variable on macOS, open a terminal window. If you are setting the environment variable to run jobs from the command line, use the following command:

``export variable=value``

where variable is the name of the environment variable (such as ``OFX_PLUGIN_PATH``) and value is the value you want to assign to the variable, (such as ``/opt/OFX/Plugins``). You can find out which environment variables have been set with the ``env`` command.

If you are setting the environment variable globally to use with applications, use the commands given below. The environment variables set by these commands are inherited by any shell or application.

macOS newer than 10.10
""""""""""""""""""""""

See `this article <https://apple.stackexchange.com/questions/106355/setting-the-system-wide-path-environment-variable-in-mavericks>`_ for instructions on how to create a "plist" file to store system-wide environment variables in newer versions of macOS.

MacOS X 10.10
"""""""""""""

To set an environment variable, enter the following command:

``launchctl setenv variable "value"``

To find out if an environment variable is set, use the following command:

``launchctl getenv variable``

To clear an environment variable, use the following command:

``launchctl unsetenv variable``

Natron Environment Variables
----------------------------

``NATRON_PLUGIN_PATH``: A list of directories where to look for PyPlugs, Toolsets and startup scripts (init.py, initGui.py), separated by ``;`` on Windows and by ``:`` on macOS and Linux. Subdirectories are also searched, and symbolic links are followed. See :ref:`natronPath` for the complete search order.

``OFX_PLUGIN_PATH``: A list of directories_ where to look for OpenFX plugin bundles, separated by ``;`` on Windows and by ``:`` or ``;`` on macOS and Linux. Subdirectories are also searched, and symbolic links are followed.

``PYTHONPATH``: list of directories where to look for extra python modules, separated by ``;`` on Windows and by ``:`` on macOS and Linux. The Python modules should be compatible with Natron's embedded Python, and can be tested using the Python executable ``natron-python``, which is installed next to the Natron binary. Python modules can also be installed with pip_. For example, ``natron-python -m pip install numpy`` would install numpy for Natron.

``OCIO``: the OpenColorIO_ configuration file to use, or the ``ocio://`` address of a configuration built into OpenColorIO (use a versioned name, such as ``ocio://studio-config-v5.0.0_aces-v2.1_ocio-v2.6``, see :ref:`ocio-aces-builtin`). If it is set when Natron starts, it overrides the OpenColorIO configuration of the preferences and of the projects; a new project, or one saved without a configuration, then saves it only if it names a file in the folder of the project. If it is not set, Natron sets it to the configuration of the project, for the OpenColorIO plug-ins and the processes that Natron starts. See :ref:`ocio-environment-variable`.

``NATRON_OCIO_AT_STARTUP`` and ``NATRON_OCIO_SET_BY_NATRON``: set by Natron, not by the user. The first Natron process (the one that the user, a script outside Natron or a farm job starts) records in ``NATRON_OCIO_AT_STARTUP`` the value that ``OCIO`` had when it started, and Natron records in ``NATRON_OCIO_SET_BY_NATRON`` the value that it gives ``OCIO`` (the configuration of the project). Both are ``=`` followed by the value. A process that Natron starts (NatronRenderer started by a Python script of Natron) inherits them: while its ``OCIO`` is the value that Natron set, it uses the value of ``NATRON_OCIO_AT_STARTUP`` as the ``OCIO`` it started with, so that only a variable set before the first Natron process started overrides the configuration of its project. A script that sets ``OCIO`` to another value for the process it starts makes it an override there. A render in a separate process gets the ``OCIO`` of the nodes of the session that starts it in both variables, as an override.

``NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER``: set it to ``1`` before Natron starts to let the plug-ins render with OpenGL on a software renderer, such as Mesa's llvmpipe or the software renderer of a macOS virtual machine, e.g. on a computer or a render node without a GPU. Otherwise the software renderers, which are slow, are not used for rendering (the viewer may still use one).

``NATRON_OPENCL_ALLOW_CPU_DEVICE``: set it to ``1`` before Natron starts to let the plug-ins render with OpenCL on the CPU devices (e.g. PoCL's). Otherwise these devices are greyed in **Preferences > GPU Rendering** and never render.

``NATRON_GPU_RENDER_LOG`` and ``NATRON_OPENGL_RENDER_LOG``: set to ``1``, Natron prints a line for each GPU render action, of every GPU API with the first, of OpenGL only with the second, e.g. to check that NatronRenderer rendered a project on the GPU (``OpenCL render: Blur1 frame 1 (<device>)``), and a line for each GPU render that fails, with what renders the frame next: another GPU API, the CPU, or nothing (``OpenCL render failed: Blur1 frame 1, next: CPU``). An OpenGL render that could not be done at that time, without a failure, has its own line: no OpenGL context was free (``OpenGL render not possible (no-context): Blur1 frame 1, next: CPU``), or another render was using an input that it needed (``input-busy``). It also prints a line for each render that uses the CPU only because the node is not between nodes that render on the GPU (``CPU render: Blur1 frame 1 (not between GPU nodes, else OpenCL)``, see :ref:`nodes that use the GPU only between GPU nodes <gpu-only-between-gpu-nodes>`). For OpenGL, it also prints the images that each render action copied to the GPU and back (``GPU transfers: ...``), and why the image between two nodes went through RAM (``GPU chain broken: ...``).

``SOURCE_DATE_EPOCH``: a time, in seconds since 1970-01-01 00:00:00 UTC, as the `reproducible builds`_ define it. While it is set, a project that a script makes and saves gives the same project file in every session where the script makes the same project, e.g. to compare it with the one that an earlier run made. Natron saves that time, in UTC, as the date of the save (**Last Saved On** in the Info tab of the project settings), and gives it to the projects that it creates. The keys of the cached images, which Natron otherwise draws at random in each session, are saved as values that depend only on what the file saves: the cache ID tag of the project depends on the whole project, and the key of each node also on what the file saves of the node. Two projects that differ in anything get different keys, so they never share cached images. The name of the user who saved the project (**Last Saved By**) and the version of Natron are saved too: the same file needs the same user and the same version of Natron. A project saved while it is set, and reopened, doesn't reuse the images that were cached before it was saved. A value that is not a number of seconds is ignored, with a warning.

``FONTCONFIG_PATH``: This variable may be used to override the default fontconfig_ configuration directory, which configures fonts used by :doc:`Text <plugins/net.fxarena.openfx.Text>` plug-ins.

``NATRON_DISK_CACHE_PATH``: The location where the Natron tile/image cache is stored. This overrides the "Disk cache path" preference, and the ``--cache-dir`` command-line option overrides it. On Linux, the default location is ``$XDG_CACHE_HOME/INRIA/Natron`` if the environment variable ``XDG_CACHE_HOME`` is set, else ``$HOME/.cache/INRIA/Natron``. On macOS, the default location is ``$HOME/Library/Caches/INRIA/Natron``. On Windows, the default location is ``C:\Documents and Settings\%USERNAME%\Local Settings\Application Data\cache\INRIA\Natron``.

.. _directories: http://openfx.sourceforge.net/Documentation/1.4/Reference/ch02s02.html#ArchitectureInstallingLocation

.. _fontconfig: https://www.freedesktop.org/software/fontconfig/fontconfig-user.html

.. _pip: https://pypi.org/project/pip/

.. _OpenColorIO: https://opencolorio.org/

.. _reproducible builds: https://reproducible-builds.org/specs/source-date-epoch/
