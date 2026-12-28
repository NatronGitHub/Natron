# Run by run_cache_dir_by_hand_test.py (Natron --test, without --cache-dir and NATRON_DISK_CACHE_PATH): the disk
# caches of a GUI test run by hand are in a folder of the run, in its temporary settings directory, not in the user's
# cache folder. Writes the settings directory to the file NATRON_TEST_CACHE_DIR_REPORT, for the driver, which checks
# that it is removed at exit.
import os

from natrontest import *

QtCore = qt_modules()[0]

# the temporary settings directory of the run: an ancestor of the file of the INI settings, which test mode puts there
settings_dir = os.path.dirname(QtCore.QSettings(QtCore.QSettings.IniFormat, QtCore.QSettings.UserScope,
                                                "INRIA", "Natron").fileName())
while settings_dir and not os.path.basename(settings_dir).startswith("NatronGuiTest-settings-"):
    parent = os.path.dirname(settings_dir)
    settings_dir = parent if parent != settings_dir else ""
check(settings_dir, "the INI settings are not in a NatronGuiTest-settings-* directory")
with open(os.environ["NATRON_TEST_CACHE_DIR_REPORT"], "w") as f:
    f.write(settings_dir + "\n")
# the instance file of this process (AppManager::refreshDiskCacheLocation(): "<host>@<pid>-<uuid>.lock" in the
# Instances folder of the disk caches)
instances = os.path.join(settings_dir, "cache", "Instances")
mine = [name for name in (os.listdir(instances) if os.path.isdir(instances) else [])
        if ("@%d-" % os.getpid()) in name]
check(mine, "the disk caches of this run are not in its settings directory: no instance file of process %d in %s"
      % (os.getpid(), instances))
