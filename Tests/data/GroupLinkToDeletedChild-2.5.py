# Creates GroupLinkToDeletedChild-2.5.ntp, the text project of Natron 2.5.0 that Tests/NodeGroup_Test.cpp loads
# (built-in nodes only): the Group Grp has a parameter that is an alias of a parameter of the node Kid inside it, and one
# linked to it, and Kid was deleted in the node graph before the save. Natron 2.5.0 keeps the links of the Group's
# parameters to a deleted node (it is kept for undo) and saves only the nodes that are not deleted: the file has both
# links, to a node that it doesn't have. A script can't delete a node as the node graph does (Effect.destroy() ends
# in the event loop, which NatronRenderer -t doesn't run), so this script saves the project with Kid, then removes Kid
# from the file, as the save after the deletion leaves it out. Run it with the official Natron 2.5.0 release, from
# this directory:
#   NatronRenderer --no-settings -t GroupLinkToDeletedChild-2.5.py
import os
import re

a = app1
g = a.createNode('fr.inria.built-in.Group')
g.setScriptName('Grp')
kid = a.createNode('fr.inria.built-in.Dot', -1, g)
kid.setScriptName('Kid')
v = kid.createDoubleParam('natronTestValue', 'Value')
kid.refreshUserParamsGUI()
alias = g.createDoubleParam('natronTestAlias', 'Alias')
v.setAsAlias(alias)
link = g.createDoubleParam('natronTestLink', 'Link')
link.slaveTo(v, 0, 0)
g.refreshUserParamsGUI()
v.setValue(0.3)
del v, alias, link, kid
path = os.path.join(os.getcwd(), 'GroupLinkToDeletedChild-2.5.ntp')
a.saveProjectAs(path)

with open(path, encoding='utf-8') as f:
    text = f.read()
# Kid, the third node in Grp (after its Output and Input nodes)
kid = re.search(r'\n\t\t\t<item>\n\t\t\t\t<Plugin_label>[^<]*</Plugin_label>\n\t\t\t\t<Plugin_script_name>Kid</Plugin_script_name>.*?\n\t\t\t</item>',
                text, re.S)
assert kid and text.count('<Children>3</Children>') == 1
text = text[:kid.start()] + text[kid.end():]
text = text.replace('<Children>3</Children>', '<Children>2</Children>')
with open(path, 'w', encoding='utf-8') as f:
    f.write(text)
