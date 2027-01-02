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

#ifndef NODESERIALIZATION_H
#define NODESERIALIZATION_H

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <stdexcept>

#if !defined(Q_MOC_RUN) && !defined(SBK_RUN)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
GCC_DIAG_OFF(sign-compare)
// /opt/local/include/boost/serialization/smart_cast.hpp:254:25: warning: unused parameter 'u' [-Wunused-parameter]
#include <boost/archive/xml_iarchive.hpp>
#include <boost/archive/xml_oarchive.hpp>
#include <boost/serialization/vector.hpp>
#include <boost/serialization/list.hpp>
#include <boost/serialization/version.hpp>
GCC_DIAG_ON(sign-compare)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on
#endif

#include "Engine/KnobSerialization.h"
#include "Engine/TrackerSerialization.h"
#include "Engine/RotoContextSerialization.h"
#include "Engine/ImageParamsSerialization.h"
#include "Engine/AppManager.h"
#include "Engine/EngineFwd.h"


#define NODE_SERIALIZATION_V_INTRODUCES_ROTO 2
#define NODE_SERIALIZATION_INTRODUCES_MULTI_INSTANCE 3
#define NODE_SERIALIZATION_INTRODUCES_USER_KNOBS 4
#define NODE_SERIALIZATION_INTRODUCES_GROUPS 5
#define NODE_SERIALIZATION_EMBEDS_MULTI_INSTANCE_CHILDREN 6
#define NODE_SERIALIZATION_INTRODUCES_SCRIPT_NAME 7
#define NODE_SERIALIZATION_INTRODUCES_PYTHON_MODULE 8
#define NODE_SERIALIZATION_CHANGE_INPUTS_SERIALIZATION 9
#define NODE_SERIALIZATION_INTRODUCES_USER_COMPONENTS 10
#define NODE_SERIALIZATION_INTRODUCES_PYTHON_MODULE_VERSION 11
#define NODE_SERIALIZATION_INTRODUCES_CACHE_ID 12
#define NODE_SERIALIZATION_SERIALIZE_PYTHON_MODULE_ALWAYS 13
#define NODE_SERIALIZATION_SERIALIZE_PAGE_INDEX 14
#define NODE_SERIALIZATION_INTRODUCES_TRACKER_CONTEXT 15
// The changes since Natron 2.5, which saved version 15, in one version, since no release saved the versions between
// (a version that no release saved changes in place): the PyPlug ID, version, label... of a PyPlug converted to a Group
// (#1754), and whether the Group of a PyPlug node is editable (SubGraphEditable, #2865)
#define NODE_SERIALIZATION_NATRON26 16
#define NODE_SERIALIZATION_CURRENT_VERSION NODE_SERIALIZATION_NATRON26

NATRON_NAMESPACE_ENTER

class NodeSerialization
{
public:

    typedef std::list<KnobSerializationPtr> KnobValues;

    ///Used to serialize
    explicit NodeSerialization(const NodePtr & n,
                               bool serializeInputs = true);

    ////Used to deserialize
    NodeSerialization()
        : _isNull(true)
        , _nbKnobs(0)
        , _knobsValues()
        , _knobsAge(0)
        , _knobsAgeIsUniqueToSession(false)
        , _nodeLabel()
        , _nodeScriptName()
        , _cacheID()
        , _pluginID()
        , _pluginMajorVersion(-1)
        , _pluginMinorVersion(-1)
        , _hasRotoContext(false)
        , _hasTrackerContext(false)
        , _node()
        , _pythonModuleVersion(0)
        , _convertedPyPlugID()
        , _convertedPyPlugVersion(0)
        , _subGraphEditable(true)
        , _archiveVersion(NODE_SERIALIZATION_CURRENT_VERSION)
    {
    }

    // A Viewer that a script creates without a GUI (see NodeCollection::createViewerWithoutGui()): its plug-in,
    // its name and label, no parameters and no inputs
    NodeSerialization(const std::string& pluginID,
                      int pluginMajorVersion,
                      int pluginMinorVersion,
                      const std::string& scriptName)
        : NodeSerialization()
    {
        _isNull = false;
        _pluginID = pluginID;
        _pluginMajorVersion = pluginMajorVersion;
        _pluginMinorVersion = pluginMinorVersion;
        _nodeLabel = scriptName;
        _nodeScriptName = scriptName;
    }

