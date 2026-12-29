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

#include "PlaceholderNode.h"

#include <list>
#include <optional>
#include <stdexcept>

#include <QtCore/QCoreApplication>
#include <QtCore/QDateTime>

#include "Engine/AppManager.h"
#include "Engine/GPURender.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OfxHost.h"
#include "Engine/Plugin.h"

NATRON_NAMESPACE_ENTER

PlaceholderNode::PlaceholderNode(NodePtr n)
    : EffectInstance(n)
{
    setSupportsRenderScaleMaybe(eSupportsYes);
}

PlaceholderNode::~PlaceholderNode()
{
}

namespace {
// the GPU APIs of this build that this host has no usable device of (not those that this build doesn't have, such as
// Metal on Linux: a plug-in for this OS doesn't need them)
GPUApiSet
missingGPUApis()
{
    GPUApiSet missing = 0;
    for (GPUApi api : gpuApis()) {
        if (api == GPUApi::OpenGL) {
            if ( !appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering, 0) ) {
                missing |= gpuApiBit(api);
            }
        } else if ( const GPUApiBackend* backend = appPTR->getGPUBackend(api) ) {
            if ( !backend->hasUsableDevice() ) {
                missing |= gpuApiBit(api);
            }
        }
    }

    return missing;
}
} // anonymous namespace

QString
PlaceholderNode::getNotOfferedReason(const Plugin& plugin)
{
    std::string notOfferedReason;
    if ( plugin.isOffered(&notOfferedReason) ) {
        return QString();
    }
    // AppInstance::createNodeInternal() refused it (Plugin::isOffered()): name the GPU APIs that it needs
    // (OfxHost::canOfferPlugin()), rather than its properties
    QString why = QString::fromUtf8( notOfferedReason.c_str() );
    if ( (plugin.getPluginOpenGLRenderSupport() == ePluginOpenGLRenderSupportNeeded) && ( missingGPUApis() & gpuApiBit(GPUApi::OpenGL) ) ) {
        why = QCoreApplication::translate("PlaceholderNode", "it needs OpenGL, which this host does not have");
    } else if ( !plugin.isCPURenderSupported() ) {
        GPUApiSet declared = 0;
        for (GPUApi api : gpuApis()) {
            if ( plugin.declaresGPUApi(api) ) {
                declared |= gpuApiBit(api);
            }
        }
        if (declared != 0) {
            why = QCoreApplication::translate("PlaceholderNode", "it can't render on the CPU, and it needs %1, which this host does not have")
                  .arg( QString::fromUtf8( gpuApiNames(declared).c_str() ) );
        }
    }

    return QCoreApplication::translate("PlaceholderNode", "the plug-in %1 is not offered on this host: %2").arg(plugin.getPluginID(), why);
}

