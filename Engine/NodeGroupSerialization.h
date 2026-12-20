/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2027 The Natron developers
 * (C) 2013-2018 INRIA and Alexandre Gauthier-Foichat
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

#ifndef NODEGROUPSERIALIZATION_H
#define NODEGROUPSERIALIZATION_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#if !defined(Q_MOC_RUN) && !defined(SBK_RUN)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
// /opt/local/include/boost/serialization/smart_cast.hpp:254:25: warning: unused parameter 'u' [-Wunused-parameter]
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/list.hpp>
#include <boost/serialization/split_member.hpp>
#include <boost/serialization/version.hpp>
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on
#endif

CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCoreApplication>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/NodeSerialization.h"
#include "Engine/KnobSerialization.h"
#include "Engine/EngineFwd.h"


#define NODE_COLLECTION_SERIALIZATION_VERSION 1

#define NODE_GROUP_SERIALIZATION_VERSION 1

NATRON_NAMESPACE_ENTER

/**
 * @brief A node of a project file whose plug-in is missing or unsupported on this machine: it was loaded as a
 * placeholder (see PlaceholderNode), which the load then keeps or deletes (see MissingPluginsActionEnum).
 **/
struct MissingPluginNode
{
    NodeWPtr placeholder; // null if the placeholder could not be created either
    std::string name; // the fully qualified name of the node
    std::string pluginID;
    int pluginMajorVersion = -1;
    int pluginMinorVersion = -1;
    QString reason; // see PlaceholderNode::getMissingPluginReason()

    /**
     * @brief The list of these nodes for the user, one per line: name, plug-in and reason.
     **/
    static QString describe(const std::list<MissingPluginNode>& nodes);
};

/**
 * @brief A PyPlug node of a project file whose saved version is not the installed one, or which is not installed
 * (#2950). A project saved by Natron 2.6 or later loads such a node from the Group that it saved, with its saved
 * version; an older project, which didn't save the whole Group, uses the installed version, as Natron 2.5 did.
 **/
struct PyPlugVersionNode
{
    std::string name; // the fully qualified name of the node
    std::string pyPlugID;
    int savedVersion = -1;
    int installedVersion = -1; // -1: not installed, or its script can't be imported
    bool loadedFromProject = false; // the Group saved in the project, with savedVersion; else the installed script
    // the script of a Python project asked for savedVersion, which is not installed: createNode() made installedVersion
    bool askedByPythonScript = false;

    /**
     * @brief The list of these nodes for the user, one per line: name, PyPlug, versions, and the one used.
     **/
    static QString describe(const std::list<PyPlugVersionNode>& nodes);

    /**
     * @brief The message of a project load that lists these nodes, for the Script Editor (the output of NatronRenderer).
     **/
    static QString scriptEditorReport(const std::list<PyPlugVersionNode>& nodes);
};

/**
 * @brief What restoring the nodes of a project file reported (see NodeCollectionSerialization::restoreFromSerialization()).
 **/
struct NodesRestoreStatus
{
    // The error log has messages for the user: errors, or warnings where nothing is lost
    // (e.g. a node created with another major version of its plug-in).
    bool showErrorLog = false;
    // Something in the file was not restored (a node that could not be created, an input connection,
    // a link to a master node, the PyPlug of a node): the project would be saved without it. It always comes with showErrorLog.
    bool dataLost = false;
    // The nodes whose plug-in is missing or unsupported, loaded as placeholders, in the order of the file.
    std::list<MissingPluginNode> missingPlugins;
    // The PyPlug nodes whose saved version is not the installed one, or which are not installed, in the order of the file.
    std::list<PyPlugVersionNode> pyPlugVersions;

    NodesRestoreStatus& operator|=(const NodesRestoreStatus& other)
    {
        showErrorLog = showErrorLog || other.showErrorLog;
        dataLost = dataLost || other.dataLost;
        missingPlugins.insert( missingPlugins.end(), other.missingPlugins.begin(), other.missingPlugins.end() );
        pyPlugVersions.insert( pyPlugVersions.end(), other.pyPlugVersions.begin(), other.pyPlugVersions.end() );

        return *this;
    }
};

class NodeCollectionSerialization
{
    Q_DECLARE_TR_FUNCTIONS(NodeCollection)

private:
    std::list<NodeSerializationPtr> _serializedNodes;

public:

    NodeCollectionSerialization()
    {
    }

    virtual ~NodeCollectionSerialization()
    {
        _serializedNodes.clear();
    }

    void initialize(const NodeCollection& group);

    const std::list<NodeSerializationPtr> & getNodesSerialization() const
    {
        return _serializedNodes;
    }

    void addNodeSerialization(const NodeSerializationPtr& s)
    {
        _serializedNodes.push_back(s);
    }