    ~NodeSerialization()
    {
        _knobsValues.clear(); _inputs.clear();
    }

    const KnobValues & getKnobsValues() const
    {
        return _knobsValues;
    }

    // Adds the values of a knob that the serialization doesn't have (e.g. a knob at its default value, which is not
    // saved: makeDetachedNodeSerialization())
    void addKnobValues(const KnobSerializationPtr& knob)
    {
        _knobsValues.push_back(knob);
        _nbKnobs = (int)_knobsValues.size();
    }

    // Removes the values of the knob named name, if the serialization has them (e.g. a parameter that another version
    // of the plug-in declares with another type: Engine/NodeUpgrade.cpp)
    void removeKnobValues(const std::string& name)
    {
        _knobsValues.remove_if([&name](const KnobSerializationPtr & knob) { return knob->getName() == name; });
        _nbKnobs = (int)_knobsValues.size();
    }

    // The values, the user pages and the child nodes become copies (KnobSerialization::clone()), which can be changed
    // without changing the serialization this one was copied from (see PlaceholderNode::refreshLinksAndExpressions())
    void copyKnobSerializations();

    // While SOURCE_DATE_EPOCH is set (Project::getSourceDateEpoch()), the knobs age that a project file saves for a
    // node that changed in this session, whose age is random (#1124): a digest of what the file saves of the node, its
    // child nodes first, which have theirs, so that the same project saved twice, in two sessions, gives the same file
    // (#3111). A node that the project loaded and that didn't change keeps the saved age.
    // The values are those of the knobs when the node was serialized, the save's (Node::serialize()): a value that a
    // render queues after that moment (from another thread) is in neither the age nor the file
    void setKnobsAgesFromContents();

    // The knobs age and the cache ID that a project file saves (ProjectSerialization::initialize(), while
    // SOURCE_DATE_EPOCH is set)
    void setKnobsAge(U64 age)
    {
        _knobsAge = age;
    }

    void setCacheID(const std::string& cacheID)
    {
        _cacheID = cacheID;
    }

    // Whether a value of the knob was saved. A knob that has no modifications is not saved, nor
    // knobs that did not exist in the Natron version that saved the project.
    bool hasKnob(const std::string& knobName) const;

    const std::string & getNodeLabel() const
    {
        return _nodeLabel;
    }

    void setNodeLabel(const std::string& s)
    {
        _nodeLabel = s;
    }

    const std::string & getNodeScriptName() const
    {
        return _nodeScriptName;
    }

    void setNodeScriptName(const std::string &s)
    {
        _nodeScriptName = s;
    }

    const std::string & getCacheID() const
    {
        return _cacheID;
    }

    const std::string & getPluginID() const
    {
        return _pluginID;
    }

    const std::string& getPythonModule() const
    {
        return _pythonModule;
    }

    unsigned int getPythonModuleVersion() const
    {
        return _pythonModuleVersion;
    }

    // A PyPlug converted to a Group: the ID, version, label, grouping ("A/B"), description and icon file of the PyPlug,
    // which Export as PyPlug proposes. Empty and 0 for another node, and in the projects saved before Natron 2.6.
    const std::string& getConvertedPyPlugLabel() const { return _convertedPyPlugLabel; }
    const std::string& getConvertedPyPlugGrouping() const { return _convertedPyPlugGrouping; }
    const std::string& getConvertedPyPlugDescription() const { return _convertedPyPlugDescription; }
    const std::string& getConvertedPyPlugIconFilePath() const { return _convertedPyPlugIconFilePath; }

    const std::string& getConvertedPyPlugID() const
    {
        return _convertedPyPlugID;
    }

    unsigned int getConvertedPyPlugVersion() const
    {
        return _convertedPyPlugVersion;
    }

    // Whether the graph of a PyPlug node can be edited: false if its script hid the lock of its graph
    // (NodeGroup::setSubGraphEditable()). Saved for the PyPlug nodes only; true for the other nodes, and in the projects
    // saved before Natron 2.6.
    bool isSubGraphEditable() const
    {
        return _subGraphEditable;
    }

