The Natron version number (eg 2.6.0) appears in:

- Global/Macros.h in variables NATRON_VERSION_MAJOR NATRON_VERSION_MINOR NATRON_VERSION_REVISION
- CMakeLists.txt in project(Natron VERSION ...)
- Documentation/source/conf.py in variable version_26 (release and version
  are derived from it)
- This file!

Update all of them together, including the revision for patch releases (eg 2.6.1).

Documentation/source/index.rst also contains links to the versioned documentation on readthedocs (currently rb-2.6)
