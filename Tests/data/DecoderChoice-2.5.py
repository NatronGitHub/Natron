# Creates DecoderChoice-2.5.ntp, a project saved by Natron 2.5.0 whose Read and Write nodes have a decoder and an
# encoder chosen in their menu, the second entry after Default (ReadOIIO and WriteOIIO for .png files, whose default
# plug-ins were ReadPNG and WritePNG): Tests/ReadWriteDecoderChoice_Test.cpp loads it. The file names are relative to
# the project ([Project]/input.png and [Project]/output.png); input.png doesn't need to exist for the save.
# Run it with the official Natron 2.5.0 Linux release, from a directory whose path names no user or session, since the
# project saves the paths of the run in its environment variables (OCIO, Project):
#   mkdir -p /tmp/natron250/out && cp DecoderChoice-2.5.py /tmp/natron250/out/ && cd /tmp/natron250/out
#   /path/to/Natron-2.5.0/NatronRenderer --no-settings -t DecoderChoice-2.5.py </dev/null
# (the committed file was made with the release in /tmp/natron250/natron); then copy DecoderChoice-2.5.ntp here.
import os
import sys
a = app1
name = os.path.join(os.getcwd(), 'DecoderChoice-2.5.ntp')
# a first save sets [Project] to this directory
a.saveProjectAs(name)
read = a.createReader('[Project]/input.png')
read.setScriptName('Read1')
write = a.createWriter('[Project]/output.png')
write.setScriptName('Write1')
write.connectInput(0, read)
for node, menuName, idName in ((read, 'decodingPluginChoice', 'decodingPluginID'),
                               (write, 'encodingPluginChoice', 'encodingPluginID')):
    menu = node.getParam(menuName)
    print(menuName, 'options:', menu.getOptions())
    menu.set(2)
    print(menuName, 'chosen:', menu.getOption(menu.get()), idName + ':', node.getParam(idName).get())
print('saved:', a.saveProjectAs(name))
# quit without the clean-up: NatronRenderer 2.5 may crash on exit
sys.stdout.flush()
os._exit(0)