    // Whether this node was saved by Natron 2.6 or later (in a project or a copy, the clipboard included), which saves
    // the whole Group of a PyPlug node: Natron 2.5 saved the PyPlug node's own parameters only (#2993). True for a node
    // of this Natron.
    bool isSavedByNatron26OrLater() const
    {
        return _archiveVersion >= NODE_SERIALIZATION_NATRON26;
    }

    const std::vector<std::string> & getOldInputs() const
    {
        return _oldInputs;
    }

    const std::map<std::string, std::string>& getInputs() const
    {
        return _inputs;
    }

    // the names the inputs have now (see NodeCollection::getViewersWithoutGui())
    void setInputs(const std::map<std::string, std::string>& inputs)
    {
        _inputs = inputs;
    }

    // the inputs of a file of Natron 1, replaced by setInputs() (see NodeCollection::addViewerWithoutGui() and
    // NodeCollection::setViewerWithoutGui())
    void clearOldInputs()
    {
        _oldInputs.clear();
    }

    // Without the values of the knobs (see NodeCollection::addViewerWithoutGui())
    void clearKnobsValues()
    {
        _knobsValues.clear();
        _nbKnobs = 0;
    }

    int getPluginMajorVersion() const
    {
        return _pluginMajorVersion;
    }

    int getPluginMinorVersion() const
    {
        return _pluginMinorVersion;
    }

    bool isNull() const
    {
        return _isNull;
    }

    U64 getKnobsAge() const
    {
        return _knobsAge;
    }

    const std::string & getMasterNodeName() const
    {
        return _masterNodeName;
    }

    NodePtr getNode() const
    {
        return _node;
    }

    bool hasRotoContext() const
    {
        return _hasRotoContext;
    }

    const RotoContextSerialization & getRotoContext() const
    {
        return _rotoContext;
    }

    bool hasTrackerContext() const
    {
        return _hasTrackerContext;
    }

    const TrackerContextSerialization& getTrackerContext() const
    {
        return _trackerContext;
    }

    const std::string & getMultiInstanceParentName() const
    {
        return _multiInstanceParentName;
    }

    const std::list<std::string>& getPagesOrdered() const
    {
        return _pagesIndexes;
    }

    const std::list<GroupKnobSerializationPtr>& getUserPages() const
    {
        return _userPages;
    }

    const std::list<NodeSerializationPtr>& getNodesCollection() const
    {
        return _children;
    }

    const std::list<ImagePlaneDesc>& getUserCreatedComponents() const
    {
        return _userComponents;
    }

private:

    bool _isNull;
    int _nbKnobs;
    KnobValues _knobsValues;
    U64 _knobsAge;
    bool _knobsAgeIsUniqueToSession; // the age was drawn in this session (Node::getKnobsAge()); not saved
    std::string _nodeLabel, _nodeScriptName, _cacheID;
    std::string _pluginID;
    int _pluginMajorVersion;
    int _pluginMinorVersion;
    std::string _masterNodeName;
    std::map<std::string, std::string> _inputs;
    std::vector<std::string> _oldInputs;
    bool _hasRotoContext;
    RotoContextSerialization _rotoContext;
    bool _hasTrackerContext;
    TrackerContextSerialization _trackerContext;
    NodePtr _node;
    std::string _multiInstanceParentName;
    std::list<GroupKnobSerializationPtr> _userPages;
    std::list<std::string> _pagesIndexes;

    ///If this node is a group or a multi-instance, this is the children
    std::list<NodeSerializationPtr> _children;
    std::string _pythonModule;
    unsigned int _pythonModuleVersion;
    std::string _convertedPyPlugID;
    unsigned int _convertedPyPlugVersion;
    bool _subGraphEditable;
    unsigned int _archiveVersion; // the version of the class in the archive that load() read (not saved)
    std::string _convertedPyPlugLabel;
    std::string _convertedPyPlugGrouping; // "A/B"
    std::string _convertedPyPlugDescription;
    std::string _convertedPyPlugIconFilePath;
    std::list<ImagePlaneDesc> _userComponents;

