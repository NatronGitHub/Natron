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

#include "ReadNode.h"

#include <atomic>
#include <sstream> // stringstream

#include "Global/QtCompat.h"


#if !defined(Q_MOC_RUN) && !defined(SBK_RUN)
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_OFF
// clang-format off
GCC_DIAG_OFF(unused-parameter)
// /opt/local/include/boost/serialization/smart_cast.hpp:254:25: warning: unused parameter 'u' [-Wunused-parameter]
// /usr/local/include/boost/serialization/shared_ptr.hpp:112:5: warning: unused typedef 'boost_static_assert_typedef_112' [-Wunused-local-typedef]
#include <boost/serialization/split_member.hpp>
#include <boost/serialization/version.hpp>
GCC_DIAG_UNUSED_LOCAL_TYPEDEFS_ON
GCC_DIAG_ON(unused-parameter)
// clang-format on
#endif


CLANG_DIAG_OFF(deprecated)
CLANG_DIAG_OFF(uninitialized)
#include <QCoreApplication>
#include <QProcess>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Node.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/Project.h"
#include "Engine/NodeSerialization.h"
#include "Engine/OcioParamNames.h"
#include "Engine/KnobSerialization.h" // createDefaultValueForParam
#include "Engine/Plugin.h"
#include "Engine/Settings.h"

//The plug-in that is instantiated whenever this node is created and doesn't point to any valid or known extension
#define READ_NODE_DEFAULT_READER PLUGINID_OFX_READOIIO
#define kPluginSelectorParamEntryDefault "Default"

NATRON_NAMESPACE_ENTER

//Generic Reader
#define kParamFilename kOfxImageEffectFileParamName
#define kParamProxy kOfxImageEffectProxyParamName
#define kParamProxyThreshold "proxyThreshold"
#define kParamOriginalProxyScale "originalProxyScale"
#define kParamCustomProxyScale "customProxyScale"
#define kParamOnMissingFrame "onMissingFrame"
#define kParamFrameMode "frameMode"
#define kParamTimeOffset "timeOffset"
#define kParamStartingTime "startingTime"
#define kParamOriginalFrameRange kReaderParamNameOriginalFrameRange
#define kParamFirstFrame "firstFrame"
#define kParamLastFrame "lastFrame"
#define kParamBefore "before"
#define kParamAfter "after"
#define kParamTimeDomainUserEdited "timeDomainUserEdited"
#define kParamFilePremult "filePremult"
#define kParamOutputPremult "outputPremult"
#define kParamOutputComponents "outputComponents"
#define kParamInputSpaceLabel "File Colorspace"
#define kParamFrameRate "frameRate"
#define kParamCustomFps "customFps"
#define kParamInputSpaceSet "ocioInputSpaceSet"

/*
   These are names of knobs that are defined in GenericReader and that should stay on the interface
   no matter what the internal Reader is.
 */
struct GenericKnob
{
    // The script-name of the knob.
    const char* scriptName;

    // Whether the value should be saved when changing filename.
    bool mustKeepValue;
};

static GenericKnob genericReaderKnobNames[] =
{
    {kParamFilename, false},
    {kParamProxy, false},
    {kParamProxyThreshold, false},
    {kParamOriginalProxyScale, false},
    {kParamCustomProxyScale, false},
    {kParamOnMissingFrame, true},
    {kParamFrameMode, true},
    {kParamTimeOffset, false},
    {kParamStartingTime, false},
    {kParamOriginalFrameRange, false},
    {kParamFirstFrame, false},
    {kParamLastFrame, false},
    {kParamBefore, true},
    {kParamAfter, true},
    {kParamTimeDomainUserEdited, false},
    {kParamFilePremult, true}, // keep: don't change useful params behind the user's back
    {kParamOutputPremult, true}, // keep: don't change useful params behind the user's back
    {kParamOutputComponents, true}, // keep: don't change useful params behind the user's back
    {kParamInputSpaceLabel, false},
    {kParamFrameRate, true}, // keep: don't change useful params behind the user's back
    {kParamCustomFps, true}, // if custom fps was checked, don't uncheck it
    {kParamInputSpaceSet, true},
    {kOfxIOParamExistingInstance, true}, // don't automatically set parameters when changing the filename, see GenericReaderPlugin::inputFileChanged()

    {kOcioParamConfigFile, true},
    {kOcioParamInputSpace, false}, // input colorspace must not be kept (depends on file format)
    {kOcioParamOutputSpace, true}, // output colorspace must be kept
    {kOcioParamInputSpaceChoice, false},
    {kOcioParamOutputSpaceChoice, true},
    {kOcioParamHelp, false},
    {kOcioParamHelpLooks, false},
    {kOcioParamHelpDisplays, false},
    {kOcioParamContext, false},
    {0, false}
};
static bool
isGenericKnob(const std::string& knobName,
              bool *mustSerialize)
{
    int i = 0;

    while (genericReaderKnobNames[i].scriptName) {
        if (genericReaderKnobNames[i].scriptName == knobName) {
            *mustSerialize = genericReaderKnobNames[i].mustKeepValue;

            return true;
        }
        ++i;
    }

    return false;
}

bool
ReadNode::isBundledReader(const std::string& pluginID,
                          bool wasProjectCreatedWithLowerCaseIDs)
{
    if (wasProjectCreatedWithLowerCaseIDs) {
        // Natron 1.x has plugin ids stored in lowercase
        return ( StrUtils::iequals(pluginID, PLUGINID_OFX_READOIIO) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READFFMPEG) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READPFM) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READPSD) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READKRITA) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READSVG) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READMISC) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READORA) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READCDR) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READPNG) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READPDF) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_READBRAW) );
    }

    return (pluginID == PLUGINID_OFX_READOIIO ||
            pluginID == PLUGINID_OFX_READFFMPEG ||
            pluginID == PLUGINID_OFX_READPFM ||
            pluginID == PLUGINID_OFX_READPSD ||
            pluginID == PLUGINID_OFX_READKRITA ||
            pluginID == PLUGINID_OFX_READSVG ||
            pluginID == PLUGINID_OFX_READMISC ||
            pluginID == PLUGINID_OFX_READORA ||
            pluginID == PLUGINID_OFX_READCDR ||
            pluginID == PLUGINID_OFX_READPNG ||
            pluginID == PLUGINID_OFX_READPDF ||
            pluginID == PLUGINID_OFX_READBRAW);
}

bool
ReadNode::isBundledReader(const std::string& pluginID)
{
    return isBundledReader( pluginID, getApp()->wasProjectCreatedWithLowerCaseIDs() );
}

struct ReadNodePrivate
{
    Q_DECLARE_TR_FUNCTIONS(ReadNode)

public:
    ReadNode* _publicInterface;
    // The decoder: written on the main thread only, under embeddedPluginMutex; the other threads read it through
    // getEmbeddedReader(). The mutex is never held while calling anything else.
    QMutex embeddedPluginMutex;
    NodePtr embeddedPlugin;
    std::list<KnobSerializationPtr> genericKnobsSerialization;
    KnobFileWPtr inputFileKnob;

    //Thiese are knobs owned by the ReadNode and not the Reader
    KnobChoiceWPtr pluginSelectorKnob;
    KnobStringWPtr pluginIDStringKnob;
    KnobIntWPtr pluginVersionKnob;
    KnobSeparatorWPtr separatorKnob;
    KnobButtonWPtr fileInfosKnob;
    std::list<KnobIWPtr> readNodeKnobs;

    // set on the main thread while createReadNode() runs; atomic: other threads read it (checkDecoderCreated())
    std::atomic<int> creatingReadNode;

    // Plugin-ID of the last read node created.
    // If this is different, we do not load serialized knobs
    std::string lastPluginIDCreated;


    bool wasCreatedAsHiddenNode;


