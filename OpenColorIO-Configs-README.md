As mentioned in the INSTALL files, the default OpenColorIO
configuration files must be downloaded and unpacked at the root of the
Natron source tree, from the archive of the Natron-v<version> tag of
https://github.com/NatronGitHub/OpenColorIO-Configs that the source tree
uses. In a git clone, from its root:

    .github/workflows/download_test_data.sh ocio OpenColorIO-Configs

The script is not in source archives (they leave out .github): there,
download the .tar.gz archive of the latest Natron-v<X.Y> or
Natron-v<X.Y>_r<N> tag of https://github.com/NatronGitHub/OpenColorIO-Configs/tags
for your Natron version X.Y, and rename its folder OpenColorIO-Configs.

The bundled configurations, natron and nuke-default, are distributed under
the BSD 3-Clause license (the LICENSE file of OpenColorIO-Configs, which
Natron's About window shows from tools/license/components/LICENSE-OpenColorIO-Configs.txt).