    friend class ::boost::serialization::access;
    template<class Archive>
    void save(Archive & ar,
              const unsigned int /*version*/) const
    {
        ar & ::boost::serialization::make_nvp("Plugin_label", _nodeLabel);
        ar & ::boost::serialization::make_nvp("Plugin_script_name", _nodeScriptName);
        ar & ::boost::serialization::make_nvp("Plugin_id", _pluginID);
        ar & ::boost::serialization::make_nvp("PythonModule", _pythonModule);
        ar & ::boost::serialization::make_nvp("PythonModuleVersion", _pythonModuleVersion);
        ar & ::boost::serialization::make_nvp("Plugin_major_version", _pluginMajorVersion);
        ar & ::boost::serialization::make_nvp("Plugin_minor_version", _pluginMinorVersion);
        ar & ::boost::serialization::make_nvp("KnobsCount", _nbKnobs);

        for (KnobValues::const_iterator it = _knobsValues.begin(); it != _knobsValues.end(); ++it) {
            ar & ::boost::serialization::make_nvp( "item", *(*it) );
        }
        ar & ::boost::serialization::make_nvp("Inputs_map", _inputs);
        ar & ::boost::serialization::make_nvp("KnobsAge", _knobsAge);
        ar & ::boost::serialization::make_nvp("MasterNode", _masterNodeName);
        ar & ::boost::serialization::make_nvp("HasRotoContext", _hasRotoContext);
        if (_hasRotoContext) {
            ar & ::boost::serialization::make_nvp("RotoContext", _rotoContext);
        }

        ar & ::boost::serialization::make_nvp("HasTrackerContext", _hasTrackerContext);
        if (_hasTrackerContext) {
            ar & ::boost::serialization::make_nvp("TrackerContext", _trackerContext);
        }

        ar & ::boost::serialization::make_nvp("MultiInstanceParent", _multiInstanceParentName);
        int userPagesCount = (int)_userPages.size();
        ar & ::boost::serialization::make_nvp("UserPagesCount", userPagesCount);
        for (std::list<GroupKnobSerializationPtr>::const_iterator it = _userPages.begin(); it != _userPages.end(); ++it) {
            ar & ::boost::serialization::make_nvp("item", **it);
        }

        int pageSizes = (int)_pagesIndexes.size();
        ar & ::boost::serialization::make_nvp("PagesCount", pageSizes);
        for (std::list<std::string>::const_iterator it = _pagesIndexes.begin(); it != _pagesIndexes.end(); ++it) {
            ar & ::boost::serialization::make_nvp("name", *it);
        }

        int nodesCount = (int)_children.size();
        ar & ::boost::serialization::make_nvp("Children", nodesCount);

        for (std::list<NodeSerializationPtr>::const_iterator it = _children.begin();
             it != _children.end();
             ++it) {
            ar & ::boost::serialization::make_nvp("item", **it);
        }

        ar & ::boost::serialization::make_nvp("UserComponents", _userComponents);
        ar & ::boost::serialization::make_nvp("CacheID", _cacheID);
        ar & ::boost::serialization::make_nvp("ConvertedPyPlugID", _convertedPyPlugID);
        ar & ::boost::serialization::make_nvp("ConvertedPyPlugVersion", _convertedPyPlugVersion);
        ar & ::boost::serialization::make_nvp("ConvertedPyPlugLabel", _convertedPyPlugLabel);
        ar & ::boost::serialization::make_nvp("ConvertedPyPlugGrouping", _convertedPyPlugGrouping);
        ar & ::boost::serialization::make_nvp("ConvertedPyPlugDescription", _convertedPyPlugDescription);
        ar & ::boost::serialization::make_nvp("ConvertedPyPlugIconFilePath", _convertedPyPlugIconFilePath);
        if ( !_pythonModule.empty() ) {
            ar & ::boost::serialization::make_nvp("SubGraphEditable", _subGraphEditable);
        }
    } // save

    template<class Archive>
    void load(Archive & ar,
              const unsigned int version)
    {
        if (version > NODE_SERIALIZATION_CURRENT_VERSION) {
            throw std::invalid_argument("The project you're trying to load contains data produced by a more recent "
                                        "version of Natron, which makes it unreadable");
        }
        _archiveVersion = version;

        ar & ::boost::serialization::make_nvp("Plugin_label", _nodeLabel);
        if (version >= NODE_SERIALIZATION_INTRODUCES_SCRIPT_NAME) {
            ar & ::boost::serialization::make_nvp("Plugin_script_name", _nodeScriptName);
        } else {
            _nodeScriptName = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly(_nodeLabel);
        }
        try {
            loadAfterScriptName(ar, version);
        } catch (const KnobSerializationError& e) {
            // Add the node, so that the user can find the parameter; a node in a group adds its own
            // name first: node "Group1": node "Blur1": parameter ... (#1612).
            throw KnobSerializationError("node \"" + _nodeScriptName + "\": " + e.what());
        }
    } // load