    ReadNodePrivate(ReadNode* publicInterface)
    : _publicInterface(publicInterface)
    , embeddedPluginMutex()
    , embeddedPlugin()
    , genericKnobsSerialization()
    , inputFileKnob()
    , pluginSelectorKnob()
    , pluginIDStringKnob()
    , pluginVersionKnob()
    , separatorKnob()
    , fileInfosKnob()
    , readNodeKnobs()
    , creatingReadNode(0)
    , lastPluginIDCreated()
    , wasCreatedAsHiddenNode(false)
    {
    }

    void placeReadNodeKnobsInPage();

    /**
     * @param userEdited True when called from knobChanged() because the file or the decoder was
     * changed (not when the node is created or loaded): a new decoder then gets the instance changed
     * action of its filename (see the implementation).
     **/
    void createReadNode(bool throwErrors,
                        const std::string& filename,
                        const NodeSerializationPtr& serialization,
                        bool userEdited = false);

    void destroyReadNode();

    // syncPluginVersionKnob() for the decoder
    void syncVersionKnob();

    /**
     * @brief A copy of the serializations of the generic knobs that destroyReadNode() keeps, and that differ from
     * their default, for cloneGenericKnobs() (as WriteNodePrivate::modifiedGenericKnobs()).
     **/
    std::list<KnobSerializationPtr> modifiedGenericKnobs() const;

    void cloneGenericKnobs();

    // Refreshes the decoders offered for the file's format. It doesn't change the plug-in ID: after a
    // load, the ID of a decoder that isn't installed is kept, with its version (#1825).
    void refreshPluginSelectorKnob();

    // The plug-in ID becomes the default decoder of the file's format.
    void setDefaultPluginIDForFile();

    // The user chose another file: the decoder chosen in the menu stays when the new file's format offers it (a new
    // version number or directory, another extension that it reads), else the plug-in ID becomes the default decoder of
    // the format.
    void refreshPluginForNewFile();

    void refreshFileInfoVisibility(const std::string& pluginID);

    void createDefaultReadNode();

    bool checkDecoderCreated(double time, ViewIdx view);

    static QString getFFProbeBinaryPath()
    {
        QString appPath = QCoreApplication::applicationDirPath();

        appPath += QLatin1Char('/');
        appPath += QString::fromUtf8("ffprobe");
#ifdef __NATRON_WIN32__
        appPath += QString::fromUtf8(".exe");
#endif

        return appPath;
    }
};


class SetCreatingReaderRAIIFlag
{
    ReadNodePrivate* _p;

public:

    SetCreatingReaderRAIIFlag(ReadNodePrivate* p)
        : _p(p)
    {
        ++p->creatingReadNode;
    }

    ~SetCreatingReaderRAIIFlag()
    {
        --_p->creatingReadNode;
    }
};


ReadNode::ReadNode(NodePtr n)
    : EffectInstance(n)
    , _imp( new ReadNodePrivate(this) )
{
    setSupportsRenderScaleMaybe(eSupportsNo);
}

ReadNode::~ReadNode()
{
}

NodePtr
ReadNode::getEmbeddedReader() const
{
    NodePtr decoder;
    {
        QMutexLocker k(&_imp->embeddedPluginMutex);
        decoder = _imp->embeddedPlugin;
    }
    // Node::setEffect() publishes a new decoder here before the main thread creates its plug-in instance and finishes
    // Node::load(). Other threads (the preview, renders) see it only once it is created: before, it has no OFX context,
    // and its actions must not be called. The main thread, which creates it, sees it as it is.
    if ( decoder && !decoder->isNodeCreated() && qApp && ( QThread::currentThread() != qApp->thread() ) ) {
        return NodePtr();
    }

    return decoder;
}

void
ReadNode::recreateDecoderFromSerialization(const NodeSerializationPtr& serialization)
{
    assert(serialization);
    // createReadNode() keeps a decoder of the same plug-in: destroy it first. The new one gets the values of
    // serialization, not those that the old one leaves in the generic knobs (cloneGenericKnobs(), which would replace
    // the values that its create instance action sets), as on a project load, where no decoder was created before.
    // In a begin/end block of this node, which holds the knobs of the decoder: the parameters that the decoder sets
    // are evaluated once it is created (a reader that sets its layer under a lock that its getClipComponents takes
    // would deadlock, #2099).
    const KnobChanges_RAII changes(this);
    _imp->destroyReadNode();
    _imp->lastPluginIDCreated.clear();
    onKnobsAboutToBeLoaded(serialization);
    // then the knobs of this node, which creating the decoder may have changed (e.g. the decoder choice), as on a
    // project load (Node::load())
    getNode()->loadKnobs( *serialization, false, getEmbeddedReader() );
    onKnobsLoaded();
}

bool
ReadNode::hasPlaceholderReader() const
{
    // the decoder of a file sets the Decoder ID (setDefaultPluginIDForFile(), createReadNode())
    const KnobStringPtr pluginID = _imp->pluginIDStringKnob.lock();

    return pluginID && pluginID->getValue().empty();
}

void
ReadNode::setEmbeddedReader(const NodePtr& node)
{
    QMutexLocker k(&_imp->embeddedPluginMutex);
    _imp->embeddedPlugin = node;
}

void
ReadNodePrivate::placeReadNodeKnobsInPage()
{
    KnobIPtr pageKnob = _publicInterface->getKnobByName("Controls");
    KnobPage* isPage = dynamic_cast<KnobPage*>( pageKnob.get() );

    if (!isPage) {
        return;
    }
    for (std::list<KnobIWPtr>::iterator it = readNodeKnobs.begin(); it != readNodeKnobs.end(); ++it) {
        KnobIPtr knob = it->lock();
        knob->setParentKnob( KnobIPtr() );
        isPage->removeKnob( knob.get() );
    }

    KnobsVec children = isPage->getChildren();
    int index = -1;
    for (std::size_t i = 0; i < children.size(); ++i) {
        if (children[i]->getName() == kParamCustomFps) {
            index = i;
            break;
        }
    }
    if (index != -1) {
        ++index;
        for (std::list<KnobIWPtr>::iterator it = readNodeKnobs.begin(); it != readNodeKnobs.end(); ++it) {
            KnobIPtr knob = it->lock();
            isPage->insertKnob(index, knob);
            ++index;
        }
    }

    children = isPage->getChildren();
    // Find the separatorKnob in the page and if the next parameter is also a separator, hide it
    int foundSep = -1;
    for (std::size_t i = 0; i < children.size(); ++i) {
        if (children[i]== separatorKnob.lock()) {
            foundSep = i;
            break;
        }
    }
    if (foundSep != -1) {
        ++foundSep;
        if (foundSep < (int)children.size()) {
            bool isSecret = children[foundSep]->getIsSecret();
            while (isSecret && foundSep < (int)children.size()) {
                ++foundSep;
                isSecret = children[foundSep]->getIsSecret();
            }
            if (foundSep < (int)children.size()) {
                separatorKnob.lock()->setSecret(dynamic_cast<KnobSeparator*>(children[foundSep].get()));
            } else {
                separatorKnob.lock()->setSecret(true);
            }
            
        } else {
            separatorKnob.lock()->setSecret(true);
        }
    }
}

void
ReadNodePrivate::cloneGenericKnobs()
{
    const KnobsVec& knobs = _publicInterface->getKnobs();

    for (std::list<KnobSerializationPtr>::iterator it = genericKnobsSerialization.begin(); it != genericKnobsSerialization.end(); ++it) {
        KnobIPtr serializedKnob = (*it)->getKnob();
        for (KnobsVec::const_iterator it2 = knobs.begin(); it2 != knobs.end(); ++it2) {
            if ( (*it2)->getName() == serializedKnob->getName() ) {
                KnobChoice* isChoice = dynamic_cast<KnobChoice*>( (*it2).get() );
                if ( !isChoice || !restoreChoiceByOptionID(*isChoice, **it) ) {
                    (*it2)->clone( serializedKnob.get() );
                }
                //(*it2)->setSecret( serializedKnob->getIsSecret() );
                /*if ( (*it2)->getDimension() == serializedKnob->getDimension() ) {
                    for (int i = 0; i < (*it2)->getDimension(); ++i) {
                        (*it2)->setEnabled( i, serializedKnob->isEnabled(i) );
                    }
                }*/

                break;
            }
        }
    }
}

