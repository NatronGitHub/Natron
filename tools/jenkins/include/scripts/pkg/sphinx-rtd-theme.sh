#!/bin/bash

# install sphinx-rtd-theme (Read the Docs theme for Sphinx)
# see https://pypi.org/project/sphinx-rtd-theme/
# 1.3.0: the first release that accepts Sphinx 7 (sphinx.sh; 1.2.x requires Sphinx < 7, and pip
# downgraded Sphinx to install it). With the sha256 of the PyPI wheels (pip --require-hashes); its
# other dependencies (Sphinx, docutils) are the ones of sphinx.sh, pinned here too so that pip
# checks that they are already installed at those versions.
SPHINXRTDTHEME_VERSION_PYTHON3=1.3.0
SPHINXRTDTHEME_REQUIREMENTS=(
    "sphinx-rtd-theme==${SPHINXRTDTHEME_VERSION_PYTHON3} --hash=sha256:46ddef89cc2416a81ecfbeaceab1881948c014b1b6e4450b815311a89fb977b0"
    "sphinxcontrib-jquery==4.1 --hash=sha256:f936030d7d0147dd026a4f2b5a57343d233f1fc7b363f68b3d4f1cb0993878ae"
    "sphinx==7.0.0 --hash=sha256:3cfc1c6756ef1b132687b813ec6ea2214cb7a7e5d1dcb2772006cb895a0fa469"
    "docutils==0.18.1 --hash=sha256:23010f129180089fbcd3bc08cfefccb3b890b0050e1ca00c867036e9d161b98c"
)
if build_step && { force_build || { [ ! -d "$SDK_HOME/lib/python${PY3_VERSION_SHORT}/site-packages/sphinx_rtd_theme" ] || [ "$("$SDK_HOME/bin/python${PY3_VERSION_SHORT}" -c "import sphinx_rtd_theme; print(sphinx_rtd_theme.__version__.split(' ', 1)[0])")" != "${SPHINXRTDTHEME_VERSION_PYTHON3}" ]; }; }; then
    start_build
    printf '%s\n' "${SPHINXRTDTHEME_REQUIREMENTS[@]}" > sphinx-rtd-theme-requirements.txt
    ${SDK_HOME}/bin/pip${PY3_VERSION_SHORT} install --require-hashes --only-binary :all: -r sphinx-rtd-theme-requirements.txt
    rm sphinx-rtd-theme-requirements.txt
    # still the Sphinx of sphinx.sh
    ${SDK_HOME}/bin/python${PY3_VERSION_SHORT} -m sphinx --version
    end_build
fi
