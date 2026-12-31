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

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "NodeSerialization.h"

#include <algorithm> // std::any_of
#include <cassert>
#include <iomanip> // std::setprecision
#include <sstream>
#include <stdexcept>

#include <QDebug>
#include <QFileInfo>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Curve.h"
#include "Engine/Hash64.h"
#include "Engine/Knob.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/PortableBinaryArchive.h"
#include "Engine/Plugin.h"
#include "Engine/RotoLayer.h"
#include "Engine/NodeGroupSerialization.h"
#include "Engine/RotoContext.h"
#include "Engine/SavedPaths.h"

NATRON_NAMESPACE_ENTER

NATRON_NAMESPACE_ANONYMOUS_ENTER

// Whether node is inside a PyPlug, or inside a Group or a PyPlug inside one: the nodes that the script of a PyPlug
// makes. It is also true for a few nodes that the project makes instead (a node that a script added to the PyPlug's
// graph, the nodes of an edited PyPlug or of one loaded from its saved Group): for those, the empty base layer that
// they save loads as the one that a new Roto node has, as if they had saved none.
bool
hasPyPlugAncestor(const Node& node)
{
    NodeCollectionPtr collection = node.getGroup();
    while (const NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>(collection)) {
        const NodePtr groupNode = group->getNode();
        if (!groupNode) {
            return false;
        }
        if ( groupNode->isPyPlug() ) {
            return true;
        }
        collection = groupNode->getGroup();
    }

    return false;
}

NATRON_NAMESPACE_ANONYMOUS_EXIT