std::list<KnobSerializationPtr>
ReadNodePrivate::modifiedGenericKnobs() const
{
    std::list<KnobSerializationPtr> serialized;
    const KnobsVec& knobs = _publicInterface->getKnobs();

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        bool mustSerializeKnob = false;
        // not ParamExistingInstance, which createDefaultReadNode() sets on the placeholder decoder: the first decoder
        // must guess its parameters (components, premultiplication, colorspace) from its file, also from a file that
        // doesn't exist yet, the next time the file changes (see GenericReaderPlugin::changedFilename() in openfx-io)
        if ( (*it)->isDeclaredByPlugin() && ( (*it)->getName() != kOfxIOParamExistingInstance ) &&
             isGenericKnob( (*it)->getName(), &mustSerializeKnob ) && mustSerializeKnob && (*it)->hasModifications() ) {
            serialized.push_back( std::make_shared<KnobSerialization>(*it) );
        }
    }

    return copyKnobSerializations(serialized);
}

void
ReadNodePrivate::destroyReadNode()
{
    assert( QThread::currentThread() == qApp->thread() );
    if (!embeddedPlugin) {
        return;
    }
    const EffectInstancePtr decoderEffect = embeddedPlugin->getEffectInstance();
    assert(decoderEffect);
    KnobsVec knobs = _publicInterface->getKnobs();

    // the parameters of the decoder that this node keeps for the next one (see copyKnobSerializations())
    std::list<KnobSerializationPtr> serialized;
    for (KnobsVec::iterator it = knobs.begin(); it != knobs.end(); ++it) {
        // The internal node still holds a shared ptr to the knob.
        // Since we want to keep some knobs around, ensure they do not get deleted in the destructor of the embedded node
        decoderEffect->removeKnobFromList(it->get());

        if ( !(*it)->isDeclaredByPlugin() ) {
            continue;
        }
        //If it is a knob of this ReadNode, do not destroy it
        bool isReadNodeKnob = false;
        for (std::list<KnobIWPtr>::iterator it2 = readNodeKnobs.begin(); it2 != readNodeKnobs.end(); ++it2) {
            if (it2->lock() == *it) {
                isReadNodeKnob = true;
                break;
            }
        }
        if (isReadNodeKnob) {
            continue;
        }

        //Keep pages around they will be re-used
        KnobPage* isPage = dynamic_cast<KnobPage*>( it->get() );
        if (isPage) {
            continue;
        }

        //This is a knob of the Reader plug-in

        //Serialize generic knobs and keep them around until we create a new Reader plug-in
        bool mustSerializeKnob;
        bool isGeneric = isGenericKnob( (*it)->getName(), &mustSerializeKnob );
        if (!isGeneric || mustSerializeKnob) {

            /* if (!isGeneric && !(*it)->getDefaultIsSecret()) {
             // Don't save the secret state otherwise some knobs could be invisible when cloning the serialization even if we change format
             (*it)->setSecret(false);
             }*/

            KnobSerializationPtr s = std::make_shared<KnobSerialization>(*it);
            serialized.push_back(s);
        }
        if (!isGeneric) {
            // The renders that run the decoder now (the preview of this node or of a node downstream, a Viewer, a
            // Write) read its parameters until they end: the decoder's effect, which each of them holds
            // (ReadNode::getEmbeddedReaderEffect()), keeps those deleted here until it is destroyed. The others stay in
            // this node.
            decoderEffect->retireKnob(*it);
            try {
                _publicInterface->deleteKnob(it->get(), false);
            } catch (...) {

            }
        }
    }
    genericKnobsSerialization = copyKnobSerializations(serialized);

    //This will remove the GUI of non generic parameters
    // The old decoder is still set here, so the panel keeps its ID, version and help (see
    // DockablePanel::onKnobsRecreated()) until createReadNode() refreshes it again, with the next decoder or with none when
    // none matches the file (a file edit doesn't throw there).
    _publicInterface->recreateKnobs(true);

    // Other threads see no decoder from here on (and checkDecoderCreated() reports nothing while createReadNode() runs).
    // The blocking destroy waits for the renders of the decoder: not under embeddedPluginMutex, which they may take.
    NodePtr decoder;
    {
        QMutexLocker k(&embeddedPluginMutex);
        decoder.swap(embeddedPlugin);
    }
    if (decoder) {
        decoder->destroyNode(true, false);
        // The renders that still run the decoder reach its node through its effect (see retireKnob() above). After the
        // destroy, which has taken the effect from the node: no cycle, even if the destroy throws.
        decoderEffect->keepNodeAlive();
    }
} // ReadNodePrivate::destroyReadNode

void
ReadNodePrivate::createDefaultReadNode()
{
    CreateNodeArgs args(READ_NODE_DEFAULT_READER, NodeCollectionPtr() );

    args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
    args.setProperty(kCreateNodeArgsPropSilent, true);
    args.setProperty(kCreateNodeArgsPropOutOfProject, true);
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, "defaultReadNodeReader");
    args.setProperty<NodePtr>(kCreateNodeArgsPropMetaNodeContainer, _publicInterface->getNode());
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);

    // This will avoid throwing errors when creating the reader
    args.addParamDefaultValue<bool>(kOfxIOParamExistingInstance, true);


    NodePtr node  = _publicInterface->getApp()->createNode(args);

    if (!node) {
        QString error = tr("The IO.ofx.bundle OpenFX plug-in is required to use this node, make sure it is installed.");
        throw std::runtime_error( error.toStdString() );
    }

    {
        QMutexLocker k(&embeddedPluginMutex);
        embeddedPlugin = node;
    }

    //We need to explcitly refresh the Python knobs since we attached the embedded node knobs into this node.
    _publicInterface->getNode()->declarePythonFields();

    //Destroy it to keep the default parameters
    destroyReadNode();

    separatorKnob.lock()->setSecret(true);
}

bool
ReadNodePrivate::checkDecoderCreated(double time,
                                     ViewIdx view)
{
    KnobFilePtr fileKnob = inputFileKnob.lock();

    assert(fileKnob);
    std::string pattern = fileKnob->getFileName(std::floor(time + 0.5), view);
    if ( pattern.empty() ) {
        _publicInterface->setPersistentMessage( eMessageTypeError, tr("Filename empty").toStdString() );

        return false;
    }

    NodePtr decoder;
    {
        QMutexLocker k(&embeddedPluginMutex);
        decoder = embeddedPlugin;
    }
    if ( ( decoder && !decoder->isNodeCreated() ) || ( !decoder && (creatingReadNode > 0) ) ) {
        // the main thread is creating it (see ReadNode::getEmbeddedReader()), or replacing the previous one
        // (createReadNode()): not an error
        return false;
    }
    if (!decoder) {
        QString s = tr("Decoder was not created for %1, check that the file exists and its format is supported.").arg( QString::fromUtf8( pattern.c_str() ) );
        _publicInterface->setPersistentMessage( eMessageTypeError, s.toStdString() );

        return false;
    }

    return true;
}

static std::string
getFileNameFromSerialization(const std::list<KnobSerializationPtr>& serializations)
{
    std::string filePattern;

    for (std::list<KnobSerializationPtr>::const_iterator it = serializations.begin(); it != serializations.end(); ++it) {
        if ( (*it)->getKnob()->getName() == kOfxImageEffectFileParamName ) {
            KnobStringBase* isString = dynamic_cast<KnobStringBase*>( (*it)->getKnob().get() );
            assert(isString);
            if (isString) {
                filePattern = isString->getValue();
            }
            break;
        }
    }

    return filePattern;
}

void
setPluginVersionKnob(const KnobIntPtr& versionKnob,
                     int major,
                     int minor)
{
    if (!versionKnob) {
        return;
    }
    versionKnob->blockValueChanges();
    versionKnob->setValue(major, ViewSpec(0), 0);
    versionKnob->setValue(minor, ViewSpec(0), 1);
    versionKnob->unblockValueChanges();
}

