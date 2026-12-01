# The startup script of Tests/gui/headless_append_natron_path.py (found through NATRON_PLUGIN_PATH, set by
# Tests/CMakeLists.txt): adds the directory of a PyPlug with natron.appendToNatronPath() (#1271).
import os

import NatronEngine

NatronEngine.natron.appendToNatronPath(os.environ["NATRON_TEST_APPENDED_PATH"])