    template<class Archive>
    void loadAfterScriptName(Archive & ar,
                             const unsigned int version)
    {
        ar & ::boost::serialization::make_nvp("Plugin_id", _pluginID);

        if (version >= NODE_SERIALIZATION_INTRODUCES_PYTHON_MODULE) {
            if ( (version >= NODE_SERIALIZATION_SERIALIZE_PYTHON_MODULE_ALWAYS) || (_pluginID == PLUGINID_NATRON_GROUP) ) {
                ar & ::boost::serialization::make_nvp("PythonModule", _pythonModule);
                if (version >= NODE_SERIALIZATION_INTRODUCES_PYTHON_MODULE_VERSION) {
                    ar & ::boost::serialization::make_nvp("PythonModuleVersion", _pythonModuleVersion);
                } else {
                    _pythonModuleVersion = 1;
                }
            }
        }

        ar & ::boost::serialization::make_nvp("Plugin_major_version", _pluginMajorVersion);
        ar & ::boost::serialization::make_nvp("Plugin_minor_version", _pluginMinorVersion);
        ar & ::boost::serialization::make_nvp("KnobsCount", _nbKnobs);
        for (int i = 0; i < _nbKnobs; ++i) {
            KnobSerializationPtr ks = std::make_shared<KnobSerialization>();
            ar & ::boost::serialization::make_nvp("item", *ks);
            _knobsValues.push_back(ks);
        }

        if (version < NODE_SERIALIZATION_CHANGE_INPUTS_SERIALIZATION) {
            ar & ::boost::serialization::make_nvp("Inputs_map", _oldInputs);
            if (version < NODE_SERIALIZATION_INTRODUCES_SCRIPT_NAME) {
                for (U32 i = 0; i < _oldInputs.size(); ++i) {
                    _oldInputs[i] = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly(_oldInputs[i]);
                }
            }
        } else {
            ar & ::boost::serialization::make_nvp("Inputs_map", _inputs);
        }

        ar & ::boost::serialization::make_nvp("KnobsAge", _knobsAge);
        ar & ::boost::serialization::make_nvp("MasterNode", _masterNodeName);
        if (version < NODE_SERIALIZATION_INTRODUCES_SCRIPT_NAME) {
            _masterNodeName = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly(_masterNodeName);
        }
        _isNull = false;

        if (version >= NODE_SERIALIZATION_V_INTRODUCES_ROTO) {
            ar & ::boost::serialization::make_nvp("HasRotoContext", _hasRotoContext);
            if (_hasRotoContext) {
                ar & ::boost::serialization::make_nvp("RotoContext", _rotoContext);
            }

            if (version >= NODE_SERIALIZATION_INTRODUCES_TRACKER_CONTEXT) {
                ar & boost::serialization::make_nvp("HasTrackerContext", _hasTrackerContext);
                if (_hasTrackerContext) {
                    ar & boost::serialization::make_nvp("TrackerContext", _trackerContext);
                }
            }
        }
        if (version >= NODE_SERIALIZATION_INTRODUCES_MULTI_INSTANCE) {
            ar & ::boost::serialization::make_nvp("MultiInstanceParent", _multiInstanceParentName);
            if (version < NODE_SERIALIZATION_INTRODUCES_SCRIPT_NAME) {
                _multiInstanceParentName = NATRON_PYTHON_NAMESPACE::makeNameScriptFriendly(_multiInstanceParentName);
            }
        }

        if (version >= NODE_SERIALIZATION_INTRODUCES_USER_KNOBS) {
            int userPagesCount;
            ar & ::boost::serialization::make_nvp("UserPagesCount", userPagesCount);
            for (int i = 0; i < userPagesCount; ++i) {
                GroupKnobSerializationPtr s = std::make_shared<GroupKnobSerialization>();
                ar & ::boost::serialization::make_nvp("item", *s);
                _userPages.push_back(s);
            }
            if (version >= NODE_SERIALIZATION_SERIALIZE_PAGE_INDEX) {
                int count;
                ar & ::boost::serialization::make_nvp("PagesCount", count);
                for (int i = 0; i < count; ++i) {
                    std::string name;
                    ar & ::boost::serialization::make_nvp("name", name);
                    _pagesIndexes.push_back(name);
                }
            }
        }

        if (version >= NODE_SERIALIZATION_INTRODUCES_GROUPS) {
            int nodesCount;
            ar & ::boost::serialization::make_nvp("Children", nodesCount);

            for (int i = 0; i < nodesCount; ++i) {
                NodeSerializationPtr s = std::make_shared<NodeSerialization>();
                ar & ::boost::serialization::make_nvp("item", *s);
                _children.push_back(s);
            }
        }
        if (version >= NODE_SERIALIZATION_INTRODUCES_USER_COMPONENTS) {
            ar & ::boost::serialization::make_nvp("UserComponents", _userComponents);
        }
        if (version >= NODE_SERIALIZATION_INTRODUCES_CACHE_ID) {
            ar & ::boost::serialization::make_nvp("CacheID", _cacheID);
        }
        if (version >= NODE_SERIALIZATION_NATRON26) {
            ar & ::boost::serialization::make_nvp("ConvertedPyPlugID", _convertedPyPlugID);
            ar & ::boost::serialization::make_nvp("ConvertedPyPlugVersion", _convertedPyPlugVersion);
            ar & ::boost::serialization::make_nvp("ConvertedPyPlugLabel", _convertedPyPlugLabel);
            ar & ::boost::serialization::make_nvp("ConvertedPyPlugGrouping", _convertedPyPlugGrouping);
            ar & ::boost::serialization::make_nvp("ConvertedPyPlugDescription", _convertedPyPlugDescription);
            ar & ::boost::serialization::make_nvp("ConvertedPyPlugIconFilePath", _convertedPyPlugIconFilePath);
        }
        if ( (version >= NODE_SERIALIZATION_NATRON26) && !_pythonModule.empty() ) {
            ar & ::boost::serialization::make_nvp("SubGraphEditable", _subGraphEditable);
        }
    } // loadAfterScriptName