void
syncPluginVersionKnob(const KnobIntPtr& versionKnob,
                      const NodePtr& embedded,
                      const std::string& pluginID)
{
    const Plugin* plugin = embedded ? embedded->getPlugin() : 0;

    if ( plugin && (embedded->getPluginID() == pluginID) ) {
        setPluginVersionKnob( versionKnob, plugin->getMajorVersion(), plugin->getMinorVersion() );
    }
}

void
setPluginVersionCreateArgs(const KnobIntPtr& versionKnob,
                           bool userEdited,
                           const NodeSerializationPtr& serialization,
                           CreateNodeArgs* args)
{
    if (userEdited || !versionKnob) {
        return;
    }
    if (versionKnob->getValue(0) >= 0) {
        args->setProperty<int>(kCreateNodeArgsPropPluginVersion, versionKnob->getValue(0), 0);
        args->setProperty<int>(kCreateNodeArgsPropPluginVersion, versionKnob->getValue(1), 1);
    } else if ( serialization && !serialization->hasKnob( versionKnob->getName() ) ) {
        args->setProperty<int>(kCreateNodeArgsPropPluginVersion, 0, 0);
        args->setProperty<int>(kCreateNodeArgsPropPluginVersion, 0, 1);
    }
}

void
ReadNodePrivate::syncVersionKnob()
{
    KnobStringPtr pluginIDKnob = pluginIDStringKnob.lock();

    if (!pluginIDKnob) {
        return;
    }
    NodePtr decoder;
    {
        QMutexLocker k(&embeddedPluginMutex);
        decoder = embeddedPlugin;
    }
    syncPluginVersionKnob( pluginVersionKnob.lock(), decoder, pluginIDKnob->getValue() );
}

void
ReadNodePrivate::createReadNode(bool throwErrors,
                                const std::string& filename,
                                const NodeSerializationPtr& serialization,
                                bool userEdited)
{
    if (creatingReadNode) {
        return;
    }

    SetCreatingReaderRAIIFlag creatingNode__(this);
    QString qpattern = QString::fromUtf8( filename.c_str() );
    std::string ext = QtCompat::removeFileExtension(qpattern).toLower().toStdString();
    std::string readerPluginID;
    KnobStringPtr pluginIDKnob = pluginIDStringKnob.lock();
    readerPluginID = pluginIDKnob->getValue();


    if ( readerPluginID.empty() ) {
        KnobChoicePtr pluginChoiceKnob = pluginSelectorKnob.lock();
        int pluginChoice_i = pluginChoiceKnob->getValue();
        if (pluginChoice_i == 0) {
            //Use default
            readerPluginID = appPTR->getReaderPluginIDForFileType(ext);
        } else {
            std::vector<ChoiceOption> entries = pluginChoiceKnob->getEntries_mt_safe();
            if ( (pluginChoice_i >= 0) && ( pluginChoice_i < (int)entries.size() ) ) {
                readerPluginID = entries[pluginChoice_i].id;
            }
        }
    }

    // If the plug-in is the same, do not create a new decoder.
    if (embeddedPlugin && embeddedPlugin->getPluginID() == readerPluginID) {
        KnobFilePtr fileKnob = inputFileKnob.lock();
        assert(fileKnob);
        if (fileKnob) {
            // Make sure instance changed action is called on the decoder and not caught in our knobChanged handler.
            embeddedPlugin->getEffectInstance()->onKnobValueChanged_public(fileKnob.get(), eValueChangedReasonNatronInternalEdited, _publicInterface->getCurrentTime(), ViewSpec(0), true);

        }

        return;
    }
    // As in WriteNodePrivate::createWriteNode() (#1574): without a decoder (the node has no file name yet), the
    // generic knobs are those that the placeholder decoder left (see createDefaultReadNode()), and their values may
    // have been set since, e.g. a missing frame mode set from Python before the file name (#1784): the new decoder
    // resets them to its defaults, keep those values.
    const bool keepPlaceholderKnobs = !embeddedPlugin && !serialization;
    std::list<KnobSerializationPtr> placeholderKnobs;
    if (keepPlaceholderKnobs) {
        placeholderKnobs = modifiedGenericKnobs();
    }

    //Destroy any previous reader
    //This will store the serialization of the generic knobs
    destroyReadNode();

    bool defaultFallback = false;

    if (readerPluginID.empty()) {
        if (throwErrors) {
            QString message = tr("Could not find a decoder to read %1 file format")
            .arg( QString::fromUtf8( ext.c_str() ) );
            throw std::runtime_error( message.toStdString() );
        }
        defaultFallback = true;

    }

    if ( !defaultFallback && !ReadNode::isBundledReader(readerPluginID, _publicInterface->getApp()->wasProjectCreatedWithLowerCaseIDs()) ) {
        if (throwErrors) {
            QString message = tr("%1 is not a bundled reader, please create it from the Image->Readers menu or with the tab menu in the Nodegraph")
                              .arg( QString::fromUtf8( readerPluginID.c_str() ) );
            throw std::runtime_error( message.toStdString() );
        }
        defaultFallback = true;
    }


    NodePtr node;
    if (userEdited) {
        // the new decoder is the newest, and the version is unknown if there is none (#1681)
        setPluginVersionKnob(pluginVersionKnob.lock(), -1, -1);
    }

    //Find the appropriate reader
    if (readerPluginID.empty() && !serialization) {
        //Couldn't find any reader
        if ( !ext.empty() ) {
            QString message = tr("No plugin capable of decoding %1 was found.")
                              .arg( QString::fromUtf8( ext.c_str() ) );
            //Dialogs::errorDialog(tr("Read").toStdString(), message.toStdString(), false);
            if (throwErrors) {
                throw std::runtime_error( message.toStdString() );
            }
        }
        defaultFallback = true;
    } else {
        if ( readerPluginID.empty() ) {
            readerPluginID = READ_NODE_DEFAULT_READER;
        }

        CreateNodeArgs args(readerPluginID, NodeCollectionPtr() );
        args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, "internalDecoderNode");
        args.setProperty<NodePtr>(kCreateNodeArgsPropMetaNodeContainer, _publicInterface->getNode());
        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
        setPluginVersionCreateArgs(pluginVersionKnob.lock(), userEdited, serialization, &args);

        if (serialization || wasCreatedAsHiddenNode) {
            args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
            args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true); // also load deprecated plugins
        }


        node = _publicInterface->getApp()->createNode(args);

        // Set the filename value
        KnobFilePtr fileKnob;
        bool fileKnobUnchanged = false;
        if (node) {
            fileKnob = std::dynamic_pointer_cast<KnobFile>(node->getKnobByName(kOfxImageEffectFileParamName));
            if (fileKnob) {
                fileKnobUnchanged = ( fileKnob->setValue(filename) == KnobHelper::eValueChangedReturnCodeNothingChanged );
            }
        }
        {
            QMutexLocker k(&embeddedPluginMutex);
            embeddedPlugin = node;
        }
        // When the user changes the file or the decoder, the new decoder shares the filename knob
        // of this node, which already has the filename: setValue() did not change it, so the new
        // decoder did not get the instance changed action for its filename. Call it, as when the
        // decoder is the same (see above), so that it behaves as a reader given a new file (e.g.
        // ReadSVG centers its transform on the canvas instead of the project).
        // Never when a project is loaded (serialization): the decoder is created with its saved
        // parameters, which must not be reset (e.g. GenericReader's frame range), as before.
        if (fileKnobUnchanged && userEdited && !serialization) {
            node->getEffectInstance()->onKnobValueChanged_public(fileKnob.get(), eValueChangedReasonNatronInternalEdited, _publicInterface->getCurrentTime(), ViewSpec(0), true);
        }

        if (pluginIDKnob) {
            pluginIDKnob->setValue(readerPluginID);
        }
        syncVersionKnob();
        placeReadNodeKnobsInPage();

        //We need to explcitly refresh the Python knobs since we attached the embedded node knobs into this node.
        _publicInterface->getNode()->declarePythonFields();
    }


    if (!node) {
        defaultFallback = true;
    }


    if (defaultFallback) {
        createDefaultReadNode();
    }


    if (keepPlaceholderKnobs) {
        // also after the default fallback (createDefaultReadNode() reset the knobs), for the next file name
        genericKnobsSerialization = placeholderKnobs;
        cloneGenericKnobs();
        if (node) {
            // the decoder did not see these values (e.g. it enables Frame Rate for a custom frame rate)
            for (std::list<KnobSerializationPtr>::const_iterator it = placeholderKnobs.begin(); it != placeholderKnobs.end(); ++it) {
                KnobIPtr knob = _publicInterface->getKnobByName( (*it)->getName() );
                if (knob) {
                    node->getEffectInstance()->onKnobValueChanged_public(knob.get(), eValueChangedReasonNatronInternalEdited, _publicInterface->getCurrentTime(), ViewSpec(0), true);
                }
            }
        }
    } else if (lastPluginIDCreated == readerPluginID) {
        // Clone the old values of the generic knobs if we created the same decoder as before. With another decoder,
        // they get its defaults (a4f90a61a).
        cloneGenericKnobs();
    }
    lastPluginIDCreated = readerPluginID;


    NodePtr thisNode = _publicInterface->getNode();
    //Refresh accepted bitdepths on the node
    thisNode->refreshAcceptedBitDepths();

    //Refresh accepted components
    thisNode->initializeInputs();

    //This will refresh the GUI with this Reader specific parameters
    _publicInterface->recreateKnobs(true);
    // the panel also shows the ID, version and help of the new plug-in (DockablePanel::onKnobsRecreated(), #191)

    KnobIPtr knob = node ? node->getKnobByName(kOfxImageEffectFileParamName) : _publicInterface->getKnobByName(kOfxImageEffectFileParamName);
    if (knob) {
        inputFileKnob = std::dynamic_pointer_cast<KnobFile>(knob);
    }

    // If no decoder could be created (e.g. the decoder plug-in saved in the project is not installed),
    // the knobs of the default reader replaced ours and the filename was reset: restore it, so that
    // it is not lost when the project is saved, and the error message tells which file could not be read.
    if ( !node && !filename.empty() ) {
        KnobFilePtr fileKnob = inputFileKnob.lock();
        if ( fileKnob && (fileKnob->getValue() != filename) ) {
            fileKnob->setValue(filename);
        }
    }
} // ReadNodePrivate::createReadNode