NodeSerialization::NodeSerialization(const NodePtr & n,
                                     bool serializeInputs)
    : _isNull(true)
    , _nbKnobs(0)
    , _knobsValues()
    , _knobsAge(0)
    , _knobsAgeIsUniqueToSession(false)
    , _nodeLabel()
    , _nodeScriptName()
    , _pluginID()
    , _pluginMajorVersion(-1)
    , _pluginMinorVersion(-1)
    , _hasRotoContext(false)
    , _hasTrackerContext(false)
    , _node()
    , _pythonModuleVersion(0)
    , _convertedPyPlugVersion(0)
    , _subGraphEditable(true)
    , _archiveVersion(NODE_SERIALIZATION_CURRENT_VERSION)
{
    if (n) {
        if ( PlaceholderNode * placeholder = dynamic_cast<PlaceholderNode * >( n->getEffectInstance().get() ) ) {
            // the node it stands for, as the project file has it, with the name, the connections, the links, the
            // expressions and the cache ID it has now (the file's cache ID is replaced when it lacks the prefix of
            // the project, or when another node holds it: see Node::initNodeScriptName()). The children that it keeps
            // (the nodes of a missing Group or PyPlug, the tracks of a multi-instance) keep the file's cache IDs until
            // the plug-in is back: they are not live nodes, and the load with the plug-in replaces their IDs.
            if ( const NodeSerializationPtr saved = placeholder->getSavedNode() ) {
                // a copy of its knobs, whose links and expressions are updated: two saves may run at once (an auto-save
                // and a save), and the saved node is not changed
                *this = *saved;
                copyKnobSerializations();
                placeholder->refreshLinksAndExpressions(this);
                _node = n;
                _nodeLabel = n->getLabel_mt_safe();
                _nodeScriptName = n->getScriptName_mt_safe();
                _cacheID = n->getCacheID();
                _inputs.clear();
                // the inputs of a project of Natron 1 are by index, those of the plug-in by label: lost
                if ( serializeInputs && saved->getOldInputs().empty() ) {
                    n->getInputNames(_inputs);
                }
                _oldInputs.clear();

                return;
            }
        }
        _node = n;

        ///All this code is MT-safe

        _knobsValues.clear();
        _inputs.clear();

        if ( n->isOpenFXNode() ) {
            OfxEffectInstance* effect = dynamic_cast<OfxEffectInstance*>( n->getEffectInstance().get() );
            assert(effect);
            if (effect) {
                effect->syncPrivateDataForSerialization();
            }
        }

        std::vector<KnobIPtr>  knobs = n->getEffectInstance()->getKnobs_mt_safe();
        std::list<KnobIPtr> userPages;
        for (U32 i  = 0; i < knobs.size(); ++i) {
            KnobGroup* isGroup = dynamic_cast<KnobGroup*>( knobs[i].get() );
            KnobPage* isPage = dynamic_cast<KnobPage*>( knobs[i].get() );

            if (isPage) {
                _pagesIndexes.push_back( knobs[i]->getName() );
                if ( knobs[i]->isUserKnob() ) {
                    userPages.push_back(knobs[i]);
                }
            }
            if (knobs[i]->isUserKnob()) {
                continue;
            }
            if (isGroup || isPage) {
                continue;
            }
            bool hasExpr = false;
            for (int d = 0; d < knobs[i]->getDimension(); ++d) {
                if (!knobs[i]->getExpression(d).empty()) {
                    hasExpr = true;
                    break;
                }
                std::pair<int, KnobIPtr> master = knobs[i]->getMaster(d);
                if (master.second) {
                    hasExpr = true;
                    break;
                }
            }
            // Always serialize nodes that have an expression or a link.
            // See https://github.com/NatronGitHub/Natron/issues/585
            // Already fixed in RB-3.0 by https://github.com/NatronGitHub/Natron/commit/7ef38849fe
            if (!hasExpr) {
                if ( !knobs[i]->getIsPersistent() ) {
                    continue;
                }

                // (a menu that has a saved option that it doesn't have yet keeps it, whatever its value: a pending
                // option, or the option of a menu restored by its saved index, KnobSerialization)
                const KnobChoice* isChoice = dynamic_cast<const KnobChoice*>( knobs[i].get() );
                if ( !knobs[i]->hasModificationsForSerialization() &&
                     ( !isChoice || ( isChoice->getPendingOptionID().empty() && isChoice->getSavedOptionID().empty() ) ) ) {
                    continue;
                }
            }

            KnobSerializationPtr newKnobSer = std::make_shared<KnobSerialization>(knobs[i]);
            _knobsValues.push_back(newKnobSer);
        }

        _nbKnobs = (int)_knobsValues.size();

        for (std::list<KnobIPtr>::const_iterator it = userPages.begin(); it != userPages.end(); ++it) {
            GroupKnobSerializationPtr s = std::make_shared<GroupKnobSerialization>(*it);
            _userPages.push_back(s);
        }

        _knobsAge = n->getKnobsAge(&_knobsAgeIsUniqueToSession);

        _nodeLabel = n->getLabel_mt_safe();

        _nodeScriptName = n->getScriptName_mt_safe();

        _cacheID = n->getCacheID();

        _pluginID = n->getPluginID();

        if ( !n->hasPyPlugBeenEdited() ) {
            _pythonModule = pyPlugModuleToSave( n->getPluginPythonModule() );
            _pythonModuleVersion = n->getMajorVersion();
            if ( const NodeGroup * group = n->isEffectGroup() ) {
                _subGraphEditable = group->isSubGraphEditable();
            }
        } else if ( !n->isPyPlug() ) {
            // a PyPlug converted to a Group keeps what Export as PyPlug proposes (#1754)
            _convertedPyPlugID = n->getPyPlugID();
            if ( !_convertedPyPlugID.empty() ) {
                _convertedPyPlugVersion = n->getPyPlugMajorVersion();
                _convertedPyPlugLabel = n->getPyPlugLabel();
                _convertedPyPlugDescription = n->getPyPlugDescription();
                _convertedPyPlugIconFilePath = pyPlugIconToSave( _convertedPyPlugID, _convertedPyPlugVersion, n->getPyPlugIconFilePath() );
                _convertedPyPlugGrouping = n->getPyPlugGroupingString();
            }
        }

        _pluginMajorVersion = n->getMajorVersion();

        _pluginMinorVersion = n->getMinorVersion();

        if (serializeInputs) {
            n->getInputNames(_inputs);
        }

        NodePtr masterNode = n->getMasterNode();
        if (masterNode) {
            _masterNodeName = masterNode->getFullyQualifiedName();
        }

        RotoContextPtr roto = n->getRotoContext();
        // A Roto node without a layer (its base layer was removed) saves no Roto context, except a node that the script
        // of a PyPlug makes: it saves an empty base layer, which replaces the layer and the shapes that the script makes
        // when the project loads (#2540). The file format doesn't change: Natron 2.5 reads it.
        if ( roto && ( !roto->isEmpty() || hasPyPlugAncestor(*n) ) ) {
            _hasRotoContext = true;
            roto->save(&_rotoContext);
        } else {
            _hasRotoContext = false;
        }

        TrackerContextPtr tracker = n->getTrackerContext();
        if (tracker) {
            _hasTrackerContext = true;
            tracker->save(&_trackerContext);
        } else {
            _hasTrackerContext = false;
        }


        NodeGroup* isGrp = n->isEffectGroup();
        if (isGrp) {
            NodesList nodes;
            isGrp->getActiveNodes(&nodes);

            _children.clear();

            for (NodesList::iterator it = nodes.begin(); it != nodes.end(); ++it) {
                if ( (*it)->isPartOfProject() ) {
                    NodeSerializationPtr state = std::make_shared<NodeSerialization>(*it);
                    _children.push_back(state);
                }
            }
            // its Viewers, in background mode (see NodeCollection::addViewerWithoutGui())
            const std::list<NodeSerializationPtr> viewers = isGrp->getViewersWithoutGui();
            _children.insert( _children.end(), viewers.begin(), viewers.end() );
        }

        _multiInstanceParentName = n->getParentMultiInstanceName();

        NodesList childrenMultiInstance;
        _node->getChildrenMultiInstance(&childrenMultiInstance);
        if ( !childrenMultiInstance.empty() ) {
            assert(!isGrp);
            for (NodesList::iterator it = childrenMultiInstance.begin(); it != childrenMultiInstance.end(); ++it) {
                assert( (*it)->getParentMultiInstance() );
                if ( (*it)->isActivated() ) {
                    NodeSerializationPtr state = std::make_shared<NodeSerialization>(*it);
                    _children.push_back(state);
                }
            }
        }

        n->getUserCreatedComponents(&_userComponents);

        _isNull = false;
    }
}

