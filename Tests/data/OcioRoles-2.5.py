# Creates OcioRoles-2.5.ntp, a project saved by Natron 2.5.0 with its default OpenColorIO configuration, blender, whose
# colorspace parameters name roles of blender: openfx-io 2.5.0 saved the role of a colorspace chosen in a menu when the
# colorspace was the one of a role (raw/Raw: color_picking, linear/Linear: scene_linear, input/lg10: color_timing,
# input/lgf: compositing_log, raw/Non-Color: data), and the image OcioRoles-2.5.pfm that its Read reads.
# Tests/Natron25OcioRoles_Test.cpp and Tests/gui/headless_ocio_natron25_roles.py load it. The nodes:
#   Constant1 (0.18, 16x16) -> OCIOColorSpace1 (Raw to Linear) -> Write1 ([Project]/out_#.pfm, RGB, Linear to Linear)
#   Read1 ([Project]/OcioRoles-2.5.pfm, 0.18, 16x16, Raw to Linear) -> Write2 ([Project]/read_#.pfm, Linear to Linear)
#   OCIOColorSpace2 (lg10 to lgf), OCIODisplay1 (Non-Color), not connected.
#   OCIOColorSpace3: its own configuration file, Natron 2.5.0's nuke-default, from sRGB (color_picking there) to linear.
# Run it with the official Natron 2.5.0 release (Linux), from a directory whose path names no session (the project
# records the folders of the project and of the OCIO configuration):
#   OCIO=<Natron 2.5.0>/Resources/OpenColorIO-Configs/blender/config.ocio NatronRenderer --no-settings -t OcioRoles-2.5.py
import os
import struct
import sys
a = app1
here = os.getcwd()
name = os.path.join(here, 'OcioRoles-2.5.ntp')
# a first save sets [Project] to this directory
a.saveProjectAs(name)

# a 16x16 RGB PFM image of 0.18 (little-endian floats, bottom row first)
with open(os.path.join(here, 'OcioRoles-2.5.pfm'), 'wb') as f:
    f.write(b'PF\n16 16\n-1.0\n')
    f.write(struct.pack('<768f', *([0.18] * 768)))


def choose(node, param, option):
    """Chooses option in the colorspace menu param (as the user does), and prints the string that the plug-in sets."""
    menu = node.getParam(param + 'Index')
    options = [menu.getOption(i) for i in range(menu.getNumOptions())]
    if option not in options:
        print(node.getScriptName(), param, 'options:', options)
    menu.set(options.index(option))
    print(node.getScriptName(), param, option, '->', node.getParam(param).get())


def set_by_user(node, param):
    """A choice in the menu of the panel also marks the colorspace as the user's (GenericReader/GenericWriter
    changedParam(), with reason eChangeUserEdit), which a script's set() doesn't: otherwise the plug-in sets it from the
    file name again."""
    node.getParam(param + 'Set').set(True)


def rgb_output(write):
    """PFM files have 1 or 3 channels."""
    components = write.getParam('outputComponents')
    components.set([components.getOption(i) for i in range(components.getNumOptions())].index('RGB'))
    print(write.getScriptName(), 'outputComponents', components.getOption(components.get()))


constant = a.createNode('net.sf.openfx.ConstantPlugin')
constant.setScriptName('Constant1')
constant.getParam('extent').set('Size')
constant.getParam('size').set(16, 16)
constant.getParam('color').set(0.18, 0.18, 0.18, 1.)
cs1 = a.createNode('fr.inria.openfx.OCIOColorSpace')
cs1.setScriptName('OCIOColorSpace1')
cs1.connectInput(0, constant)
choose(cs1, 'ocioInputSpace', 'raw/Raw')
choose(cs1, 'ocioOutputSpace', 'linear/Linear')
write = a.createWriter('[Project]/out_#.pfm')
write.setScriptName('Write1')
write.connectInput(0, cs1)
choose(write, 'ocioOutputSpace', 'linear/Linear')
set_by_user(write, 'ocioOutputSpace')
rgb_output(write)

read = a.createReader('[Project]/OcioRoles-2.5.pfm')
read.setScriptName('Read1')
print('Read1 decoder', read.getParam('decodingPluginID').get() if read.getParam('decodingPluginID') else None)
choose(read, 'ocioInputSpace', 'raw/Raw')
set_by_user(read, 'ocioInputSpace')
write2 = a.createWriter('[Project]/read_#.pfm')
write2.setScriptName('Write2')
write2.connectInput(0, read)
choose(write2, 'ocioOutputSpace', 'linear/Linear')
set_by_user(write2, 'ocioOutputSpace')
rgb_output(write2)

cs2 = a.createNode('fr.inria.openfx.OCIOColorSpace')
cs2.setScriptName('OCIOColorSpace2')
choose(cs2, 'ocioInputSpace', 'input/lg10')
choose(cs2, 'ocioOutputSpace', 'input/lgf')
display = a.createNode('fr.inria.openfx.OCIODisplay')
display.setScriptName('OCIODisplay1')
choose(display, 'ocioInputSpace', 'raw/Non-Color')

cs3 = a.createNode('fr.inria.openfx.OCIOColorSpace')
cs3.setScriptName('OCIOColorSpace3')
nuke = os.path.join(os.path.dirname(os.path.dirname(os.environ['OCIO'])), 'nuke-default', 'config.ocio')
cs3.getParam('ocioConfigFile').set(nuke)
print('OCIOColorSpace3 ocioConfigFile', cs3.getParam('ocioConfigFile').get())
choose(cs3, 'ocioInputSpace', 'sRGB')
choose(cs3, 'ocioOutputSpace', 'linear')
print('saved:', a.saveProjectAs(name))
# quit without the clean-up: NatronRenderer 2.5 may crash on exit
sys.stdout.flush()
os._exit(0)