void
ReadNodePrivate::refreshFileInfoVisibility(const std::string& pluginID)
{
    KnobButtonPtr fileInfos = fileInfosKnob.lock();
    KnobIPtr hasMetadataKnob = _publicInterface->getKnobByName("showMetadata");
    bool hasFfprobe = false;
    if (!hasMetadataKnob) {
        QString ffprobePath = getFFProbeBinaryPath();
        hasFfprobe = QFile::exists(ffprobePath);
    } else {
        hasMetadataKnob->setSecret(true);
    }


    if ( hasMetadataKnob || ( ReadNode::isVideoReader(pluginID) && hasFfprobe ) ) {
        fileInfos->setSecret(false);
    } else {
        fileInfos->setSecret(true);
    }
}

void
ReadNodePrivate::refreshPluginSelectorKnob()
{
    KnobFilePtr fileKnob = inputFileKnob.lock();

    assert(fileKnob);
    std::string filePattern = fileKnob->getValue();
    std::vector<ChoiceOption> entries, help;
    entries.push_back(ChoiceOption(kPluginSelectorParamEntryDefault, "", ReadNode::tr("Use the plug-in that Natron prefers for this file extension").toStdString()));

    QString qpattern = QString::fromUtf8( filePattern.c_str() );
    std::string ext = QtCompat::removeFileExtension(qpattern).toLower().toStdString();
    if ( !ext.empty() ) {
        IOPluginSetForFormat readersForFormat;
        appPTR->getReadersForFormat(ext, &readersForFormat);

        // Reverse it so that we sort them by decreasing score order
        for (IOPluginSetForFormat::reverse_iterator it = readersForFormat.rbegin(); it != readersForFormat.rend(); ++it) {
            Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8( it->pluginID.c_str() ), -1, -1, false);
            std::stringstream ss;
            ss << "Use " << plugin->getPluginLabel().toStdString() << " version ";
            ss << plugin->getMajorVersion() << "." << plugin->getMinorVersion();
            ss << " to read this file format";
            entries.push_back( ChoiceOption(plugin->getPluginID().toStdString(), "", ss.str()));
        }
    }

    KnobChoicePtr pluginChoice = pluginSelectorKnob.lock();

    pluginChoice->populateChoices(entries);
    pluginChoice->blockValueChanges();
    pluginChoice->resetToDefaultValue(0);
    pluginChoice->unblockValueChanges();
    if (entries.size() <= 2) {
        pluginChoice->setSecret(true);
    } else {
        pluginChoice->setSecret(false);
    }

    refreshFileInfoVisibility( pluginIDStringKnob.lock()->getValue() );
} // ReadNodePrivate::refreshPluginSelectorKnob

void
ReadNodePrivate::setDefaultPluginIDForFile()
{
    KnobFilePtr fileKnob = inputFileKnob.lock();

    assert(fileKnob);
    QString qpattern = QString::fromUtf8( fileKnob->getValue().c_str() );
    std::string ext = QtCompat::removeFileExtension(qpattern).toLower().toStdString();
    std::string pluginID;
    if ( !ext.empty() ) {
        pluginID = appPTR->getReaderPluginIDForFileType(ext);
    }

    KnobStringPtr pluginIDKnob = pluginIDStringKnob.lock();
    pluginIDKnob->blockValueChanges();
    pluginIDKnob->setValue(pluginID);
    pluginIDKnob->unblockValueChanges();
    syncVersionKnob();
    refreshFileInfoVisibility(pluginID);
}

void
ReadNodePrivate::refreshPluginForNewFile()
{
    KnobChoicePtr pluginChoice = pluginSelectorKnob.lock();
    std::string chosenID = pluginChoice->getActiveEntry().id;

    refreshPluginSelectorKnob();
    if ( (chosenID == kPluginSelectorParamEntryDefault) || !pluginChoice->hasOption_mt_safe(chosenID) ) {
        setDefaultPluginIDForFile();

        return;
    }
    pluginChoice->blockValueChanges();
    pluginChoice->setValueFromID(chosenID, 0);
    pluginChoice->unblockValueChanges();
    KnobStringPtr pluginIDKnob = pluginIDStringKnob.lock();
    pluginIDKnob->blockValueChanges();
    pluginIDKnob->setValue(chosenID);
    pluginIDKnob->unblockValueChanges();
    syncVersionKnob();
    refreshFileInfoVisibility(chosenID);
}

bool
ReadNode::isReader() const
{
    return true;
}

bool
ReadNode::isOutputFormatFromFile() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();

    return p ? p->isOutputFormatFromFile() : false;
}

// static
bool
ReadNode::isVideoReader(const std::string& pluginID)
{
    return (pluginID == PLUGINID_OFX_READFFMPEG);
}

bool
ReadNode::isVideoReader() const
{
    NodePtr p = getEmbeddedReader();

    return p ? isVideoReader( p->getPluginID() ) : false;
}

bool
ReadNode::isGenerator() const
{
    return true;
}

bool
ReadNode::isOutput() const
{
    return false;
}

bool
ReadNode::isMultiPlanar() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->isMultiPlanar() : EffectInstance::isMultiPlanar();
}

bool
ReadNode::isViewAware() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->isViewAware() : EffectInstance::isViewAware();
}

bool
ReadNode::supportsTiles() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->supportsTiles() : EffectInstance::supportsTiles();
}