bool
NodeSerialization::hasKnob(const std::string& knobName) const
{
    return std::any_of( _knobsValues.begin(), _knobsValues.end(), [&knobName](const KnobSerializationPtr & knob) {
        return knob->getName() == knobName;
    } );
}

// declared in NodeSerialization.h
NodeSerializationPtr
makeDetachedNodeSerialization(const NodePtr& node,
                              bool serializeInputs,
                              bool withDefaultKnobs)
{
    if (!node) {
        return NodeSerializationPtr();
    }
    std::stringstream ss;
    NodeSerializationPtr detached = std::make_shared<NodeSerialization>();
    // as copyKnobSerializations(): an archive error (e.g. a value that doesn't read back) gives no copy
    try {
        {
            // the archive is destroyed before it is read, which writes its end tag (see copyKnobSerializations())
            NodeSerialization live(node, serializeInputs);
            if (withDefaultKnobs) {
                // the knobs that NodeSerialization doesn't save when they have no modifications (see its constructor)
                for (const KnobIPtr& knob : node->getKnobs()) {
                    if ( !knob->isUserKnob() && knob->getIsPersistent() && !dynamic_cast<KnobGroup * >( knob.get() ) &&
                         !dynamic_cast<KnobPage * >( knob.get() ) && !live.hasKnob( knob->getName() ) ) {
                        live.addKnobValues( std::make_shared<KnobSerialization>(knob) );
                    }
                }
            }
            boost::archive::xml_oarchive oArchive(ss);
            oArchive << boost::serialization::make_nvp("Node", live);
        }
        boost::archive::xml_iarchive iArchive(ss);
        iArchive >> boost::serialization::make_nvp("Node", *detached);
    } catch (const std::exception& e) {
        qDebug() << "makeDetachedNodeSerialization():" << e.what();

        return NodeSerializationPtr();
    } catch (...) {
        return NodeSerializationPtr();
    }
    // the callbacks keep how they run (KnobString::isCallbackNameOnly()), which the archive doesn't save
    for (const KnobSerializationPtr& saved : detached->getKnobsValues()) {
        KnobString* copy = dynamic_cast<KnobString*>( saved->getKnob().get() );
        const KnobString* live = dynamic_cast<const KnobString*>( node->getKnobByName( saved->getName() ).get() );
        if (copy && live) {
            copy->setCallbackNameOnly( live->isCallbackNameOnly() );
        }
    }

    return detached;
}