    /**
     * @brief Restores serializedNodes in group. createNodes: create the nodes (the project, a Group). Otherwise the
     * nodes are those that the script of a PyPlug made in group (and in the Groups and PyPlugs inside it): each saved
     * node gives its saved state (parameters, Roto shapes, tracks, links and expressions) to the node of the same
     * script name, which the script made with the same plug-in and major version; another saved node is reported in
     * the error log, not created. The connections are the script's.
     * A PyPlug of a project saved by Natron 2.6 or later is made by its installed script only if the installed
     * version is the saved one, and so are those of the PyPlugs saved inside it; otherwise it is the Group saved in
     * the project, with the saved PyPlug ID and version (#2950). See PyPlugVersionNode.
     **/
    static NodesRestoreStatus restoreFromSerialization(const std::list<NodeSerializationPtr> & serializedNodes,
                                                       const NodeCollectionPtr& group,
                                                       bool createNodes) WARN_UNUSED_RETURN;

    /**
     * @brief Whether the installed script of the PyPlug that serialization saved (its PythonModule, not empty) makes
     * the node, rather than the nodes saved with it (#2950): its script is found and can be imported and, if the node's
     * archive has the whole Group (NodeSerialization::isSavedByNatron26OrLater(): saved by Natron 2.6 or later, a
     * project or a copy), its version is the saved one, and so are those of the PyPlugs saved inside it. Otherwise the
     * node is a Group with the saved nodes, which keeps its PyPlug ID and version (AppInstance::setSavedGroupPyPlug()).
     * installedID and installedVersion (if not null) get the installed PyPlug, or are left unchanged if it is not found
     * or its script can't be imported.
     **/
    static bool isMadeByInstalledScript(const NodeSerialization& serialization,
                                        std::string* installedID,
                                        int* installedVersion);

    /**
     * @brief The version of the installed PyPlug of the module savedModule (see findPyPlugScript()), or -1 if it is
     * not found, its script can't be imported, or it is another PyPlug than savedID (a script of the same file name).
     **/
    static int getInstalledPyPlugVersion(const std::string& savedModule, const std::string& savedID);

    /**
     * @brief The plug-in ID with which to create a copy of the node that serialization saved (a paste, a duplicate, a
     * clone, Ctrl+G), and whether the copy is made by its PyPlug's script (madeByScript), which then makes the nodes
     * inside it: they are not created from serialization. As for a project load, a PyPlug whose installed script
     * doesn't make it with the saved version is a Group with the saved nodes (isMadeByInstalledScript()); a copy made
     * by Natron 2.5, which didn't save the whole Group, is made by the installed version.
     **/
    static std::string getPluginIDForCopy(const NodeSerialization& serialization,
                                          bool* madeByScript);

    /**
     * @brief Whether node, which the script of a PyPlug made, gets the values saved for the node of its name
     * (saved): the script made it with the saved plug-in, savedPluginID (the saved plug-in ID; for a copy,
     * getPluginIDForCopy()),
     * and, unless it is a PyPlug (whose version is checked on its own), with the saved major version (#2488). A node
     * made with another plug-in or major version keeps the script's values, expressions and links.
     **/
    static bool isScriptNodeOfSavedPlugin(const Node& node,
                                          const NodeSerialization& saved,
                                          const std::string& savedPluginID);

    /**
     * @brief The script (.py) of the PyPlug that a project saved as savedModule (a path, or a file name, with or
     * without the .py extension), or an empty string if none is found. In order: the PyPlug registered by this
     * Natron whose script has that file name, so that a path of the machine that saved the project, e.g. another
     * Natron's older PyPlug, doesn't win over the PyPlugs of this Natron (#1920); the saved path, if it is absolute and
     * exists; the first file of that name in the PyPlug search paths, recursively (#1645).
     */
    static QString findPyPlugScript(const std::string& savedModule) WARN_UNUSED_RETURN;

    /**
     * @brief The file name of the script path, after its last / or \ (a path saved on Windows may use backslashes).
     */
    static QString pyPlugFileName(const QString& path) WARN_UNUSED_RETURN;

private:

    friend class ::boost::serialization::access;
    template<class Archive>
    void save(Archive & ar,
              const unsigned int /*version*/) const
    {
        int nodesCount = (int)_serializedNodes.size();
        ar & ::boost::serialization::make_nvp("NodesCount", nodesCount);

        for (std::list<NodeSerializationPtr>::const_iterator it = _serializedNodes.begin();
             it != _serializedNodes.end();
             ++it) {
            ar & ::boost::serialization::make_nvp("item", **it);
        }
    }

    template<class Archive>
    void load(Archive & ar,
              const unsigned int /*version*/)
    {
        int nodesCount;
        ar & ::boost::serialization::make_nvp("NodesCount", nodesCount);

        for (int i = 0; i < nodesCount; ++i) {
            NodeSerializationPtr s = std::make_shared<NodeSerialization>();
            ar & ::boost::serialization::make_nvp("item", *s);
            _serializedNodes.push_back(s);
        }
    }

    BOOST_SERIALIZATION_SPLIT_MEMBER()
};

NATRON_NAMESPACE_EXIT

BOOST_CLASS_VERSION(NATRON_NAMESPACE::NodeCollectionSerialization, NODE_COLLECTION_SERIALIZATION_VERSION)


#endif // NODEGROUPSERIALIZATION_H
