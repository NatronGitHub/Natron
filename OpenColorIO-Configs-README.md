As mentioned in the INSTALL files, the default OpenColorIO
configuration files must be downloaded and unpacked at the root of the
Natron source tree, using something like:

    curl -L https://github.com/NatronGitHub/OpenColorIO-Configs/archive/Natron-v2.6_r2.tar.gz | tar zxf -
    mv OpenColorIO-Configs-Natron-v2.6_r2 OpenColorIO-Configs

The bundled configurations, natron and nuke-default, are distributed under
the BSD 3-Clause license (the LICENSE file of OpenColorIO-Configs, which
Natron's About window shows from tools/license/components/LICENSE-OpenColorIO-Configs.txt).