KnobSerializationPtr
makeDetachedKnobSerialization(const KnobIPtr& knob)
{
    if (!knob) {
        return KnobSerializationPtr();
    }
    std::stringstream ss;
    KnobSerializationPtr detached = std::make_shared<KnobSerialization>();
    try {
        {
            const KnobSerialization live(knob);
            boost::archive::xml_oarchive oArchive(ss);
            oArchive << boost::serialization::make_nvp("Knob", live);
        }
        boost::archive::xml_iarchive iArchive(ss);
        iArchive >> boost::serialization::make_nvp("Knob", *detached);
    } catch (...) {
        return KnobSerializationPtr();
    }
    // as in makeDetachedNodeSerialization()
    KnobString* copy = dynamic_cast<KnobString*>( detached->getKnob().get() );
    const KnobString* live = dynamic_cast<const KnobString*>( knob.get() );
    if (copy && live) {
        copy->setCallbackNameOnly( live->isCallbackNameOnly() );
    }

    return detached;
}

std::string
knobStateString(const KnobIPtr& knob)
{
    std::stringstream ss;
    try {
        const KnobSerialization state(knob);
        boost::archive::xml_oarchive oArchive(ss);
        oArchive << boost::serialization::make_nvp("Knob", state);
    } catch (...) {
        return std::string();
    }

    return ss.str();
}

void
NodeSerialization::copyKnobSerializations()
{
    for (KnobValues::iterator it = _knobsValues.begin(); it != _knobsValues.end(); ++it) {
        if (*it) {
            *it = (*it)->clone();
        }
    }
    for (std::list<GroupKnobSerializationPtr>::iterator it = _userPages.begin(); it != _userPages.end(); ++it) {
        if (*it) {
            *it = (*it)->clone();
        }
    }
    // the nodes of a Group, the tracks of a multi-instance: the save may change their copies too (setFilePathsToSave())
    for (std::list<NodeSerializationPtr>::iterator it = _children.begin(); it != _children.end(); ++it) {
        if (*it) {
            NodeSerializationPtr copy = std::make_shared<NodeSerialization>(**it);
            copy->copyKnobSerializations();
            *it = copy;
        }
    }
}

void
NodeSerialization::setKnobsAgesFromContents()
{
    for (const NodeSerializationPtr& child : _children) {
        if (child) {
            child->setKnobsAgesFromContents();
        }
    }
    if (!_knobsAgeIsUniqueToSession) {
        return;
    }
    // the node as the file saves it, without its age, in the portable binary format, the same on every system
    std::ostringstream ss;
    _knobsAge = 0;
    try {
        PortableBinaryOArchive oArchive(ss);
        oArchive << boost::serialization::make_nvp("Node", *this);
    } catch (const std::exception& e) {
        qDebug() << "NodeSerialization::setKnobsAgesFromContents():" << e.what();
    }
    _knobsAge = digestOfArchiveBytes( ss.str() );
}

U64
digestOfArchiveBytes(const std::string& bytes)
{
    Hash64 hash;
    // 8 bytes in each value, the first one lowest, as on every system
    for (std::size_t i = 0; i < bytes.size(); i += 8) {
        U64 word = 0;
        for (std::size_t j = 0; (j < 8) && (i + j < bytes.size()); ++j) {
            word |= U64( static_cast<unsigned char>(bytes[i + j]) ) << (8 * j);
        }
        hash.append(word);
    }
    hash.append( U64( bytes.size() ) );
    hash.computeHash();

    return hash.value();
}

std::string
pyPlugModuleToSave(const std::string& modulePath)
{
    if ( modulePath.empty() ) {
        return modulePath;
    }
    const QString path = QString::fromUtf8( modulePath.c_str() );
    const QString fileName = NodeCollectionSerialization::pyPlugFileName(path);
    if ( fileName.isEmpty() || (fileName == path) ) {
        return modulePath;
    }
    // (a script that isn't here keeps its path: no need to look for it in the plug-in folders)
    const QString canonical = QFileInfo(path).canonicalFilePath();
    if ( canonical.isEmpty() ) {
        return modulePath;
    }
    const QString found = NodeCollectionSerialization::findPyPlugScript( fileName.toStdString() );
    if ( !found.isEmpty() && (QFileInfo(found).canonicalFilePath() == canonical) ) {
        return fileName.toStdString();
    }

    return modulePath;
}

