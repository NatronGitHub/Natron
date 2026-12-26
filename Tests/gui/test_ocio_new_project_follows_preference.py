# The new project of the GUI, which has a Viewer and nothing else, follows the OpenColorIO configuration of the
# preferences; once it has another node, it keeps its own (#3083). The environment is that of a process that Natron
# started, with no OCIO when the first Natron process started and the OCIO that Natron set: OCIO is then not an
# override (Settings::getOcioEnvAtStartup()).
# NatronGuiTest: env OCIO=ocio://default
# NatronGuiTest: env NATRON_OCIO_AT_STARTUP==
# NatronGuiTest: env NATRON_OCIO_SET_BY_NATRON==ocio://default
import os
import tempfile

from natrontest import *

viewer_node(app)
check(len(app.getChildren()) == 1, "the new project has only its Viewer: %r" % [n.getScriptName() for n in app.getChildren()])
settings = natron.getSettings()
menu = settings.getParam("ocioConfig")
custom = settings.getParam("ocioCustomConfigFile")
project_config = app.getProjectParam("ocioConfig")
check(project_config is not None, "no ocioConfig project parameter")

with tempfile.TemporaryDirectory() as tmp:
    configs = []
    for name in ("a", "b"):
        os.mkdir(os.path.join(tmp, name))
        path = os.path.join(tmp, name, "config.ocio")
        with open(path, "w") as f:
            f.write("ocio_profile_version: 2\n")
        configs.append(path)
    menu.setValue(menu.getNumOptions() - 1)  # "Custom config"
    custom.setValue(configs[0])
    check(project_config.getValue() == configs[0],
          "the new project with a Viewer: %r, expected %r" % (project_config.getValue(), configs[0]))
    app.createNode("fr.inria.built-in.Dot")
    custom.setValue(configs[1])
    check(project_config.getValue() == configs[0],
          "a project with a node keeps its configuration: %r, expected %r" % (project_config.getValue(), configs[0]))
