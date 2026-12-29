The Natron version number of a branch (eg 2.6.0) appears in:

- Global/Macros.h: NATRON_VERSION_MAJOR, NATRON_VERSION_MINOR and NATRON_VERSION_REVISION select the
  NATRON_VERSION_*_<XY> macros of the branch's version (eg NATRON_VERSION_MAJOR_26); CMakeLists.txt,
  the macOS Info.plist and Natron.rc take the version from there
- Documentation/source/conf.py: release = version_<XY> (version is derived from it)
- This file!

Update all of them together, including the revision for patch releases (eg 2.6.1).

Documentation/source/index.rst also contains links to the versioned documentation on readthedocs (currently rb-2.6)