QString
PlaceholderNode::getMissingPluginReason(const std::string& pluginID,
                                        int majorVersion,
                                        int minorVersion)
{
    const QString id = QString::fromUtf8( pluginID.c_str() );
    const Plugin* plugin = 0;

    try {
        // the version that AppInstance::createNodeInternal() created, which may be another one than the saved one
        plugin = appPTR->getPluginBinary(id, majorVersion, minorVersion, false);
    } catch (const std::exception&) {
        plugin = 0;
    }
    if (plugin) {
        if ( plugin->isUnlicensed() ) {
            // the user needs a licence, not the plug-in (#2290)
            return QCoreApplication::translate("PlaceholderNode", "the plug-in %1 is not licensed").arg(id);
        }
        if ( !plugin->isOffered() ) {
            return getNotOfferedReason(*plugin);
        }

        return QCoreApplication::translate("PlaceholderNode", "the plug-in %1 could not be created (see the error log)").arg(id);
    }
    // installed, but the scan left it out (#2739): the saved major version, else another one (a project of version 1 of
    // a plug-in whose installed version 2 refused to load)
    const OfxHost* ofxHost = appPTR->getOFXHost();
    std::optional<OfxHost::LeftOutPlugin> leftOut;
    if (ofxHost) {
        leftOut = ofxHost->getLeftOutPlugin(pluginID, majorVersion);
        if (!leftOut) {
            leftOut = ofxHost->getLeftOutPlugin(pluginID, -1);
        }
    }
    if (leftOut) {
        QString why = leftOut->reason;
        const GPUApiSet missing = missingGPUApis();
        if (leftOut->refused && missing) {
            // e.g. a plug-in that is not described without the GPU API it needs (kOfxStatErrMissingHostFeature)
            why += QCoreApplication::translate("PlaceholderNode", "; it may need %1, which this host does not have")
                   .arg( QString::fromUtf8( gpuApiNames(missing).c_str() ) );
        }

        return QCoreApplication::translate("PlaceholderNode", "the plug-in %1 version %2.%3 is installed, but it is not loaded: %4")
               .arg(id).arg(leftOut->majorVersion).arg(leftOut->minorVersion).arg(why);
    }
    if ( !appPTR->hasOpenGLForRequirements(eOpenGLRequirementsTypeRendering, 0) ) {
        // a plug-in that needs OpenGL refuses to load when the host has no OpenGL rendering (#1984): it looks missing.
        // Natron can't tell which plug-ins need it.
        return QCoreApplication::translate("PlaceholderNode", "the plug-in %1 version %2.%3 is not installed, or it needs OpenGL rendering, which is not available here")
               .arg(id).arg(majorVersion).arg(minorVersion);
    }

    return QCoreApplication::translate("PlaceholderNode", "the plug-in %1 version %2.%3 is not installed").arg(id).arg(majorVersion).arg(minorVersion);
}

void
PlaceholderNode::setSavedNode(const NodeSerializationPtr& serialization)
{
    _savedNode = serialization;
    _inputLabels.clear();
    if (!serialization) {
        return;
    }
    const std::vector<std::string>& oldInputs = serialization->getOldInputs();
    if ( !oldInputs.empty() ) {
        // a project of Natron 1 (NODE_SERIALIZATION_CHANGE_INPUTS_SERIALIZATION): inputs by index, which are saved by
        // label from now on, so that these connections are not saved
        for (std::size_t i = 0; i < oldInputs.size(); ++i) {
            _inputLabels.push_back( std::to_string(i + 1) );
        }

        return;
    }
    const std::map<std::string, std::string>& inputs = serialization->getInputs();
    for (std::map<std::string, std::string>::const_iterator it = inputs.begin(); it != inputs.end(); ++it) {
        _inputLabels.push_back(it->first);
    }
}

const std::string&
PlaceholderNode::getMissingPluginID() const
{
    static const std::string none;

    return _savedNode ? _savedNode->getPluginID() : none;
}

QString
PlaceholderNode::getDisabledMessage() const
{
    if (!_savedNode) {
        return QCoreApplication::translate("PlaceholderNode", "This placeholder node does not stand for any node. It is disabled.");
    }

    return QCoreApplication::translate("PlaceholderNode", "This node is a placeholder: %1. It is disabled, and passes its input through. Install the plug-in, or delete the node.")
           .arg( getMissingPluginReason( _savedNode->getPluginID(), _savedNode->getPluginMajorVersion(), _savedNode->getPluginMinorVersion() ) );
}

std::string
PlaceholderNode::getPluginDescription() const
{
    return QCoreApplication::translate("PlaceholderNode", "A node of the project whose plug-in is missing or unsupported on this machine. "
                                       "It keeps the parameters and the connections of the node, which are saved unchanged with the project. "
                                       "It is disabled: it passes its input through.").toStdString();
}

void
PlaceholderNode::getPluginGrouping(std::list<std::string>* grouping) const
{
    grouping->push_back(PLUGIN_GROUP_OTHER);
}

std::string
PlaceholderNode::getInputLabel(int inputNb) const
{
    if ( (inputNb < 0) || ( inputNb >= (int)_inputLabels.size() ) ) {
        return std::string();
    }

    return _inputLabels[inputNb];
}

