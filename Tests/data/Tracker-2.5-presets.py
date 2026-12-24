"""Makes Tracker-2.5.nps, the presets of a Tracker as Natron 2.5.0 exported them, from Callbacks-2.5-clipboard.xml.

Callbacks-2.5-clipboard.xml is a node clipboard saved by the official Natron 2.5.0 release (Callbacks-2.5-gui.py),
with a Tracker of version 1 and two tracks. Natron 2.5.0 wrote a presets file (NodeSettingsPanel::
onExportPresetsActionTriggered()) as an XML archive with NodesCount and the node, a NodeSerialization made with
serializeInputs false (NodeGui::serializeInternal()), and a clipboard with the same NodeSerialization of each node,
with its inputs (NodeGraphPrivate.cpp). The Tracker of the clipboard has no inputs, so its Node element is the one of
its presets, except that boost::serialization gives the class information (class_id, tracking_level, version) on the
first object of each class in the archive: in the clipboard, the Group before the Tracker has it for the classes of
the knobs. This script copies the Tracker's Node element and puts the class information on the first object of each
class, numbered in the order of the presets file. Run it from this directory: python3 Tracker-2.5-presets.py
"""
import re

# the classes of the Tracker's objects, in their order of first appearance, with their element and its depth under
# the Node (1: a knob, 2: a value of a knob), and the versions that Natron 2.5.0 saved (those of the clipboard)
CLASSES = [
    ("item", 1, 14),  # KnobSerialization
    ("item", 2, 7),  # ValueSerialization
    ("StringsAnimation", 2, 0),
    ("Inputs_map", 1, 0),
    ("TrackerContext", 1, 1),  # TrackerContextSerialization
    ("Item", 2, 2),  # TrackSerialization
    ("UserComponents", 1, 0),
]


def tracker_node(lines):
    """The lines of the Node element of the Tracker in the clipboard, one tab less deep."""
    start = next(i for i, line in enumerate(lines)
                 if line == "\t<Node>\n" and "fr.inria.built-in.Tracker" in lines[i + 3])
    end = lines.index("\t</Node>\n", start)
    return [line[1:] for line in lines[start:end + 1]]


def main():
    with open("Callbacks-2.5-clipboard.xml", encoding="utf-8") as f:
        lines = f.readlines()
    node = tracker_node(lines)
    node[0] = '<Node class_id="0" tracking_level="0" version="15">\n'
    for class_id, (tag, depth, version) in enumerate(CLASSES, start=1):
        pattern = re.compile("^%s<%s( [^>]*)?>$" % ("\t" * depth, tag))
        i = next(i for i, line in enumerate(node) if pattern.match(line.rstrip("\n")))
        node[i] = '%s<%s class_id="%d" tracking_level="0" version="%d">\n' % ("\t" * depth, tag, class_id, version)
    with open("Tracker-2.5.nps", "w", encoding="utf-8") as f:
        f.writelines(lines[:3])  # the XML declaration, the DOCTYPE and the boost_serialization element
        f.write("<NodesCount>1</NodesCount>\n")
        f.writelines(node)
        f.write("</boost_serialization>\n")


if __name__ == "__main__":
    main()
