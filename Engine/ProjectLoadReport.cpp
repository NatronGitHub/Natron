/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 *
 * Natron is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; either version 2 of the License, or
 * (at your option) any later version.
 *
 * Natron is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
 * ***** END LICENSE BLOCK ***** */

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "ProjectLoadReport.h"

#include <iterator>
#include <stdexcept>
#include <vector>

#include <QCoreApplication>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/WriteNode.h"

NATRON_NAMESPACE_ENTER

NodePtr
embeddedReaderOrWriter(const Node& node)
{
    if ( const ReadNode * isRead = dynamic_cast<const ReadNode * >( node.getEffectInstance().get() ) ) {
        return isRead->getEmbeddedReader();
    } else if ( const WriteNode * isWrite = dynamic_cast<const WriteNode * >( node.getEffectInstance().get() ) ) {
        return isWrite->getEmbeddedWriter();
    }

    return NodePtr();
}

namespace {
// The labels of the groups that have node, from the project's
QStringList
groupLabels(const Node& node)
{
    QStringList groups;

    for (NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( node.getGroup() ); group && group->getNode();
         group = std::dynamic_pointer_cast<NodeGroup>( group->getNode()->getGroup() ) ) {
        groups.push_front( QString::fromUtf8( group->getNode()->getLabel().c_str() ) );
    }

    return groups;
}

// The label of node, followed by the labels of the groups that have it ("Blur1 in Group1 > Group2")
QString
labelledName(const Node& node)
{
    const QString label = QString::fromUtf8( node.getLabel().c_str() );
    const QStringList groups = groupLabels(node);

    return groups.empty() ? label : QCoreApplication::translate("Project", "%1 in %2").arg( label, groups.join( QString::fromUtf8(" > ") ) );
}
} // anonymous namespace

QString
searchableNodeName(const NodeCollection& project,
                   const std::string& fullName)
{
    const NodePtr node = project.getNodeByFullySpecifiedName(fullName);
    const QString qualified = QString::fromUtf8( fullName.c_str() );

    if (!node) {
        return qualified;
    }
    // the outermost PyPlug that has the node: the user changes the node through it, which Find finds
    NodePtr pyPlug;
    for (NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( node->getGroup() ); group && group->getNode();
         group = std::dynamic_pointer_cast<NodeGroup>( group->getNode()->getGroup() ) ) {
        if ( group->getNode()->isPyPlug() ) {
            pyPlug = group->getNode();
        }
    }
    const QString label = QString::fromUtf8( node->getLabel().c_str() );
    QString name = pyPlug ? QCoreApplication::translate("Project", "%1 in the PyPlug %2").arg( label, labelledName(*pyPlug) )
                   : labelledName(*node);
    // one script name, the node's, when the labels are not the script names
    QStringList labels = groupLabels(*node);
    labels.push_back(label);
    if ( labels.join( QLatin1Char('.') ) != qualified ) {
        name = QCoreApplication::translate("Project", "%1, script name %2").arg(name, qualified);
    }

    return name;
}

QString
pluginForUser(const std::string& pluginID,
              int major)
{
    const QString id = QString::fromUtf8( pluginID.c_str() );
    QString label;

    try {
        // the label that the menus show
        if ( const Plugin * plugin = appPTR->getPluginBinary(id, major, -1, false) ) {
            label = plugin->getLabelWithoutSuffix();
        }
    } catch (const std::exception&) {
        // not installed (a PyPlug saved in the project): its ID only
    }
    if ( label.isEmpty() || (label == id) ) {
        return id;
    }

    return label + QString::fromUtf8(", ") + id;
}

QString
describeNewerMajorNode(const NewerMajorNode& node,
                       const QString& nodeName,
                       const QString& plugin)
{
    return QCoreApplication::translate("Project", "%1 (%2): version %3; version %4 is installed.")
           .arg(nodeName, plugin).arg(node.major).arg(node.newestMajor);
}

QString
describePyPlugVersionNode(const PyPlugVersionNode& node,
                          const QString& nodeName,
                          const QString& pyPlug)
{
    if (node.askedByPythonScript) {
        return QCoreApplication::translate("NodeCollection", "%1 (%2): uses the installed version %3; the project's Python script asks for version %4, which is not installed.")
               .arg(nodeName, pyPlug).arg(node.installedVersion).arg(node.savedVersion);
    } else if (!node.loadedFromProject) {
        return QCoreApplication::translate("NodeCollection", "%1 (%2): uses the installed version %3; the project, saved by a Natron older than 2.6, has version %4.")
               .arg(nodeName, pyPlug).arg(node.installedVersion).arg(node.savedVersion);
    } else if (node.installedVersion < 0) {
        return QCoreApplication::translate("NodeCollection", "%1 (%2): uses version %3, saved in the project; the PyPlug is not installed or can't be imported.")
               .arg(nodeName, pyPlug).arg(node.savedVersion);
    }

    return QCoreApplication::translate("NodeCollection", "%1 (%2): uses version %3, saved in the project; version %4 is installed.")
           .arg(nodeName, pyPlug).arg(node.savedVersion).arg(node.installedVersion);
}

