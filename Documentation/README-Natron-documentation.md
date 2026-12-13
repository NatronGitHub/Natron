Natron Documentation
====================

Documentation included in Natron and available on Read the Docs. Requires Sphinx to build. Read the Docs uses the [Furo](https://pradyunsg.me/furo/) theme (`pip install -r source/requirements.txt`); the documentation bundled with Natron uses Sphinx's alabaster theme (`NATRON_DOCS_BUNDLED=1`, set by `tools/jenkins/gen-natron-doc.sh`), which is also used when Furo is not installed. Both take the colours of the Natron website from `source/_static/natron.css`.

**Note**: Don't edit index.rst or files prefixed with _ , or anything in the plugins folder. The exception is `_prefs.rst`, which `tools/genStaticDocs.sh` keeps (the export writes the values of the machine it runs on into it): copy a preference's label, tooltip or default into it by hand, word for word from `Engine/Settings.cpp`.

The documentation never cites GitHub issues or pull requests (no `#NNNN`, no issue or pull-request links): describe what is true now, and what is known not to work. Issue numbers go in commits and pull request descriptions.

The sources are in the "source" directory.

To generate the plugins documentation in rst format, for example on macOS from a snapshot installed in `/Applications/Natron.app`:
```
env FONTCONFIG_FILE=/Applications/Natron.app/Contents/Resources/etc/fonts/fonts.conf OCIO=/Applications/Natron.app/Contents/Resources/OpenColorIO-Configs/nuke-default/config.ocio OFX_PLUGIN_PATH=/Applications/Natron.app/Contents/Plugins ../tools/genStaticDocs.sh /Applications/Natron.app/Contents/MacOS/NatronRenderer  /var/tmp/natrondocs$$ .
```

To generate the html doc, with output in the `html` directory:
```
sphinx-build -b html source html
```

To generate the PDF doc, with output in the `pdf` directory (output is `pdf/Natron.pdf`):
```
sphinx-build -b latex source pdf
(cd pdf; pdflatex Natron)
```