    BOOST_SERIALIZATION_SPLIT_MEMBER()
};

// The state of the node now, as a preset file or a project has it. A NodeSerialization made from a node refers to its
// knobs and reads their values when it is used, after they may have changed (see copyKnobSerializations()); this copy
// keeps the values of the time of the call, e.g. the state before a preset, for its Undo. With withDefaultKnobs, it
// also has the knobs at their default values, which a NodeSerialization doesn't save, so that loading it gives them
// their defaults back (Node::loadStateBeforePreset()). Null if node is null, or if the copy fails (an archive error,
// e.g. a value that doesn't read back).
NodeSerializationPtr makeDetachedNodeSerialization(const NodePtr& node, bool serializeInputs = true, bool withDefaultKnobs = false);

// The values of the knob now (a KnobSerialization of a knob reads them when it is saved), or null if the copy fails
KnobSerializationPtr makeDetachedKnobSerialization(const KnobIPtr& knob);

// The state of a knob (its values, animation, expressions and links) as a project saves it: equal before and after a
// load when the load left the knob as it was (Node::notifyKnobChangesSince()). Empty if the archive fails.
std::string knobStateString(const KnobIPtr& knob);

// What an OpenFX plug-in sees of the values of a knob that it declared, which its actions read: per dimension, the
// keyframes of an animated value, else the value at the given time (that of an expression or of a link included), but
// not the expressions and links themselves, which a load clears and restores later (#2796): a value computed by an
// expression or a link that varies with time is compared at that time only. Knobs of other types (parametric) compare
// by their whole state (knobStateString()).
std::string pluginVisibleValues(const KnobIPtr& knob, double time);

// A digest of bytes that an archive wrote (a portable binary archive gives the same bytes on every system), the same
// on every system: the knobs age of a node (NodeSerialization::setKnobsAgesFromContents()), the cache ID tag of a
// project (ProjectSerialization::initialize()) that a save gives while SOURCE_DATE_EPOCH is set
U64 digestOfArchiveBytes(const std::string& bytes);

NATRON_NAMESPACE_EXIT

BOOST_CLASS_VERSION(NATRON_NAMESPACE::NodeSerialization, NODE_SERIALIZATION_CURRENT_VERSION)


#endif // NODESERIALIZATION_H