bool
PlaceholderNode::isInputMask(int inputNb) const
{
    const std::string label = getInputLabel(inputNb);
    const std::string mask = "Mask";

    return ( label.size() >= mask.size() ) && ( label.compare(label.size() - mask.size(), mask.size(), mask) == 0 );
}

void
PlaceholderNode::addAcceptedComponents(int /*inputNb*/,
                                       std::list<ImagePlaneDesc>* comps)
{
    comps->push_back( ImagePlaneDesc::getRGBAComponents() );
    comps->push_back( ImagePlaneDesc::getRGBComponents() );
    comps->push_back( ImagePlaneDesc::getAlphaComponents() );
}

void
PlaceholderNode::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    depths->push_back(eImageBitDepthFloat);
    depths->push_back(eImageBitDepthShort);
    depths->push_back(eImageBitDepthByte);
}

void
PlaceholderNode::initializeKnobs()
{
    KnobPagePtr page = AppManager::createKnob<KnobPage>( this, QCoreApplication::translate("PlaceholderNode", "Placeholder") );
    page->setName("placeholderPage");
    KnobStringPtr info = AppManager::createKnob<KnobString>( this, QCoreApplication::translate("PlaceholderNode", "Missing plug-in") );

    info->setName("missingPlugin");
    info->setAsLabel();
    info->setIsPersistent(false);
    info->setAnimationEnabled(false);
    if (_savedNode) {
        info->setDefaultValue( QCoreApplication::translate("PlaceholderNode", "%1. The parameters of the node are kept, and saved with the project, but they can't be edited.")
                               .arg( getMissingPluginReason( _savedNode->getPluginID(), _savedNode->getPluginMajorVersion(), _savedNode->getPluginMinorVersion() ) )
                               .toStdString() );
    }
    page->addKnob(info);
}

namespace {
// A knob named name, of the type and dimension of like, nullptr for the types that no link or expression reads. A
// choice gets no options: the project file has those of user parameters only, and the saved index is kept.
KnobIPtr
makeKnobLike(EffectInstance* holder,
             const KnobIPtr& like,
             const std::string& name)
{
    const KnobI* s = like.get();
    const std::string label = s->getLabel();
    const int dim = s->getDimension();
    KnobIPtr knob;

    if ( dynamic_cast<const KnobInt*>(s) ) {
        knob = AppManager::createKnob<KnobInt>(holder, label, dim, false);
    } else if ( dynamic_cast<const KnobDouble*>(s) ) {
        knob = AppManager::createKnob<KnobDouble>(holder, label, dim, false);
    } else if ( dynamic_cast<const KnobColor*>(s) ) {
        knob = AppManager::createKnob<KnobColor>(holder, label, dim, false);
    } else if ( dynamic_cast<const KnobBool*>(s) ) {
        knob = AppManager::createKnob<KnobBool>(holder, label, dim, false);
    } else if ( dynamic_cast<const KnobChoice*>(s) ) {
        knob = AppManager::createKnob<KnobChoice>(holder, label, dim, false);
    } else if ( dynamic_cast<const KnobString*>(s) ) {
        knob = AppManager::createKnob<KnobString>(holder, label, dim, false);
    } else if ( dynamic_cast<const KnobFile*>(s) ) {
        knob = AppManager::createKnob<KnobFile>(holder, label, dim, false);
    } else if ( dynamic_cast<const KnobOutputFile*>(s) ) {
        knob = AppManager::createKnob<KnobOutputFile>(holder, label, dim, false);
    } else if ( dynamic_cast<const KnobPath*>(s) ) {
        knob = AppManager::createKnob<KnobPath>(holder, label, dim, false);
    }
    if (knob) {
        knob->setName(name);
    }

    return knob;
}

// the knobs of a kept user page, recursively
void
appendKnobSerializations(const std::list<KnobSerializationBasePtr>& children,
                         std::list<KnobSerialization*>* knobs)
{
    for (std::list<KnobSerializationBasePtr>::const_iterator it = children.begin(); it != children.end(); ++it) {
        if ( KnobSerialization* k = dynamic_cast<KnobSerialization*>( it->get() ) ) {
            knobs->push_back(k);
        } else if ( GroupKnobSerialization* g = dynamic_cast<GroupKnobSerialization*>( it->get() ) ) {
            appendKnobSerializations(g->getChildren(), knobs);
        }
    }
}
} // anonymous namespace

