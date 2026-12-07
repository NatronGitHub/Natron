/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

    NodesRestoreStatus& operator|=(const NodesRestoreStatus& other)
    {
        showErrorLog = showErrorLog || other.showErrorLog;
        dataLost = dataLost || other.dataLost;
        missingPlugins.insert( missingPlugins.end(), other.missingPlugins.begin(), other.missingPlugins.end() );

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
     **/
    static NodesRestoreStatus restoreFromSerialization(const std::list<NodeSerializationPtr> & serializedNodes,
                                                       const NodeCollectionPtr& group,
                                                       bool createNodes,
                                                       std::map<std::string, bool>* moduleUpdatesProcessed) WARN_UNUSED_RETURN;

    /**
     * @brief The script (.py) of the PyPlug that a project saved as savedModule (a path, or a file name, with or
     * without the .py extension), or an empty string if none is found. In order: the PyPlug registered by this
     * Natron whose script has that file name, so that a path of the machine that saved the project, e.g. another
     * Natron's older PyPlug, doesn't win over the PyPlugs of this Natron (#1920); the saved path, if it is absolute and
     * exists; the first file of that name in the PyPlug search paths, recursively (#1645).
     */
    static QString findPyPlugScript(const std::string& savedModule) WARN_UNUSED_RETURN;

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