bool
ReadNode::supportsMultiResolution() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->supportsMultiResolution() : EffectInstance::supportsMultiResolution();
}

bool
ReadNode::supportsMultipleClipDepths() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->supportsMultipleClipDepths() : EffectInstance::supportsMultipleClipDepths();
}

RenderSafetyEnum
ReadNode::renderThreadSafety() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->renderThreadSafety() : eRenderSafetyFullySafe;
}

bool
ReadNode::getCanTransform() const
{
    return false;
}

SequentialPreferenceEnum
ReadNode::getSequentialPreference() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->getSequentialPreference() : EffectInstance::getSequentialPreference();
}

EffectInstance::ViewInvarianceLevel
ReadNode::isViewInvariant() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->isViewInvariant() : EffectInstance::isViewInvariant();
}

EffectInstance::PassThroughEnum
ReadNode::isPassThroughForNonRenderedPlanes() const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->isPassThroughForNonRenderedPlanes() : EffectInstance::isPassThroughForNonRenderedPlanes();
}

bool
ReadNode::getCreateChannelSelectorKnob() const
{
    return false;
}

bool
ReadNode::isHostChannelSelectorSupported(bool* /*defaultR*/,
                                         bool* /*defaultG*/,
                                         bool* /*defaultB*/,
                                         bool* /*defaultA*/) const
{
    return false;
}

int
ReadNode::getMajorVersion() const
{ return 1; }

int
ReadNode::getMinorVersion() const
{ return 0; }

std::string
ReadNode::getPluginID() const
{ return PLUGINID_NATRON_READ; }

std::string
ReadNode::getPluginLabel() const
{ return "Read"; }

std::string
ReadNode::getPluginDescription() const
{
    return "Node used to read images or videos from disk. The image/video is identified by its filename and "
           "its extension. Unless another decoder is chosen, the one that Natron prefers for that extension is used. ";
}

void
ReadNode::getPluginGrouping(std::list<std::string>* grouping) const
{
    grouping->push_back(PLUGIN_GROUP_IMAGE);
}

int
ReadNode::getNInputs() const
{
    return 1;
}

std::string
ReadNode::getInputLabel (int /*inputNb*/) const
{
    return NATRON_READER_INPUT_NAME;
}

bool
ReadNode::isInputOptional(int /*inputNb*/) const
{
    return true;
}

bool
ReadNode::isInputMask(int /*inputNb*/) const
{
    return false;
}

void
ReadNode::addAcceptedComponents(int inputNb,
                                std::list<ImagePlaneDesc>* comps)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    // The input of this node is input 0 of the decoder, which a reader doesn't have to define (#1826)
    if ( p && ( inputNb < p->getNInputs() ) ) {
        p->addAcceptedComponents(inputNb, comps);
    } else {
        comps->push_back( ImagePlaneDesc::getRGBAComponents() );
    }
}

void
ReadNode::addSupportedBitDepth(std::list<ImageBitDepthEnum>* depths) const
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        p->addSupportedBitDepth(depths);
    } else {
        depths->push_back(eImageBitDepthFloat);
    }
}

void
ReadNode::onInputChanged(int inputNo)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    // as in addAcceptedComponents()
    if ( p && ( inputNo < p->getNInputs() ) ) {
        p->onInputChanged(inputNo);
    }
}

void
ReadNode::purgeCaches()
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        p->purgeCaches();
    }
}

StatusEnum
ReadNode::getPreferredMetadata(NodeMetadata& metadata)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    return p ? p->getPreferredMetadata(metadata) : EffectInstance::getPreferredMetadata(metadata);
}

void
ReadNode::onMetadataRefreshed(const NodeMetadata& metadata)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        p->setMetadataInternal(metadata);
        p->onMetadataRefreshed(metadata);
    }
}

void
ReadNode::initializeKnobs()
{
    KnobPagePtr controlpage = AppManager::createKnob<KnobPage>( this, tr("Controls") );
    KnobButtonPtr fileInfos = AppManager::createKnob<KnobButton>( this, tr("File Info...") );

    fileInfos->setName("fileInfo");
    fileInfos->setHintToolTip( tr("Press to display information about the file") );
    controlpage->addKnob(fileInfos);
    _imp->fileInfosKnob = fileInfos;
    _imp->readNodeKnobs.push_back(fileInfos);

    KnobChoicePtr pluginSelector = AppManager::createKnob<KnobChoice>( this, tr("Decoder") );
    pluginSelector->setAnimationEnabled(false);
    pluginSelector->setName(kNatronReadNodeParamDecodingPluginChoice);
    pluginSelector->setHintToolTip( tr("Select the internal decoder plug-in used for this file format. By default this uses "
                                       "the plug-in that Natron prefers for this file extension.") );
    pluginSelector->setEvaluateOnChange(false);
    _imp->pluginSelectorKnob = pluginSelector;
    controlpage->addKnob(pluginSelector);

    _imp->readNodeKnobs.push_back(pluginSelector);

    KnobSeparatorPtr separator = AppManager::createKnob<KnobSeparator>( this, tr("Decoder Options") );
    separator->setName("decoderOptionsSeparator");
    separator->setHintToolTip( tr("Below can be found parameters that are specific to the Reader plug-in.") );
    controlpage->addKnob(separator);
    _imp->separatorKnob = separator;
    _imp->readNodeKnobs.push_back(separator);

    KnobStringPtr pluginID = AppManager::createKnob<KnobString>( this, tr("PluginID") );
    pluginID->setAnimationEnabled(false);
    pluginID->setName(kNatronReadNodeParamDecodingPluginID);
    pluginID->setSecretByDefault(true);
    controlpage->addKnob(pluginID);
    _imp->pluginIDStringKnob = pluginID;
    _imp->readNodeKnobs.push_back(pluginID);

    KnobIntPtr pluginVersion = AppManager::createKnob<KnobInt>( this, tr("Plugin Version"), 2 );
    pluginVersion->setAnimationEnabled(false);
    pluginVersion->setName(kNatronReadNodeParamDecodingPluginVersion);
    pluginVersion->setDefaultValue(-1, 0);
    pluginVersion->setDefaultValue(-1, 1);
    pluginVersion->setSecretByDefault(true);
    controlpage->addKnob(pluginVersion);
    _imp->pluginVersionKnob = pluginVersion;
    _imp->readNodeKnobs.push_back(pluginVersion);
}

void
ReadNode::onEffectCreated(bool mayCreateFileDialog,
                          const CreateNodeArgs& args)
{
    //If we already loaded the Reader, do not do anything
    NodePtr p = getEmbeddedReader();
    if (p) {
        // Ensure the plug-in ID knob has the same value as the created reader:
        // The reader might have been created in onKnobsAboutToBeLoaded() however the knobs
        // get loaded afterwards and the plug-in ID could not reflect the underlying plugin
        KnobStringPtr pluginIDKnob = _imp->pluginIDStringKnob.lock();
        if (pluginIDKnob) {
            pluginIDKnob->setValue(p->getPluginID());
        }
        _imp->syncVersionKnob();
        return;
    }

    _imp->wasCreatedAsHiddenNode = args.getProperty<bool>(kCreateNodeArgsPropNoNodeGUI);

    bool throwErrors = false;
    std::string pattern;

    if (mayCreateFileDialog) {
        if ( !getApp()->isBackground() ) {
            pattern = getApp()->openImageFileDialog();

            // File dialog was closed, ignore
            if ( pattern.empty() ) {
                throw std::runtime_error("");
            }
        }

        //The user selected a file, if it fails to read do not create the node
        throwErrors = true;
    } else {
        std::vector<std::string> defaultParamValues = args.getPropertyN<std::string>(kCreateNodeArgsPropNodeInitialParamValues);
        std::vector<std::string>::iterator foundFileName  = std::find(defaultParamValues.begin(), defaultParamValues.end(), std::string(kOfxImageEffectFileParamName));
        if (foundFileName != defaultParamValues.end()) {
            std::string propName(kCreateNodeArgsPropParamValue);
            propName += "_";
            propName += kOfxImageEffectFileParamName;
            pattern = args.getProperty<std::string>(propName);
        }
        if ( pattern.empty() ) {
            // The node may have been loaded from a project although no decoder could be created
            // (see onKnobsAboutToBeLoaded()): keep the filename that was loaded.
            KnobFilePtr fileKnob = _imp->inputFileKnob.lock();
            if (fileKnob) {
                pattern = fileKnob->getValue();
            }
        }
    }
    _imp->createReadNode( throwErrors, pattern, NodeSerializationPtr() );
    _imp->refreshPluginSelectorKnob();
}