void
PlaceholderNode::onKnobsAboutToBeLoaded(const NodeSerializationPtr& serialization)
{
    if (!serialization) {
        return;
    }
    // the parameters of the plug-in (the user parameters are restored from the user pages, see
    // Node::restoreUserKnobs()): another node may link to them or read them in an expression
    KnobPagePtr page = std::dynamic_pointer_cast<KnobPage>( getKnobByName("placeholderPage") );
    const NodeSerialization::KnobValues& values = serialization->getKnobsValues();
    for (NodeSerialization::KnobValues::const_iterator it = values.begin(); it != values.end(); ++it) {
        if ( !(*it)->getKnob() || getKnobByName( (*it)->getName() ) ) {
            continue; // a knob of every node (label, disable...)
        }
        const KnobIPtr knob = makeKnobLike(this, (*it)->getKnob(), (*it)->getName());
        if (knob && page) {
            page->addKnob(knob);
        }
    }
}

KnobIPtr
PlaceholderNode::createKnobForLink(const KnobIPtr& slave,
                                   const std::string& name)
{
    // a parameter that the project file doesn't have, because it had the plug-in's default value (a master is not
    // marked as modified): a knob like the slave, with the slave's value, so that the link is kept, and saved as it was
    const KnobIPtr knob = makeKnobLike(this, slave, name);
    if (!knob) {
        return knob;
    }
    knob->clone( slave.get() );
    knob->setAllDimensionsEnabled(false);
    if ( KnobPagePtr page = std::dynamic_pointer_cast<KnobPage>( getKnobByName("placeholderPage") ) ) {
        page->addKnob(knob);
    }
    appPTR->writeToErrorLog_mt_safe( QString::fromUtf8( getNode()->getScriptName_mt_safe().c_str() ), QDateTime::currentDateTime(),
                                     QCoreApplication::translate("PlaceholderNode", "Warning: the value of %1.%2 is not in the project (it was the default of the missing plug-in): %3 is linked to it, with its own value.")
                                     .arg( QString::fromUtf8( getNode()->getScriptName_mt_safe().c_str() ),
                                           QString::fromUtf8( name.c_str() ),
                                           QString::fromUtf8( slave->getName().c_str() ) ) );

    return knob;
}

void
PlaceholderNode::refreshLinksAndExpressions(NodeSerialization* node) const
{
    assert(node);
    // the parameters of the plug-in, and the user parameters (kept in the user pages)
    std::list<KnobSerialization*> knobs;
    const NodeSerialization::KnobValues& values = node->getKnobsValues();
    for (NodeSerialization::KnobValues::const_iterator it = values.begin(); it != values.end(); ++it) {
        knobs.push_back( it->get() );
    }
    const std::list<GroupKnobSerializationPtr>& pages = node->getUserPages();
    for (std::list<GroupKnobSerializationPtr>::const_iterator it = pages.begin(); it != pages.end(); ++it) {
        appendKnobSerializations( (*it)->getChildren(), &knobs );
    }
    for (std::list<KnobSerialization*>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        if ( const KnobIPtr live = getKnobByName( (*it)->getName() ) ) {
            (*it)->setLinksAndExpressionsFrom(live);
        }
    }
}

void
PlaceholderNode::onKnobsLoaded()
{
    // the project file keeps the values of the node it stands for (NodeSerialization::NodeSerialization()): a change
    // would not be saved
    const KnobsVec& knobs = getKnobs();

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        (*it)->setAllDimensionsEnabled(false);
    }
}

StatusEnum
PlaceholderNode::render(const RenderActionArgs& /*args*/)
{
    // never called: the node is disabled (Node::isPluginUnavailable())
    setPersistentMessage( eMessageTypeError, getDisabledMessage().toStdString() );

    return eStatusFailed;
}

NATRON_NAMESPACE_EXIT
