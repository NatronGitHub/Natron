# Creates RotoTimeOffsetMode-2.5.ntp, a project with a RotoPaint node whose viewer toolbar Time Offset (Clone and
# Reveal tools) is 7 and whose Time Offset Mode menu is Absolute, which Tests/gui/headless_rotopaint_time_offset_mode.py
# loads. Natron 2.5 named the menu "timeOffsetSpinbox2". Run it with the official Natron 2.5.0 release, from this
# directory:
#   NatronRenderer --no-settings -t RotoTimeOffsetMode-2.5.py
# The committed file is that save (Linux x86_64, tags/v2.5.0, 53ee17e344), with only its machine-specific project
# paths (OCIO and Project) replaced by neutral ones. 2.5.0's NatronRenderer crashes when it quits, after the save: the
# file is complete, and the crash is harmless.
import os
a = app1
paint = a.createNode('fr.inria.built-in.RotoPaint')
paint.setScriptName('RotoPaint1')
paint.getParam('timeOffsetSpinbox').setValue(7)
paint.getParam('timeOffsetSpinbox2').setValue(1)  # Absolute
a.saveProjectAs(os.path.join(os.getcwd(), 'RotoTimeOffsetMode-2.5.ntp'))