void
ReadNode::onKnobsAboutToBeLoaded(const NodeSerializationPtr& serialization)
{
    assert(serialization);
    NodePtr node = getNode();

    //Load the pluginID and its version to create first.
    node->loadKnob( _imp->pluginIDStringKnob.lock(), *serialization );
    node->loadKnob( _imp->pluginVersionKnob.lock(), *serialization );

    std::string filename = getFileNameFromSerialization( serialization->getKnobsValues() );
    //Create the Reader with the serialization
    _imp->createReadNode(false, filename, serialization);
    _imp->refreshPluginSelectorKnob();
}

// Node::loadKnobs() does not call knobChanged(): e.g. the project values loaded on a Read that a
// PyPlug script created must not change the version, which is the one of the decoder (#1681)
void
ReadNode::onKnobsLoaded()
{
    if ( getEmbeddedReader() ) {
        _imp->syncVersionKnob();
    }
}

bool
ReadNode::knobChanged(KnobI* k,
                      ValueChangedReasonEnum reason,
                      ViewSpec view,
                      double time,
                      bool originatedFromMainThread)
{
    bool ret =  true;

    if ( ( k == _imp->inputFileKnob.lock().get() ) && (reason != eValueChangedReasonTimeChanged) ) {

        NodePtr hasMaster = getNode()->getMasterNode();
        if (hasMaster) {
            // Unslave all knobs since we are going to remove some and recreate others
            unslaveAllKnobs();
        }
        if (_imp->creatingReadNode) {
            EffectInstancePtr p = getEmbeddedReaderEffect();
            if (p) {
                p->knobChanged(k, reason, view, time, originatedFromMainThread);
            }

            return false;
        }
        try {
            _imp->refreshPluginForNewFile();
        } catch (const std::exception& e) {
            setPersistentMessage( eMessageTypeError, e.what() );
        }

        KnobFilePtr fileKnob = _imp->inputFileKnob.lock();
        assert(fileKnob);
        std::string filename = fileKnob->getValue();
        try {
            _imp->createReadNode( false, filename, NodeSerializationPtr(), true /*userEdited*/ );
        } catch (const std::exception& e) {
            setPersistentMessage( eMessageTypeError, e.what() );
        }
        if (hasMaster) {
            slaveAllKnobs(hasMaster->getEffectInstance().get(), false);
        }
    } else if ( k == _imp->pluginSelectorKnob.lock().get() ) {
        KnobStringPtr pluginIDKnob = _imp->pluginIDStringKnob.lock();
        std::string entry = _imp->pluginSelectorKnob.lock()->getActiveEntry().id;
        if ( entry == pluginIDKnob->getValue() ) {
            return false;
        }

        if (entry == "Default") {
            entry.clear();
        }

        pluginIDKnob->setValue(entry);

        KnobFilePtr fileKnob = _imp->inputFileKnob.lock();
        assert(fileKnob);
        std::string filename = fileKnob->getValue();

        try {
            _imp->createReadNode( false, filename, NodeSerializationPtr(), true /*userEdited*/ );
        } catch (const std::exception& e) {
            setPersistentMessage( eMessageTypeError, e.what() );
        }
        // createReadNode() calls the instance changed action of the filename on the decoder, whether
        // it was kept or replaced: don't call it twice (e.g. ReadFFmpeg would probe the file twice).
        

        _imp->refreshFileInfoVisibility(entry);
    } else if ( k == _imp->pluginVersionKnob.lock().get() ) {
        // e.g. set by a PyPlug script after the decoder was created: the version is always the one
        // of the decoder (#1681). Without the decoder of the plug-in ID (it could not be created), the
        // value is kept, and the next load asks for that version.
        if ( !_imp->creatingReadNode && getEmbeddedReader() ) {
            _imp->syncVersionKnob();
        }
    } else if ( k == _imp->fileInfosKnob.lock().get() ) {
        NodePtr p = getEmbeddedReader();
        if (!p) {
            return false;
        }


        KnobIPtr hasMetadataKnob = p->getKnobByName("showMetadata");
        if (hasMetadataKnob) {
            KnobButton* showMetasKnob = dynamic_cast<KnobButton*>( hasMetadataKnob.get() );
            if (showMetasKnob) {
                showMetasKnob->trigger();
            }
        } else {
            if ( ReadNode::isVideoReader( p->getPluginID() ) ) {
                QString ffprobePath = ReadNodePrivate::getFFProbeBinaryPath();
                if( !QFile::exists(ffprobePath) ) {
                    // Not an exception: nothing catches it when a script presses the button (which is hidden without
                    // ffprobe), and it ends NatronRenderer.
                    Dialogs::errorDialog( getNode()->getLabel(), tr("Cannot show the file information: %1 does not exist.").arg(ffprobePath).toStdString() );

                    return true;
                }
                QProcess proc;
                QStringList ffprobeArgs;
                ffprobeArgs << QString::fromUtf8("-show_streams");
                KnobFilePtr fileKnob = _imp->inputFileKnob.lock();
                assert(fileKnob);
                std::string filename = fileKnob->getValue();
                getApp()->getProject()->canonicalizePath(filename); // substitute project variables
                ffprobeArgs << QString::fromUtf8( filename.c_str() );
                proc.start(ffprobePath, ffprobeArgs);
                proc.waitForFinished();

                QString procStdError = QString::fromUtf8( proc.readAllStandardError() );
                QString procStdOutput = QString::fromUtf8( proc.readAllStandardOutput() );
                Dialogs::informationDialog( getNode()->getLabel(), procStdError.toStdString() + procStdOutput.toStdString() );
            }
        }
    } else {
        ret = false;
    }

    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (!ret && p) {
        ret |= p->knobChanged(k, reason, view, time, originatedFromMainThread);
    }

    return ret;
} // ReadNode::knobChanged

StatusEnum
ReadNode::getRegionOfDefinition(U64 hash,
                                double time,
                                const RenderScale & scale,
                                ViewIdx view,
                                RectD* rod)
{
    if ( !_imp->checkDecoderCreated(time, view) ) {
        return eStatusFailed;
    }
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        return p->getRegionOfDefinition(hash, time, scale, view, rod);
    } else {
        return eStatusFailed;
    }
}

void
ReadNode::getFrameRange(double *first,
                        double *last)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        return p->getFrameRange(first, last);
    } else {
        *first = *last = 1;
    }
}

EffectInstance::ComponentsNeededStatusEnum
ReadNode::getComponentsNeededAndProduced(double time,
                                         ViewIdx view,
                                         EffectInstance::ComponentsNeededMap* comps,
                                         double* passThroughTime,
                                         int* passThroughView,
                                         int* passThroughInput)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        return p->getComponentsNeededAndProduced(time, view, comps, passThroughTime, passThroughView, passThroughInput);
    }

    return eComponentsNeededStatusOK;
}

StatusEnum
ReadNode::beginSequenceRender(double first,
                              double last,
                              double step,
                              bool interactive,
                              const RenderScale & scale,
                              bool isSequentialRender,
                              bool isRenderResponseToUserInteraction,
                              bool draftMode,
                              ViewIdx view,
                              bool isOpenGLRender,
                              void* glContextData)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        return p->beginSequenceRender(first, last, step, interactive, scale, isSequentialRender, isRenderResponseToUserInteraction, draftMode, view, isOpenGLRender, glContextData);
    } else {
        return eStatusFailed;
    }
}