namespace {
// the icon of the installed PyPlug pyPlugID (empty if it isn't installed); exactVersion: only of that major version
// (getPluginBinary() gives another installed version otherwise)
QString
installedPyPlugIcon(const std::string& pyPlugID,
                    int version,
                    bool exactVersion)
{
    if ( pyPlugID.empty() ) {
        return QString();
    }
    try {
        const Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8( pyPlugID.c_str() ), version, -1, false, false);
        if ( plugin && ( !exactVersion || (plugin->getMajorVersion() == version) ) && !plugin->getPythonModule().isEmpty() ) {
            return plugin->getIconFilePath();
        }
    } catch (const std::exception&) {
        // not installed
    }

    return QString();
}
} // anon namespace

std::string
pyPlugIconToSave(const std::string& pyPlugID,
                 int version,
                 const std::string& iconFilePath)
{
    if ( iconFilePath.empty() ) {
        return iconFilePath;
    }
    const QFileInfo icon( QString::fromUtf8( iconFilePath.c_str() ) );
    if ( icon.canonicalFilePath().isEmpty() ) {
        return iconFilePath;
    }
    const QString installed = installedPyPlugIcon(pyPlugID, version, true);
    if ( !installed.isEmpty() && (QFileInfo(installed).canonicalFilePath() == icon.canonicalFilePath()) ) {
        return icon.fileName().toStdString();
    }

    return iconFilePath;
}

std::string
pyPlugIconToLoad(const std::string& pyPlugID,
                 int version,
                 const std::string& savedIcon)
{
    const QString saved = QString::fromUtf8( savedIcon.c_str() );
    if ( saved.isEmpty() || saved.contains( QLatin1Char('/') ) || saved.contains( QLatin1Char('\\') ) ) {
        return savedIcon; // a path (a project saved before 2.6.0, or an icon that isn't the installed PyPlug's)
    }
    // (another installed major version of the PyPlug too: its icon of that name)
    const QString installed = installedPyPlugIcon(pyPlugID, version, false);
    if ( !installed.isEmpty() && (QFileInfo(installed).fileName() == saved) ) {
        return installed.toStdString();
    }

    return savedIcon;
}

std::string
pluginVisibleValues(const KnobIPtr& knob,
                    double time)
{
    Knob<bool>* const isBool = dynamic_cast<Knob<bool>*>( knob.get() );
    Knob<int>* const isInt = dynamic_cast<Knob<int>*>( knob.get() );
    Knob<double>* const isDouble = dynamic_cast<Knob<double>*>( knob.get() );
    Knob<std::string>* const isString = dynamic_cast<Knob<std::string>*>( knob.get() );
    if (!isBool && !isInt && !isDouble && !isString) {
        return knobStateString(knob);
    }
    std::ostringstream ss;
    ss << std::setprecision(17);
    for (int dim = 0; dim < knob->getDimension(); ++dim) {
        const bool computed = !knob->getExpression(dim).empty() || knob->getMaster(dim).second;
        const CurvePtr curve = computed ? CurvePtr() : knob->getCurve(ViewIdx(0), dim);
        if ( curve && curve->isAnimated() ) {
            const KeyFrameSet keys = curve->getKeyFrames_mt_safe();
            for (const KeyFrame& key : keys) {
                ss << 'k' << key.getTime() << ' ';
                if (isString) {
                    // the curve of a string knob holds the indices of its strings
                    ss << isString->getValueAtTime(key.getTime(), dim);
                } else {
                    ss << key.getValue();
                }
                ss << ' ' << (int)key.getInterpolation() << ' ' << key.getLeftDerivative() << ' '
                   << key.getRightDerivative() << ';';
            }
        } else if (isBool) {
            ss << isBool->getValueAtTime(time, dim);
        } else if (isInt) {
            ss << isInt->getValueAtTime(time, dim);
        } else if (isDouble) {
            ss << isDouble->getValueAtTime(time, dim);
        } else {
            ss << isString->getValueAtTime(time, dim);
        }
        ss << '|';
    }

    return ss.str();
}

NATRON_NAMESPACE_EXIT