namespace {
// The OpenColorIO parameters (kOcioNameParams): the plug-in shows and enables the menu when it has the name, and the
// string parameter instead when it doesn't (GenericOCIO::colorspaceCheck(), OCIODisplayPlugin::displayCheck() and
// viewCheck()). When the configuration doesn't load (no file, a file that OpenColorIO can't read or parse),
// GenericOCIO disables both parameters of the color spaces (GenericOCIO::loadConfig(); the constructor also hides the
// menus, and the string parameters keep the visibility that the project saved), while OCIODisplay shows and enables
// the string parameters of the display and the view (OCIODisplayPlugin::showStringParams()). GenericOCIO also disables
// both parameters of the unused output color space of a writer whose output is ACES2065-1, and Natron disables a
// parameter linked to another one (KnobHelper::slaveTo()). So a name is missing when its string parameter is shown and
// enabled (or linked) and its menu is not; and a node has no configuration when none of its color space parameters
// has an enabled string parameter or menu (none of its name parameters, for a node without color spaces). The
// configuration may be a file or a built-in one (ocio://default): Natron doesn't read it.

// A parameter that names a color space (display, view) of the configuration of its node
struct OcioNameParam
{
    std::string name; // e.g. ocioInputSpace
    std::string label;
    std::string value;
};

// A node whose OpenColorIO names are not in its configuration, or that has no configuration
struct MissingOcioNameNode
{
    std::string name; // the fully qualified name of the node (the Read or Write node, for its decoder or encoder)
    std::string pluginID; // of the decoder or encoder of a Read or Write node
    int major = -1;
    std::string configFile; // the configuration file of the node (its ocioConfigFile parameter), canonicalized
    bool noConfig = false; // configFile doesn't load: every name parameter is listed
    std::string display; // the display of an OCIODisplay node, whose views its view must be one of
    std::vector<OcioNameParam> params;
};

// Whether the plug-in shows the menu of a name of kOcioNameParams
bool
isOcioMenuShown(const KnobI& menu)
{
    return menu.isEnabled(0) && !menu.getIsSecret();
}

// Whether the plug-in shows the string of a name of kOcioNameParams (Natron disables a linked parameter)
bool
isOcioStringShown(const KnobI& str)
{
    return ( str.isEnabled(0) || str.getMaster(0).second ) && !str.getIsSecret();
}

std::string
stringValue(const KnobIPtr& knob)
{
    KnobStringBase* isString = dynamic_cast<KnobStringBase*>( knob.get() );

    return isString ? isString->getValue() : std::string();
}

// The knob of the holders, the first that has it, NULL if none
KnobIPtr
knobOf(const std::vector<const Node*>& holders,
       const char* name)
{
    for (const Node * holder : holders) {
        if ( KnobIPtr knob = holder->getKnobByName(name) ) {
            return knob;
        }
    }

    return KnobIPtr();
}

// The OpenColorIO parameters of node, named name, whose name is not in the configuration of the node, in missing.
// The parameters of the decoder (encoder) of a Read (Write) node are checked once, with the plug-in of the decoder
// (encoder), whether the Read (Write) node or its decoder (encoder) has them.
void
appendIfMissingOcioNames(const Node& node,
                         const std::string& name,
                         std::list<MissingOcioNameNode>* missing)
{
    const NodePtr embedded = embeddedReaderOrWriter(node);
    std::vector<const Node*> holders;

    if (embedded) {
        holders.push_back( embedded.get() );
    }
    holders.push_back(&node);
    const KnobIPtr configFile = knobOf(holders, kOcioParamConfigFile);
    if (!configFile) {
        return;
    }
    MissingOcioNameNode found;
    found.name = name;
    found.pluginID = holders.front()->getPluginID();
    found.major = holders.front()->getMajorVersion();
    // as the plug-in reads it: [OCIO]/config.ocio is the configuration of the OCIO environment variable
    found.configFile = stringValue(configFile);
    if ( const AppInstancePtr app = node.getApp() ) {
        app->getProject()->canonicalizePath(found.configFile);
    }
    bool hasColorspace = false; // the node has color space parameters, which say whether it has a configuration
    bool enabled = false; // a name parameter (a color space one, if the node has any) is enabled: it has a configuration
    std::vector<OcioNameParam> all; // the names of the node, if it has no configuration
    for (std::size_t i = 0; i < std::size(kOcioNameParams); ++i) {
        const KnobIPtr str = knobOf(holders, kOcioNameParams[i][0]);
        const KnobIPtr menu = knobOf(holders, kOcioNameParams[i][1]);
        if ( !str || !menu || !dynamic_cast<KnobStringBase *>( str.get() ) || !dynamic_cast<KnobChoice *>( menu.get() ) ) {
            continue;
        }
        OcioNameParam param;
        param.name = kOcioNameParams[i][0];
        param.label = str->getLabel();
        param.value = stringValue(str);
        all.push_back(param);
        if (param.name == kOcioParamDisplay) {
            found.display = param.value;
        }
        const bool isColorspace = i < kOcioColorspaceParamCount;
        const bool menuShown = isOcioMenuShown(*menu);
        const bool strShown = isOcioStringShown(*str);
        hasColorspace = hasColorspace || isColorspace; // (the color spaces come first)
        if ( (menuShown || strShown) && (isColorspace || !hasColorspace) ) {
            enabled = true;
        }
        if ( strShown && !menuShown ) {
            // not in the configuration
            found.params.push_back(param);
        }
    }
    if (!enabled) {
        found.noConfig = true;
        found.params.swap(all);
    }
    if ( !found.params.empty() ) {
        missing->push_back(found);
    }
}

// The nodes of collection, and of its Groups and PyPlugs, whose OpenColorIO names are not in their configuration, in
// missing, in the order of the nodes; not the nodes inside a group whose graph the user can't open (a Write node: its
// encoder is checked with it, see appendIfMissingOcioNames()), nor the nodes out of the project
void
appendNodesWithMissingOcioNames(const NodeCollection& collection,
                                std::list<MissingOcioNameNode>* missing)
{
    for (const NodePtr& node : collection.getNodes()) {
        if ( !node->isPartOfProject() ) {
            // e.g. the decoder of a Read node, checked with it (the group of a node out of the project has it too)
            continue;
        }
        appendIfMissingOcioNames(*node, node->getFullyQualifiedName(), missing);
        // the nodes of a PyPlug too: they render with the configuration
        const NodeGroup* group = node->isEffectGroup();
        if ( group && group->isSubGraphUserVisible() ) {
            appendNodesWithMissingOcioNames(*group, missing);
        }
    }
}
} // anonymous namespace