StatusEnum
ReadNode::endSequenceRender(double first,
                            double last,
                            double step,
                            bool interactive,
                            const RenderScale & scale,
                            bool isSequentialRender,
                            bool isRenderResponseToUserInteraction,
                            bool draftMode,
                            ViewIdx view,
                            bool isOpenGLRender,
                            void* glContextData)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        return p->endSequenceRender(first, last, step, interactive, scale, isSequentialRender, isRenderResponseToUserInteraction, draftMode, view, isOpenGLRender, glContextData);
    } else {
        return eStatusFailed;
    }
}

StatusEnum
ReadNode::render(const RenderActionArgs& args)
{
    if ( !_imp->checkDecoderCreated(args.time, args.view) ) {
        return eStatusFailed;
    }

    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        return p->render(args);
    } else {
        return eStatusFailed;
    }
}

void
ReadNode::getRegionsOfInterest(double time,
                               const RenderScale & scale,
                               const RectD & outputRoD,    //!< full RoD in canonical coordinates
                               const RectD & renderWindow,    //!< the region to be rendered in the output image, in Canonical Coordinates
                               ViewIdx view,
                               RoIMap* ret)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        p->getRegionsOfInterest(time, scale, outputRoD, renderWindow, view, ret);
    }
}

FramesNeededMap
ReadNode::getFramesNeeded(double time,
                          ViewIdx view)
{
    EffectInstancePtr p = getEmbeddedReaderEffect();
    if (p) {
        return p->getFramesNeeded(time, view);
    } else {
        return FramesNeededMap();
    }
}

// Overlay interacts.
// The OFX overlay interact belongs to the embedded reader plug-in (it is created when the embedded node
// is loaded, see Node::load()), but the viewer only asks the nodes that have a settings panel,
// i.e. this ReadNode. Forward every overlay action to the embedded effect through its _public
// function, so that the embedded effect handles its own render scale, recursion and
// "doing interact action" state (which its interact uses to redraw and to get its render scale).
// The embedded reader may change when the file type changes: it is fetched on every call, and the
// new one gets its viewport before each draw or event (see setCurrentViewportForOverlays).

void
ReadNode::destroyEmbeddedReader()
{
    assert( QThread::currentThread() == qApp->thread() );
    // Other threads see no decoder from here on, as in ReadNodePrivate::destroyReadNode(): the forwarders give their
    // defaults. A thread that got the decoder just before gets its effect from getEmbeddedReaderEffect(), null once the
    // decoder is destroyed.
    NodePtr decoder;
    {
        QMutexLocker k(&_imp->embeddedPluginMutex);
        decoder.swap(_imp->embeddedPlugin);
    }
    if (decoder) {
        // The renders that still run the decoder (a Viewer's or a preview's, which this node's destroy doesn't wait
        // for) reach its node through its effect, as in ReadNodePrivate::destroyReadNode(). A destroy that is deferred
        // (a Python callback runs, or the decoder processes) leaves the effect in the node until it ends: the two hold
        // each other until then, as the node and its watcher already do (if no event loop ends it, at exit, neither
        // pair is freed).
        const EffectInstancePtr decoderEffect = decoder->getEffectInstance();
        decoder->destroyNode(false /*blockingDestroy: it renders only for this node*/, false /*autoReconnect*/);
        if (decoderEffect) {
            decoderEffect->keepNodeAlive();
        }
    }
}

// The effect of the decoder, or null: none, or one that is being destroyed
EffectInstancePtr
ReadNode::getEmbeddedReaderEffect() const
{
    NodePtr p = getEmbeddedReader();

    return p ? p->getEffectInstance() : EffectInstancePtr();
}

bool
ReadNode::hasOverlay() const
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->hasOverlay() : false;
}

bool
ReadNode::getOverlayCursor(CursorEnum* cursor,
                           std::string* customImage,
                           int* hotSpotX,
                           int* hotSpotY) const
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->getOverlayCursor(cursor, customImage, hotSpotX, hotSpotY) : false;
}

void
ReadNode::onInteractViewportSelectionCleared(KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    if (effect) {
        effect->onInteractViewportSelectionCleared(modifiers);
    }
}

void
ReadNode::onInteractViewportSelectionUpdated(const RectD& rectangle,
                                             bool onRelease,
                                             KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    if (effect) {
        effect->onInteractViewportSelectionUpdated(rectangle, onRelease, modifiers);
    }
}

void
ReadNode::setCurrentViewportForOverlays(OverlaySupport* viewport)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    if (effect) {
        effect->setCurrentViewportForOverlays_public(viewport);
    }
}

void
ReadNode::setInteractColourPicker(const OfxRGBAColourD& color,
                                  bool setColor,
                                  bool hasColor)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    // Not setInteractColourPicker_public(): the parameter interacts were already updated by ours,
    // since the knobs of the embedded reader are also the knobs of this node.
    if (effect) {
        effect->setInteractColourPicker(color, setColor, hasColor);
    }
}

void
ReadNode::drawOverlay(double time,
                      const RenderScale & renderScale,
                      ViewIdx view)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    if (effect) {
        effect->drawOverlay_public(time, renderScale, view);
    }
}

bool
ReadNode::onOverlayPenDown(double time,
                           const RenderScale & renderScale,
                           ViewIdx view,
                           const QPointF & viewportPos,
                           const QPointF & pos,
                           double pressure,
                           double timestamp,
                           PenType pen,
                           KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayPenDown_public(time, renderScale, view, viewportPos, pos, pressure, timestamp, pen, modifiers) : false;
}

bool
ReadNode::onOverlayPenDoubleClicked(double time,
                                    const RenderScale & renderScale,
                                    ViewIdx view,
                                    const QPointF & viewportPos,
                                    const QPointF & pos)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayPenDoubleClicked_public(time, renderScale, view, viewportPos, pos) : false;
}

bool
ReadNode::onOverlayPenMotion(double time,
                             const RenderScale & renderScale,
                             ViewIdx view,
                             const QPointF & viewportPos,
                             const QPointF & pos,
                             double pressure,
                             double timestamp,
                             KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayPenMotion_public(time, renderScale, view, viewportPos, pos, pressure, timestamp, modifiers) : false;
}

bool
ReadNode::onOverlayPenUp(double time,
                         const RenderScale & renderScale,
                         ViewIdx view,
                         const QPointF & viewportPos,
                         const QPointF & pos,
                         double pressure,
                         double timestamp,
                         KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayPenUp_public(time, renderScale, view, viewportPos, pos, pressure, timestamp, modifiers) : false;
}

bool
ReadNode::onOverlayKeyDown(double time,
                           const RenderScale & renderScale,
                           ViewIdx view,
                           Key key,
                           KeyboardModifiers modifiers,
                           const QString& keyText)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayKeyDown_public(time, renderScale, view, key, modifiers, keyText) : false;
}

bool
ReadNode::onOverlayKeyUp(double time,
                         const RenderScale & renderScale,
                         ViewIdx view,
                         Key key,
                         KeyboardModifiers modifiers,
                         const QString& keyText)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayKeyUp_public(time, renderScale, view, key, modifiers, keyText) : false;
}

bool
ReadNode::onOverlayKeyRepeat(double time,
                             const RenderScale & renderScale,
                             ViewIdx view,
                             Key key,
                             KeyboardModifiers modifiers,
                             const QString& keyText)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayKeyRepeat_public(time, renderScale, view, key, modifiers, keyText) : false;
}

bool
ReadNode::onOverlayFocusGained(double time,
                               const RenderScale & renderScale,
                               ViewIdx view)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayFocusGained_public(time, renderScale, view) : false;
}

bool
ReadNode::onOverlayFocusLost(double time,
                             const RenderScale & renderScale,
                             ViewIdx view)
{
    EffectInstancePtr effect = getEmbeddedReaderEffect();

    return effect ? effect->onOverlayFocusLost_public(time, renderScale, view) : false;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_ReadNode.cpp"
