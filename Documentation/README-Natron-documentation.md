Natron Documentation
====================

Documentation included in Natron and available on Read the Docs. Requires Sphinx to build. Read the Docs uses the [Furo](https://pradyunsg.me/furo/) theme (`pip install -r source/requirements.txt`); the documentation bundled with Natron uses Sphinx's alabaster theme (`NATRON_DOCS_BUNDLED=1`, set by `tools/jenkins/gen-natron-doc.sh`), which is also used when Furo is not installed. Both take the colours of the Natron website from `source/_static/natron.css`.

**Note**: Don't edit index.rst or files prefixed with _ , or anything in the plugins folder.

The documentation never cites GitHub issues or pull requests (no `#NNNN`, no issue or pull-request links): describe what is true now, and what is known not to work. Issue numbers go in commits and pull request descriptions.

The sources are in the "source" directory.

To generate the plugins documentation in rst format, for example on macOS from a snapshot installed in `/Applications/Natron.app`:
```
env FONTCONFIG_FILE=/Applications/Natron.app/Contents/Resources/etc/fonts/fonts.conf OCIO=/Applications/Natron.app/Contents/Resources/OpenColorIO-Configs/nuke-default/config.ocio OFX_PLUGIN_PATH=/Applications/Natron.app/Contents/Plugins ../tools/genStaticDocs.sh /Applications/Natron.app/Contents/MacOS/NatronRenderer  /var/tmp/natrondocs$$ .
```

To generate the html doc, with output in the `html` directory:
```
python3 source/_ext/natron_plugin_tutorials.py
sphinx-build -b html source html
```
The first command copies the tutorials of the openfx-misc plug-ins, at the commit of `openfx-misc.commit`, into `source/guide/plugin-tutorials` (ignored by git); `--source DIR` copies them from a checkout of openfx-misc. Without it, or without network access, the User Guide shows a short page in their place.

To generate the PDF doc, with output in the `pdf` directory (output is `pdf/Natron.pdf`):
```
sphinx-build -b latex source pdf
(cd pdf; pdflatex Natron)
```