bool
isOcioNameShownAsText(const KnobI& str,
                      const KnobI& menu)
{
    return isOcioStringShown(str) && !isOcioMenuShown(menu);
}

QStringList
missingOcioNamesReport(const NodeCollection& project)
{
    std::list<MissingOcioNameNode> missing;

    appendNodesWithMissingOcioNames(project, &missing);
    QStringList lines;
    for (const MissingOcioNameNode& node : missing) {
        const QString name = searchableNodeName(project, node.name);
        const QString plugin = pluginForUser(node.pluginID, node.major);
        const QString file = QString::fromUtf8( node.configFile.c_str() );
        QStringList params; // "Input Colorspace (ocioInputSpace) "sRGB"", for the nodes that have no configuration
        for (const OcioNameParam& param : node.params) {
            const QString paramName = QString::fromUtf8( param.label.c_str() ) + QString::fromUtf8(" (") +
                                      QString::fromUtf8( param.name.c_str() ) + QLatin1Char(')');
            const QString value = QString::fromUtf8( param.value.c_str() );
            if ( !node.noConfig && (param.name == kOcioParamView) && !node.display.empty() ) {
                // OCIODisplay shows its view as text also when it is a view of the configuration but not of the
                // display (OCIODisplayPlugin::viewCheck())
                lines.push_back( QCoreApplication::translate("Project", "%1 (%2): %3 is \"%4\", which is not a view of display \"%5\" in the OpenColorIO configuration %6.")
                                 .arg( name, plugin, paramName, value, QString::fromUtf8( node.display.c_str() ) ).arg(file) );
            } else if (!node.noConfig) {
                // one line per parameter
                lines.push_back( QCoreApplication::translate("Project", "%1 (%2): %3 is \"%4\", which is not in the OpenColorIO configuration %5.")
                                 .arg(name, plugin, paramName, value, file) );
            }
            params.push_back( QString::fromUtf8("%1 \"%2\"").arg(paramName, value) );
        }
        // one line per node
        if ( node.noConfig && file.isEmpty() ) {
            lines.push_back( QCoreApplication::translate("Project", "%1 (%2): no OpenColorIO configuration (no configuration file); %3.")
                             .arg( name, plugin, params.join( QString::fromUtf8(", ") ) ) );
        } else if (node.noConfig) {
            lines.push_back( QCoreApplication::translate("Project", "%1 (%2): no OpenColorIO configuration (\"%3\" doesn't load); %4.")
                             .arg( name, plugin, file, params.join( QString::fromUtf8(", ") ) ) );
        }
    }

    return lines;
}

NATRON_NAMESPACE_EXIT
