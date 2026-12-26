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

#include "WriteNode.h"

#include <limits>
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
#include <QMutex>
CLANG_DIAG_ON(deprecated)
CLANG_DIAG_ON(uninitialized)

#include <ofxNatron.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Node.h"
#include "Engine/KnobTypes.h"
#include "Engine/KnobFile.h"
#include "Engine/NodeSerialization.h"
#include "Engine/KnobSerialization.h" // createDefaultValueForParam
#include "Engine/OutputSchedulerThread.h"
#include "Engine/Plugin.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/Settings.h"

//The plug-in that is instantiated whenever this node is created and doesn't point to any valid or known extension
#define WRITE_NODE_DEFAULT_WRITER PLUGINID_OFX_WRITEOIIO
#define kPluginSelectorParamEntryDefault "Default"

NATRON_NAMESPACE_ENTER

//Generic Writer
#define kParamFilename kOfxImageEffectFileParamName
#define kParamProxy kOfxImageEffectProxyParamName
#define kParamProxyScale kNatronWriterParamProxyScale
#define kParamOutputFormat kNatronParamFormatChoice
#define kParamFormatType "formatType"
#define kParamFormatSize kNatronParamFormatSize
#define kParamFormatPar kNatronParamFormatPar
#define kParamFrameRange "frameRange"
#define kParamFirstFrame "firstFrame"
#define kParamLastFrame "lastFrame"
#define kParamInputPremult "inputPremult"
#define kParamClipInfo "clipInfo"
#define kParamOutputSpaceLabel "File Colorspace"
#define kParamClipToProject "clipToProject"
#define kNatronOfxParamProcessR      "NatronOfxParamProcessR"
#define kNatronOfxParamProcessG      "NatronOfxParamProcessG"
#define kNatronOfxParamProcessB      "NatronOfxParamProcessB"
#define kNatronOfxParamProcessA      "NatronOfxParamProcessA"
#define kParamOutputSpaceSet "ocioOutputSpaceSet"

//Generic OCIO
#define kOCIOParamConfigFile "ocioConfigFile"
#define kOCIOParamInputSpace "ocioInputSpace"
#define kOCIOParamOutputSpace "ocioOutputSpace"
#define kOCIOParamInputSpaceChoice "ocioInputSpaceIndex"
#define kOCIOParamOutputSpaceChoice "ocioOutputSpaceIndex"
#define kOCIOHelpButton "ocioHelp"
#define kOCIOHelpLooksButton "ocioHelpLooks"
#define kOCIOHelpDisplaysButton "ocioHelpDisplays"
#define kOCIOParamContext "Context"

/*
   These are names of knobs that are defined in GenericWriter and that should stay on the interface
   no matter what the internal Reader is.
 */
struct GenericKnob
{
    const char* scriptName;
    bool mustKeepValue;
    // the value is kept also when another encoder replaces the encoder (the others get its defaults then, a4f90a61a)
    bool keepWhateverTheEncoder;
};

static GenericKnob genericWriterKnobNames[] =
{
    {kParamFilename, false, false},
    // keep: the Proxy File that the renders at a render scale write to, and the render scale it is for, are the user's,
    // whatever the encoder of the File
    {kParamProxy, true, true},
    {kParamProxyScale, true, true},
    {kParamOutputFormat, true, false},
    {kParamFormatType, true, false},
    {kParamFormatSize, true, false},
    {kParamFormatPar, true, false},
    {kParamFrameRange, true, false},
    {kParamFirstFrame, true, false},
    {kParamLastFrame, true, false},
    {kParamInputPremult, true, false}, // keep: don't change useful params behind the user's back
    {kParamClipInfo, false, false},
    {kParamOutputSpaceLabel, false, false},
    {kParamClipToProject, true, false}, // keep: don't change useful params behind the user's back
    {kNatronOfxParamProcessR, true, false},
    {kNatronOfxParamProcessG, true, false},
    {kNatronOfxParamProcessB, true, false},
    {kNatronOfxParamProcessA, true, false},
    {kParamOutputSpaceSet, true, false}, // keep: don't change useful params behind the user's back
    {kOfxIOParamExistingInstance, true, false}, // don't automatically set parameters when changing the filename, see GenericWriterPlugin::outputFileChanged()


    {kOCIOParamConfigFile, true, false},
    {kOCIOParamInputSpace, true, false}, // keep: don't change useful params behind the user's back
    {kOCIOParamOutputSpace, false, false}, // don't keep: depends on format
    {kOCIOParamInputSpaceChoice, true, false},
    {kOCIOParamOutputSpaceChoice, false, false},
    {kOCIOHelpButton, false, false},
    {kOCIOHelpLooksButton, false, false},
    {kOCIOHelpDisplaysButton, false, false},
    {kOCIOParamContext, false, false},
    {0, false, false}
};
static bool
isGenericKnob(const std::string& knobName,
              bool *mustSerialize,
              bool *keepWhateverTheEncoder = nullptr)
{
    int i = 0;

    while (genericWriterKnobNames[i].scriptName) {
        if (genericWriterKnobNames[i].scriptName == knobName) {
            *mustSerialize = genericWriterKnobNames[i].mustKeepValue;
            if (keepWhateverTheEncoder) {
                *keepWhateverTheEncoder = genericWriterKnobNames[i].keepWhateverTheEncoder;
            }

            return true;
        }
        ++i;
    }

    return false;
}

bool
WriteNode::isBundledWriter(const std::string& pluginID,
                           bool wasProjectCreatedWithLowerCaseIDs)
{
    if (wasProjectCreatedWithLowerCaseIDs) {
        // Natron 1.x has plugin ids stored in lowercase
        return ( StrUtils::iequals(pluginID, PLUGINID_OFX_WRITEOIIO) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_WRITEFFMPEG) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_WRITEPFM) ||
                 StrUtils::iequals(pluginID, PLUGINID_OFX_WRITEPNG) );
    }

    return (pluginID == PLUGINID_OFX_WRITEOIIO ||
            pluginID == PLUGINID_OFX_WRITEFFMPEG ||
            pluginID == PLUGINID_OFX_WRITEPFM ||
            pluginID == PLUGINID_OFX_WRITEPNG);
}

bool
WriteNode::isBundledWriter(const std::string& pluginID)
{
    return isBundledWriter( pluginID, getApp()->wasProjectCreatedWithLowerCaseIDs() );
}

struct WriteNodePrivate
{
    Q_DECLARE_TR_FUNCTIONS(WriteNode)

public:
    WriteNode* _publicInterface;

private:
    // The encoder and the node that reads the rendered files back. The main thread replaces them (a new file name or
    // encoder) while the scheduler and render threads read them (getEmbeddedWriter(), getFrameRange(),
    // onSequenceRenderStarted(), ...): always through the accessors below, which hold embeddedNodesMutex only for the
    // copy. It is never held while calling anything else, so it can't take part in a lock-order inversion.
    mutable QMutex embeddedNodesMutex;
    NodeWPtr embeddedPlugin, readBackNode;

public:
    // Set once, when the encoder is first created (see createWriteNode()), before the node can render.
    NodeWPtr inputNode, outputNode;
    std::list<KnobSerializationPtr> genericKnobsSerialization;
    KnobOutputFileWPtr outputFileKnob;

    //Thiese are knobs owned by the ReadNode and not the Reader
    KnobIntWPtr frameIncrKnob;
    KnobBoolWPtr readBackKnob;
    KnobChoiceWPtr pluginSelectorKnob;
    KnobStringWPtr pluginIDStringKnob;
    KnobIntWPtr pluginVersionKnob;
    KnobSeparatorWPtr separatorKnob;
    KnobButtonWPtr renderButtonKnob;
    std::list<KnobIWPtr> writeNodeKnobs;

    //MT only
    int creatingWriteNode;

    // Plugin-ID of the last read node created.
    // If this is different, we do not load serialized knobs
    std::string lastPluginIDCreated;


    WriteNodePrivate(WriteNode* publicInterface)
    : _publicInterface(publicInterface)
    , embeddedNodesMutex()
    , embeddedPlugin()
    , readBackNode()
    , inputNode()
    , outputNode()
    , genericKnobsSerialization()
    , outputFileKnob()
    , frameIncrKnob()
    , pluginSelectorKnob()
    , pluginIDStringKnob()
    , pluginVersionKnob()
    , separatorKnob()
    , renderButtonKnob()
    , writeNodeKnobs()
    , creatingWriteNode(0)
    , lastPluginIDCreated()
    {
    }

    NodePtr getEmbeddedPlugin() const
    {
        QMutexLocker k(&embeddedNodesMutex);

        return embeddedPlugin.lock();
    }

    void setEmbeddedPlugin(const NodePtr& node)
    {
        QMutexLocker k(&embeddedNodesMutex);

        embeddedPlugin = node;
    }

    NodePtr getReadBackNode() const
    {
        QMutexLocker k(&embeddedNodesMutex);

        return readBackNode.lock();
    }

    void setReadBackNode(const NodePtr& node)
    {
        QMutexLocker k(&embeddedNodesMutex);

        readBackNode = node;
    }

    void placeWriteNodeKnobsInPage();

    void createReadNodeAndConnectGraph(const std::string& filename);

    /**
     * @param userEdited True when called from knobChanged() because the file or the encoder was
     * changed (not when the node is created or loaded): a new encoder then gets the instance changed
     * action of its filename (see the implementation).
     **/
    void createWriteNode(bool throwErrors, const std::string& filename, const NodeSerializationPtr& serialization,
                         bool userEdited = false);

    // syncPluginVersionKnob() for the encoder
    void syncVersionKnob();

    void destroyWriteNode();

    /**
     * @brief A copy of the serializations of the generic knobs that destroyWriteNode() keeps, and that differ from
     * their default, for cloneGenericKnobs().
     **/
    std::list<KnobSerializationPtr> modifiedGenericKnobs() const;

    // onlyKeptWhateverTheEncoder: only the knobs whose value is kept whatever the encoder (GenericKnob)
    void cloneGenericKnobs(bool onlyKeptWhateverTheEncoder = false);

    // As ReadNodePrivate::refreshPluginSelectorKnob() and setDefaultPluginIDForFile(), for the encoder (#1825)
    void refreshPluginSelectorKnob();

    void setDefaultPluginIDForFile();

    // The user chose another file: as ReadNodePrivate::refreshPluginForNewFile(), for the encoder
    void refreshPluginForNewFile();

    void createDefaultWriteNode();


    void setReadNodeOriginalFrameRange();
};


class SetCreatingWriterRAIIFlag
{
    WriteNodePrivate* _p;

public:

    SetCreatingWriterRAIIFlag(WriteNodePrivate* p)
        : _p(p)
    {
        ++p->creatingWriteNode;
    }

    ~SetCreatingWriterRAIIFlag()
    {
        --_p->creatingWriteNode;
    }
};


WriteNode::WriteNode(NodePtr n)
    : NodeGroup(n)
    , _imp( new WriteNodePrivate(this) )
{
    setSupportsRenderScaleMaybe(eSupportsYes);
}

WriteNode::~WriteNode()
{
}

NodePtr
WriteNode::getEmbeddedWriter() const
{
    const NodePtr encoder = _imp->getEmbeddedPlugin();
    // As ReadNode::getEmbeddedReader(): other threads see a new encoder only once the main thread has created it.
    if ( encoder && !encoder->isNodeCreated() && qApp && ( QThread::currentThread() != qApp->thread() ) ) {
        return NodePtr();
    }

    return encoder;
}

void
WriteNode::recreateEncoderFromSerialization(const NodeSerializationPtr& serialization)
{
    assert(serialization);
    // as ReadNode::recreateDecoderFromSerialization()
    const KnobChanges_RAII changes(this);
    _imp->destroyWriteNode();
    _imp->lastPluginIDCreated.clear();
    onKnobsAboutToBeLoaded(serialization);
    getNode()->loadKnobs( *serialization, false, getEmbeddedWriter() );
    onKnobsLoaded();
}

void
WriteNode::setEmbeddedWriter(const NodePtr& node)
{
    _imp->setEmbeddedPlugin(node);
}

void
WriteNodePrivate::placeWriteNodeKnobsInPage()
{
    KnobIPtr pageKnob = _publicInterface->getKnobByName("Controls");
    KnobPage* isPage = dynamic_cast<KnobPage*>( pageKnob.get() );

    if (!isPage) {
        return;
    }
    for (std::list<KnobIWPtr>::iterator it = writeNodeKnobs.begin(); it != writeNodeKnobs.end(); ++it) {
        KnobIPtr knob = it->lock();
        knob->setParentKnob( KnobIPtr() );
        isPage->removeKnob( knob.get() );
    }
    KnobsVec children = isPage->getChildren();
    int index = -1;
    for (std::size_t i = 0; i < children.size(); ++i) {
        if (children[i]->getName() == kParamLastFrame) {
            index = i;
            break;
        }
    }
    if (index != -1) {
        ++index;
        for (std::list<KnobIWPtr>::iterator it = writeNodeKnobs.begin(); it != writeNodeKnobs.end(); ++it) {
            KnobIPtr knob = it->lock();
            isPage->insertKnob(index, knob);
            ++index;
        }
    }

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

    //Set the render button as the last knob
    KnobButtonPtr renderB = renderButtonKnob.lock();
    if (renderB) {
        renderB->setParentKnob( KnobIPtr() );
        isPage->removeKnob( renderB.get() );
        isPage->addKnob(renderB);
    }
}

void
WriteNodePrivate::cloneGenericKnobs(bool onlyKeptWhateverTheEncoder)
{
    const KnobsVec& knobs = _publicInterface->getKnobs();

    for (std::list<KnobSerializationPtr>::iterator it = genericKnobsSerialization.begin(); it != genericKnobsSerialization.end(); ++it) {
        KnobIPtr serializedKnob = (*it)->getKnob();
        bool mustSerializeKnob = false;
        bool keepWhateverTheEncoder = false;
        if ( onlyKeptWhateverTheEncoder &&
             ( !isGenericKnob(serializedKnob->getName(), &mustSerializeKnob, &keepWhateverTheEncoder) || !keepWhateverTheEncoder ) ) {
            continue;
        }
        for (KnobsVec::const_iterator it2 = knobs.begin(); it2 != knobs.end(); ++it2) {
            if ( (*it2)->getName() == serializedKnob->getName() ) {
                KnobChoice* isChoice = dynamic_cast<KnobChoice*>( (*it2).get() );
                KnobChoice* choiceSerialized = dynamic_cast<KnobChoice*>( serializedKnob.get() );;
                if (isChoice && choiceSerialized) {
                    const ChoiceExtraData* choiceData = dynamic_cast<const ChoiceExtraData*>( (*it)->getExtraData() );
                    assert(choiceData);
                    if (choiceData) {
                        std::string optionID = choiceData->_choiceString;
                        // first, try to get the id the easy way ( see choiceMatch() )
                        int id = isChoice->choiceRestorationId(choiceSerialized, optionID);
//#pragma message WARN("TODO: choice id filters")
                        //if (id < 0) {
                        //    // no luck, try the filters
                        //    filterKnobChoiceOptionCompat(getPluginID(), serialization.getPluginMajorVersion(), serialization.getPluginMinorVersion(), projectInfos.vMajor, projectInfos.vMinor, projectInfos.vRev, serializedName, &optionID);
                        //    id = isChoice->choiceRestorationId(choiceSerialized, optionID);
                        //}
                        isChoice->choiceRestoration(choiceSerialized, optionID, id, choiceData->_dimensionChoiceStrings);
                    }
                } else {
                    (*it2)->clone( serializedKnob.get() );
                }
                /*(*it2)->setSecret( serializedKnob->getIsSecret() );
                if ( (*it2)->getDimension() == serializedKnob->getDimension() ) {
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
WriteNodePrivate::modifiedGenericKnobs() const
{
    std::list<KnobSerializationPtr> serialized;
    const KnobsVec& knobs = _publicInterface->getKnobs();

    for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        bool mustSerializeKnob = false;
        if ( (*it)->isDeclaredByPlugin() && isGenericKnob( (*it)->getName(), &mustSerializeKnob ) && mustSerializeKnob &&
             (*it)->hasModifications() ) {
            serialized.push_back( std::make_shared<KnobSerialization>(*it) );
        }
    }

    return copyKnobSerializations(serialized);
}

void
WriteNodePrivate::destroyWriteNode()
{
    assert( QThread::currentThread() == qApp->thread() );
    NodePtr embeddedNode = getEmbeddedPlugin();
    if (!embeddedNode) {
        return;
    }

    KnobsVec knobs = _publicInterface->getKnobs();

    std::list<KnobSerializationPtr> serialized;
    try {
        for (KnobsVec::iterator it = knobs.begin(); it != knobs.end(); ++it) {

            // The internal node still holds a shared ptr to the knob.
            // Since we want to keep some knobs around, ensure they do not get deleted in the destructor of the embedded node
            embeddedNode->getEffectInstance()->removeKnobFromList(it->get());

            if ( !(*it)->isDeclaredByPlugin() ) {
                continue;
            }

            //If it is a knob of this WriteNode, do not destroy it
            bool isWriteNodeKnob = false;
            for (std::list<KnobIWPtr>::iterator it2 = writeNodeKnobs.begin(); it2 != writeNodeKnobs.end(); ++it2) {
                if (it2->lock() == *it) {
                    isWriteNodeKnob = true;
                    break;
                }
            }
            if (isWriteNodeKnob) {
                continue;
            }

            //Keep pages around they will be re-used
            KnobPage* isPage = dynamic_cast<KnobPage*>( it->get() );
            if (isPage) {
                continue;
            }

            //This is a knob of the Writer plug-in

            //Serialize generic knobs and keep them around until we create a new Writer plug-in
            bool mustSerializeKnob;
            bool isGeneric = isGenericKnob( (*it)->getName(), &mustSerializeKnob );
            if (!isGeneric || mustSerializeKnob) {

                /*if (!isGeneric && !(*it)->getDefaultIsSecret()) {
                 // Don't save the secret state otherwise some knobs could be invisible when cloning the serialization even if we change format
                 (*it)->setSecret(false);
                 }*/
                KnobSerializationPtr s = std::make_shared<KnobSerialization>(*it);
                serialized.push_back(s);
            }
            if (!isGeneric) {
                try {
                    _publicInterface->deleteKnob(it->get(), false);
                } catch (...) {
                }
            }
        }
    } catch (...) {
        assert(false);
    }
    genericKnobsSerialization = copyKnobSerializations(serialized);


    //This will remove the GUI of non generic parameters
    // The old encoder is still set here, so the panel keeps its ID, version and help (see
    // DockablePanel::onKnobsRecreated()) until createWriteNode() refreshes it again, with the next encoder or with none when
    // none matches the file (a file edit doesn't throw there).
    _publicInterface->recreateKnobs(true);

    if (embeddedNode) {
        embeddedNode->destroyNode(true, false);
    }
    setEmbeddedPlugin( NodePtr() );

    NodePtr readBack = getReadBackNode();
    if (readBack) {
        readBack->destroyNode(true, false);
    }
    setReadBackNode( NodePtr() );
} // WriteNodePrivate::destroyWriteNode

void
WriteNodePrivate::createDefaultWriteNode()
{
    NodeGroupPtr isNodeGroup = std::dynamic_pointer_cast<NodeGroup>( _publicInterface->shared_from_this() );
    CreateNodeArgs args( WRITE_NODE_DEFAULT_WRITER, isNodeGroup );
    args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
    args.setProperty(kCreateNodeArgsPropOutOfProject, true);
    args.setProperty(kCreateNodeArgsPropSilent, true);
    args.setProperty(kCreateNodeArgsPropMetaNodeContainer, _publicInterface->getNode());
    args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, "defaultWriteNodeWriter");
    args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
    //args.paramValues.push_back(createDefaultValueForParam<std::string>(kOfxImageEffectFileParamName, filePattern));
    const NodePtr node = _publicInterface->getApp()->createNode(args);
    setEmbeddedPlugin(node);

    if (!node) {
        QString error = tr("The IO.ofx.bundle OpenFX plug-in is required to use this node, make sure it is installed.");
        throw std::runtime_error( error.toStdString() );
    }


    //We need to explcitly refresh the Python knobs since we attached the embedded node knobs into this node.
    _publicInterface->getNode()->declarePythonFields();

    //Destroy it to keep the default parameters
    destroyWriteNode();
    placeWriteNodeKnobsInPage();
    separatorKnob.lock()->setSecret(true);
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
WriteNodePrivate::setReadNodeOriginalFrameRange()
{
    NodePtr readNode = getReadBackNode();

    if (!readNode) {
        return;
    }
    NodePtr writeNode = getEmbeddedPlugin();
    if (!writeNode) {
        return;
    }
    double first, last;
    // not from the actions cache: this is called from knobChanged() on the frame range params, and the
    // result cached for the writer's hash may be the range before the change (#1785)
    writeNode->getEffectInstance()->getFrameRange_public(writeNode->getEffectInstance()->getHash(), &first, &last, true /*bypasscache*/);
    if ( ( first <= std::numeric_limits<int>::min() ) || ( last >= std::numeric_limits<int>::max() ) ) {
        // an infinite range (e.g. the union of the input ranges, with no input or a generator): the reader
        // keeps the range of the files it finds (INT_MIN/INT_MAX also mean "not set" for the original range)
        return;
    }

    // a reader may lack these params (not a GenericReader, or a Read node without decoder): skip them
    {
        KnobIPtr originalFrameRangeKnob = readNode->getKnobByName(kReaderParamNameOriginalFrameRange);
        KnobInt* originalFrameRange = dynamic_cast<KnobInt*>( originalFrameRangeKnob.get() );
        if (originalFrameRange) {
            originalFrameRange->setValues(first, last, ViewSpec::all(), eValueChangedReasonNatronInternalEdited);
        }
    }
    {
        KnobIPtr firstFrameKnob = readNode->getKnobByName(kParamFirstFrame);
        KnobInt* firstFrame = dynamic_cast<KnobInt*>( firstFrameKnob.get() );
        if (firstFrame) {
            firstFrame->setValue(first);
        }
    }
    {
        KnobIPtr lastFrameKnob = readNode->getKnobByName(kParamLastFrame);
        KnobInt* lastFrame = dynamic_cast<KnobInt*>( lastFrameKnob.get() );
        if (lastFrame) {
            lastFrame->setValue(last);
        }
    }
}

void
WriteNodePrivate::createReadNodeAndConnectGraph(const std::string& filename)
{
    QString qpattern = QString::fromUtf8( filename.c_str() );
    std::string ext = QtCompat::removeFileExtension(qpattern).toLower().toStdString();
    NodeGroupPtr isNodeGroup = std::dynamic_pointer_cast<NodeGroup>( _publicInterface->shared_from_this() );
    std::string readerPluginID = appPTR->getReaderPluginIDForFileType(ext);
    NodePtr writeNode = getEmbeddedPlugin();

    setReadBackNode( NodePtr() );
    if ( !readerPluginID.empty() ) {
        CreateNodeArgs args(readerPluginID, isNodeGroup );
        args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, "internalDecoderNode");
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);

        //Set a pre-value for the inputfile knob only if it did not exist
        if ( !filename.empty() ) {
            args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, filename);
        }

        if (writeNode) {
            double first, last;
            writeNode->getEffectInstance()->getFrameRange_public(writeNode->getEffectInstance()->getHash(), &first, &last);
            std::vector<int> originalRange(2);
            originalRange[0] = (int)first;
            originalRange[1] = (int)last;
            args.addParamDefaultValueN<int>(kReaderParamNameOriginalFrameRange, originalRange);
            args.addParamDefaultValue<int>(kParamFirstFrame, (int)first);
            args.addParamDefaultValue<int>(kParamLastFrame, (int)last);
        }


        setReadBackNode( _publicInterface->getApp()->createNode(args) );
        // The default values above only reach the decoder's own params when the decoder is the OpenFX
        // reader itself: a Read node gets only the file name at its creation,
        // and creates its decoder afterwards, which guesses the range from the files on disk (#1785).
        setReadNodeOriginalFrameRange();
    }

    NodePtr input = inputNode.lock(), output = outputNode.lock();
    assert(input && output);
    bool connectOutputToInput = true;
    if (writeNode) {
        writeNode->replaceInput(input, 0);
        NodePtr readNode = getReadBackNode();
        if (readNode) {

            bool readFile = readBackKnob.lock()->getValue();
            if (readFile) {
                output->replaceInput(readNode, 0);
                connectOutputToInput = false;
            }
            readNode->replaceInput(input, 0);
            // sync the output colorspace of the reader from input colorspace of the writer

            KnobIPtr outputWriteColorSpace = writeNode->getKnobByName(kOCIOParamOutputSpace);
            KnobIPtr inputReadColorSpace = readNode->getKnobByName(kNatronReadNodeOCIOParamInputSpace);
            if (inputReadColorSpace && outputWriteColorSpace) {
                inputReadColorSpace->slaveTo(0, outputWriteColorSpace, 0);
            }
        }
    }
    if (connectOutputToInput) {
        output->replaceInput(input, 0);
    }

} // WriteNodePrivate::createReadNodeAndConnectGraph

void
WriteNodePrivate::syncVersionKnob()
{
    KnobStringPtr pluginIDKnob = pluginIDStringKnob.lock();

    if (!pluginIDKnob) {
        return;
    }
    syncPluginVersionKnob( pluginVersionKnob.lock(), getEmbeddedPlugin(), pluginIDKnob->getValue() );
}

void
WriteNodePrivate::createWriteNode(bool throwErrors,
                                  const std::string& filename,
                                  const NodeSerializationPtr& serialization,
                                  bool userEdited)
{
    if (creatingWriteNode) {
        return;
    }

    NodeGroupPtr isNodeGroup = std::dynamic_pointer_cast<NodeGroup>( _publicInterface->shared_from_this() );
    NodePtr input = inputNode.lock(), output = outputNode.lock();
    //NodePtr maskInput;
    assert( (input && output) || (!input && !output) );
    if (!output) {
        CreateNodeArgs args(PLUGINID_NATRON_OUTPUT, isNodeGroup);
        args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
        output = _publicInterface->getApp()->createNode(args);
        if (!output) {
            // createNode() already reported why.
            throw std::runtime_error( tr("Cannot create the internal Output node of %1.").arg( QString::fromUtf8( _publicInterface->getScriptName_mt_safe().c_str() ) ).toStdString() );
        }
        try {
            output->setScriptName("Output");
        } catch (...) {
        }

        outputNode = output;
    }
    if (!input) {
        CreateNodeArgs args(PLUGINID_NATRON_INPUT, isNodeGroup);
        args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, "Source");
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);
        input = _publicInterface->getApp()->createNode(args);
        if (!input) {
            // Don't keep the Output node alone: the next call creates both again.
            output->destroyNode(true, false);
            outputNode.reset();
            throw std::runtime_error( tr("Cannot create the internal Source node of %1.").arg( QString::fromUtf8( _publicInterface->getScriptName_mt_safe().c_str() ) ).toStdString() );
        }
        inputNode = input;
    }

    SetCreatingWriterRAIIFlag creatingNode__(this);
    QString qpattern = QString::fromUtf8( filename.c_str() );
    std::string ext = QtCompat::removeFileExtension(qpattern).toLower().toStdString();
    KnobStringPtr pluginIDKnob = pluginIDStringKnob.lock();
    std::string writerPluginID = pluginIDKnob->getValue();

    if ( writerPluginID.empty() ) {
        KnobChoicePtr pluginChoiceKnob = pluginSelectorKnob.lock();
        int pluginChoice_i = pluginChoiceKnob->getValue();
        if (pluginChoice_i == 0) {
            //Use default
            writerPluginID = appPTR->getWriterPluginIDForFileType(ext);
        } else {
            std::vector<ChoiceOption> entries = pluginChoiceKnob->getEntries_mt_safe();
            if ( (pluginChoice_i >= 0) && ( pluginChoice_i < (int)entries.size() ) ) {
                writerPluginID = entries[pluginChoice_i].id;
            }
        }
    }


    // If the plug-in is the same, do not create a new decoder.
    {
        NodePtr writeNode = getEmbeddedPlugin();
        if (writeNode && writeNode->getPluginID() == writerPluginID) {
            KnobOutputFilePtr fileKnob = outputFileKnob.lock();
            assert(fileKnob);
            if (fileKnob) {
                // Make sure instance changed action is called on the decoder and not caught in our knobChanged handler.
                writeNode->getEffectInstance()->onKnobValueChanged_public(fileKnob.get(), eValueChangedReasonNatronInternalEdited, _publicInterface->getCurrentTime(), ViewSpec(0), true);
            }
            return;
        }
    }

    // Without an encoder (the node has no file name yet), the generic knobs are those that the placeholder encoder
    // left (see createDefaultWriteNode()), and their values may have been set since, e.g. a Manual frame range set
    // from Python before the file name (#1574): the new encoder resets them to its defaults, keep those values.
    const bool keepPlaceholderKnobs = !getEmbeddedPlugin() && !serialization;
    std::list<KnobSerializationPtr> placeholderKnobs;
    if (keepPlaceholderKnobs) {
        placeholderKnobs = modifiedGenericKnobs();
    }

    //Destroy any previous reader
    //This will store the serialization of the generic knobs
    destroyWriteNode();

    bool defaultFallback = false;

    if (userEdited) {
        setPluginVersionKnob(pluginVersionKnob.lock(), -1, -1); // as in ReadNodePrivate::createReadNode() (#1681)
    }

    //Find the appropriate reader
    if (writerPluginID.empty() && !serialization) {
        //Couldn't find any reader
        if ( !ext.empty() ) {
            QString message = tr("No plugin capable of encoding %1 was found.").arg( QString::fromUtf8( ext.c_str() ) );
            //Dialogs::errorDialog(tr("Read").toStdString(), message.toStdString(), false);
            if (throwErrors) {
                throw std::runtime_error( message.toStdString() );
            }
        }
        defaultFallback = true;
    } else {
        if ( writerPluginID.empty() ) {
            writerPluginID = WRITE_NODE_DEFAULT_WRITER;
        }
        CreateNodeArgs args(writerPluginID, isNodeGroup );
        args.setProperty(kCreateNodeArgsPropNoNodeGUI, true);
        args.setProperty(kCreateNodeArgsPropOutOfProject, true);
        args.setProperty<std::string>(kCreateNodeArgsPropNodeInitialName, "internalEncoderNode");
        args.setProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization, serialization);
        args.setProperty<NodePtr>(kCreateNodeArgsPropMetaNodeContainer, _publicInterface->getNode());
        args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true);

        setPluginVersionCreateArgs(pluginVersionKnob.lock(), userEdited, serialization, &args);

        if (serialization) {
            args.setProperty<bool>(kCreateNodeArgsPropSilent, true);
            args.setProperty<bool>(kCreateNodeArgsPropAllowNonUserCreatablePlugins, true); // also load deprecated plugins
        }

        NodePtr writeNode = _publicInterface->getApp()->createNode(args);
        setEmbeddedPlugin(writeNode);
        if (pluginIDKnob) {
            pluginIDKnob->setValue(writerPluginID);
        }
        syncVersionKnob();

        // Set the filename value
        if (writeNode) {
            KnobOutputFilePtr fileKnob = std::dynamic_pointer_cast<KnobOutputFile>(writeNode->getKnobByName(kOfxImageEffectFileParamName));
            if (fileKnob) {
                bool fileKnobUnchanged = ( fileKnob->setValue(filename) == KnobHelper::eValueChangedReturnCodeNothingChanged );
                // As in ReadNodePrivate::createReadNode(): the new encoder shares the filename knob of this
                // node, which already has the filename, so it did not get the instance changed action for
                // its filename. Call it, as when the encoder is the same (see above). Never when the encoder
                // is created from a serialization, as before (#1288).
                // Note: the new encoder is not connected to the input yet (see below), unlike when the
                // encoder is kept; the openfx-io writers don't read their input clip in this action.
                if (fileKnobUnchanged && userEdited && !serialization) {
                    writeNode->getEffectInstance()->onKnobValueChanged_public(fileKnob.get(), eValueChangedReasonNatronInternalEdited, _publicInterface->getCurrentTime(), ViewSpec(0), true);
                }
            }
        }

        placeWriteNodeKnobsInPage();
        separatorKnob.lock()->setSecret(false);


        //We need to explcitly refresh the Python knobs since we attached the embedded node knobs into this node.
        _publicInterface->getNode()->declarePythonFields();
    }


    if ( !getEmbeddedPlugin() ) {
        defaultFallback = true;
    }

    if (defaultFallback) {
        createDefaultWriteNode();
    }

    // Make the write node be a pass-through while we do not render
    NodePtr writeNode = getEmbeddedPlugin();

    bool readFromFile = readBackKnob.lock()->getValue();
    if (readFromFile) {
        createReadNodeAndConnectGraph(filename);
    } else {
        NodePtr input = inputNode.lock(), output = outputNode.lock();
        if (writeNode) {
            output->replaceInput(writeNode, 0);
            writeNode->replaceInput(input, 0);
        } else {
            output->replaceInput(input, 0);
        }
    }

    _publicInterface->getNode()->findPluginFormatKnobs();

    if (keepPlaceholderKnobs) {
        // also after the default fallback (createDefaultWriteNode() reset the knobs), for the next file name
        genericKnobsSerialization = placeholderKnobs;
        cloneGenericKnobs();
        if (writeNode) {
            // the encoder did not see these values (e.g. it shows First/Last Frame for a Manual frame range)
            for (std::list<KnobSerializationPtr>::const_iterator it = placeholderKnobs.begin(); it != placeholderKnobs.end(); ++it) {
                KnobIPtr knob = _publicInterface->getKnobByName( (*it)->getName() );
                if (knob) {
                    writeNode->getEffectInstance()->onKnobValueChanged_public(knob.get(), eValueChangedReasonNatronInternalEdited, _publicInterface->getCurrentTime(), ViewSpec(0), true);
                }
            }
        }
    } else if (lastPluginIDCreated == writerPluginID) {
        // Clone the old values of the generic knobs if we created the same encoder as before. With another encoder,
        // they get its defaults (a4f90a61a), but for those that are the user's whatever the encoder (the Proxy File
        // and the Proxy Scale).
        cloneGenericKnobs();
    } else if ( !lastPluginIDCreated.empty() ) {
        cloneGenericKnobs(true);
    }
    lastPluginIDCreated = writerPluginID;


    NodePtr thisNode = _publicInterface->getNode();
    //Refresh accepted bitdepths on the node
    thisNode->refreshAcceptedBitDepths();

    //Refresh accepted components
    thisNode->initializeInputs();

    //This will refresh the GUI with this Reader specific parameters
    _publicInterface->recreateKnobs(true);
    // the panel also shows the ID, version and help of the new plug-in (DockablePanel::onKnobsRecreated(), #191)

    KnobIPtr knob = writeNode ? writeNode->getKnobByName(kOfxImageEffectFileParamName) : _publicInterface->getKnobByName(kOfxImageEffectFileParamName);
    if (knob) {
        outputFileKnob = std::dynamic_pointer_cast<KnobOutputFile>(knob);
    }
} // WriteNodePrivate::createWriteNode

void
WriteNodePrivate::refreshPluginSelectorKnob()
{
    KnobOutputFilePtr fileKnob = outputFileKnob.lock();

    assert(fileKnob);
    std::string filePattern = fileKnob->getValue();
    std::vector<ChoiceOption> entries;
    entries.push_back(ChoiceOption(kPluginSelectorParamEntryDefault, "", tr("Use the plug-in that Natron prefers for this file extension").toStdString()));

    QString qpattern = QString::fromUtf8( filePattern.c_str() );
    std::string ext = QtCompat::removeFileExtension(qpattern).toLower().toStdString();
    if ( !ext.empty() ) {
        IOPluginSetForFormat writersForFormat;
        appPTR->getWritersForFormat(ext, &writersForFormat);

        // Reverse it so that we sort them by decreasing score order
        for (IOPluginSetForFormat::reverse_iterator it = writersForFormat.rbegin(); it != writersForFormat.rend(); ++it) {
            Plugin* plugin = appPTR->getPluginBinary(QString::fromUtf8( it->pluginID.c_str() ), -1, -1, false);
            std::stringstream ss;
            ss << "Use " << plugin->getPluginLabel().toStdString() << " version ";
            ss << plugin->getMajorVersion() << "." << plugin->getMinorVersion();
            ss << " to write this file format";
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
}

void
WriteNodePrivate::setDefaultPluginIDForFile()
{
    KnobOutputFilePtr fileKnob = outputFileKnob.lock();

    assert(fileKnob);
    QString qpattern = QString::fromUtf8( fileKnob->getValue().c_str() );
    std::string ext = QtCompat::removeFileExtension(qpattern).toLower().toStdString();
    std::string pluginID;
    if ( !ext.empty() ) {
        pluginID = appPTR->getWriterPluginIDForFileType(ext);
    }

    KnobStringPtr pluginIDKnob = pluginIDStringKnob.lock();
    pluginIDKnob->blockValueChanges();
    pluginIDKnob->setValue(pluginID);
    pluginIDKnob->unblockValueChanges();
    syncVersionKnob();
}

void
WriteNodePrivate::refreshPluginForNewFile()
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
}

bool
WriteNode::isWriter() const
{
    return true;
}

// static
bool
WriteNode::isVideoWriter(const std::string& pluginID)
{
    return (pluginID == PLUGINID_OFX_WRITEFFMPEG);
}

bool
WriteNode::isVideoWriter() const
{
    NodePtr p = getEmbeddedWriter();

    return p ? isVideoWriter( p->getPluginID() ) : false;
}

bool
WriteNode::isGenerator() const
{
    return false;
}

bool
WriteNode::isOutput() const
{
    return true;
}

bool
WriteNode::getCreateChannelSelectorKnob() const
{
    return false;
}

bool
WriteNode::isHostChannelSelectorSupported(bool* /*defaultR*/,
                                          bool* /*defaultG*/,
                                          bool* /*defaultB*/,
                                          bool* /*defaultA*/) const
{
    return false;
}

int
WriteNode::getMajorVersion() const
{ return 1; }

int
WriteNode::getMinorVersion() const
{ return 0; }

std::string
WriteNode::getPluginID() const
{ return PLUGINID_NATRON_WRITE; }

std::string
WriteNode::getPluginLabel() const
{ return "Write"; }

std::string
WriteNode::getPluginDescription() const
{
    return "Node used to write images or videos on disk. The image/video is identified by its filename and "
           "its extension. Unless another encoder is chosen, the one that Natron prefers for that extension is used. ";
}

void
WriteNode::getPluginGrouping(std::list<std::string>* grouping) const
{
    grouping->push_back(PLUGIN_GROUP_IMAGE);
}

void
WriteNode::initializeKnobs()
{
    KnobPagePtr controlpage = AppManager::createKnob<KnobPage>( this, tr("Controls") );


    ///Find a  "lastFrame" parameter and add it after it
    KnobIntPtr frameIncrKnob = AppManager::createKnob<KnobInt>( this, tr(kNatronWriteParamFrameStepLabel) );

    frameIncrKnob->setName(kNatronWriteParamFrameStep);
    frameIncrKnob->setHintToolTip( tr(kNatronWriteParamFrameStepHint) );
    frameIncrKnob->setAnimationEnabled(false);
    frameIncrKnob->setMinimum(1);
    frameIncrKnob->setDefaultValue(1);
    controlpage->addKnob(frameIncrKnob);
    /*if (mainPage) {
        std::vector<KnobIPtr> children = mainPage->getChildren();
        bool foundLastFrame = false;
        for (std::size_t i = 0; i < children.size(); ++i) {
            if (children[i]->getName() == "lastFrame") {
                mainPage->insertKnob(i + 1, frameIncrKnob);
                foundLastFrame = true;
                break;
            }
        }
        if (!foundLastFrame) {
            mainPage->addKnob(frameIncrKnob);
        }
       }*/
    _imp->frameIncrKnob = frameIncrKnob;
    _imp->writeNodeKnobs.push_back(frameIncrKnob);

    KnobBoolPtr readBack = AppManager::createKnob<KnobBool>( this, tr(kNatronWriteParamReadBackLabel) );
    readBack->setAnimationEnabled(false);
    readBack->setName(kNatronWriteParamReadBack);
    readBack->setHintToolTip( tr(kNatronWriteParamReadBackHint) );
    readBack->setEvaluateOnChange(false);
    readBack->setDefaultValue(false);
    controlpage->addKnob(readBack);
    _imp->readBackKnob = readBack;
    _imp->writeNodeKnobs.push_back(readBack);


    KnobChoicePtr pluginSelector = AppManager::createKnob<KnobChoice>( this, tr("Encoder") );
    pluginSelector->setAnimationEnabled(false);
    pluginSelector->setName(kNatronWriteNodeParamEncodingPluginChoice);
    pluginSelector->setHintToolTip( tr("Select the internal encoder plug-in used for this file format. By default this uses "
                                       "the plug-in that Natron prefers for this file extension.") );
    pluginSelector->setEvaluateOnChange(false);
    _imp->pluginSelectorKnob = pluginSelector;
    controlpage->addKnob(pluginSelector);

    _imp->writeNodeKnobs.push_back(pluginSelector);

    KnobSeparatorPtr separator = AppManager::createKnob<KnobSeparator>( this, tr("Encoder Options") );
    separator->setName("encoderOptionsSeparator");
    separator->setHintToolTip( tr("Below can be found parameters that are specific to the Writer plug-in.") );
    controlpage->addKnob(separator);
    _imp->separatorKnob = separator;
    _imp->writeNodeKnobs.push_back(separator);

    KnobStringPtr pluginID = AppManager::createKnob<KnobString>( this, tr("PluginID") );
    pluginID->setAnimationEnabled(false);
    pluginID->setName(kNatronWriteNodeParamEncodingPluginID);
    pluginID->setSecretByDefault(true);
    controlpage->addKnob(pluginID);
    _imp->pluginIDStringKnob = pluginID;
    _imp->writeNodeKnobs.push_back(pluginID);

    KnobIntPtr pluginVersion = AppManager::createKnob<KnobInt>( this, tr("Plugin Version"), 2 );
    pluginVersion->setAnimationEnabled(false);
    pluginVersion->setName(kNatronWriteNodeParamEncodingPluginVersion);
    pluginVersion->setDefaultValue(-1, 0);
    pluginVersion->setDefaultValue(-1, 1);
    pluginVersion->setSecretByDefault(true);
    controlpage->addKnob(pluginVersion);
    _imp->pluginVersionKnob = pluginVersion;
    _imp->writeNodeKnobs.push_back(pluginVersion);
} // WriteNode::initializeKnobs

void
WriteNode::onEffectCreated(bool mayCreateFileDialog,
                           const CreateNodeArgs& args)
{

    RenderEnginePtr engine = getRenderEngine();
    assert(engine);
    QObject::connect(engine.get(), SIGNAL(renderFinished(int)), this, SLOT(onSequenceRenderFinished()));

    if ( !_imp->renderButtonKnob.lock() ) {
        _imp->renderButtonKnob = std::dynamic_pointer_cast<KnobButton>( getKnobByName(kNatronWriteParamStartRender) );
        assert( _imp->renderButtonKnob.lock() );
    }


    //If we already loaded the Writer, do not do anything
    if ( _imp->getEmbeddedPlugin() ) {
        // Ensure the plug-in ID knob has the same value as the created reader:
        // The reader might have been created in onKnobsAboutToBeLoaded() however the knobs
        // get loaded afterwards and the plug-in ID could not reflect the underlying plugin
        KnobStringPtr pluginIDKnob = _imp->pluginIDStringKnob.lock();
        if (pluginIDKnob) {
            pluginIDKnob->setValue(_imp->getEmbeddedPlugin()->getPluginID());
        }
        _imp->syncVersionKnob();
        return;
    }
    bool throwErrors = false;
    KnobStringPtr pluginIdParam = _imp->pluginIDStringKnob.lock();
    std::string pattern;

    if (mayCreateFileDialog) {
        bool useDialogForWriters = appPTR->getCurrentSettings()->isFileDialogEnabledForNewWriters();
        if (useDialogForWriters) {
            pattern = getApp()->saveImageFileDialog();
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
    }

    _imp->createWriteNode( throwErrors, pattern, NodeSerializationPtr() );
    _imp->refreshPluginSelectorKnob();
}

void
WriteNode::onKnobsAboutToBeLoaded(const NodeSerializationPtr& serialization)
{
    _imp->renderButtonKnob = std::dynamic_pointer_cast<KnobButton>( getKnobByName(kNatronWriteParamStartRender) );
    assert( _imp->renderButtonKnob.lock() );

    assert(serialization);
    NodePtr node = getNode();

    //Load the pluginID to create first.
    node->loadKnob( _imp->pluginIDStringKnob.lock(), *serialization);
    node->loadKnob( _imp->pluginVersionKnob.lock(), *serialization);

    std::string filename = getFileNameFromSerialization( serialization->getKnobsValues() );
    //Create the Reader with the serialization
    _imp->createWriteNode(false, filename, serialization);
    _imp->refreshPluginSelectorKnob();
}

// as ReadNode::onKnobsLoaded() (#1681)
void
WriteNode::onKnobsLoaded()
{
    if ( _imp->getEmbeddedPlugin() ) {
        _imp->syncVersionKnob();
    }
}

bool
WriteNode::knobChanged(KnobI* k,
                       ValueChangedReasonEnum reason,
                       ViewSpec view,
                       double time,
                       bool originatedFromMainThread)
{
    assert(k);
    if (!k) {
        return false;
    }
    bool ret = true;
    NodePtr writer = _imp->getEmbeddedPlugin();

    if ( ( k == _imp->outputFileKnob.lock().get() ) && (reason != eValueChangedReasonTimeChanged) ) {
        if (_imp->creatingWriteNode) {
            if (writer) {
                writer->getEffectInstance()->knobChanged(k, reason, view, time, originatedFromMainThread);
            }

            return false;
        }

        NodePtr hasMaster = getNode()->getMasterNode();
        if (hasMaster) {
            unslaveAllKnobs();
        }
        try {
            _imp->refreshPluginForNewFile();
        } catch (const std::exception& e) {
            setPersistentMessage( eMessageTypeError, e.what() );
        }

        KnobOutputFilePtr fileKnob = _imp->outputFileKnob.lock();
        assert(fileKnob);
        std::string filename = fileKnob->getValue();

        try {
            _imp->createWriteNode( false, filename, NodeSerializationPtr(), true /*userEdited*/ );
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

        KnobOutputFilePtr fileKnob = _imp->outputFileKnob.lock();
        assert(fileKnob);
        std::string filename = fileKnob->getValue();

        try {
            _imp->createWriteNode( false, filename, NodeSerializationPtr(), true /*userEdited*/ );
        } catch (const std::exception& e) {
            setPersistentMessage( eMessageTypeError, e.what() );
        }
    } else if ( k == _imp->pluginVersionKnob.lock().get() ) {
        // as in ReadNode::knobChanged(): the version is always the one of the encoder (#1681)
        if ( !_imp->creatingWriteNode && writer ) {
            _imp->syncVersionKnob();
        }
    } else if ( k == _imp->readBackKnob.lock().get() ) {
        clearPersistentMessage(false);
        bool readFile = _imp->readBackKnob.lock()->getValue();
        KnobButtonPtr button = _imp->renderButtonKnob.lock();
        button->setAllDimensionsEnabled(!readFile);
        if (readFile) {
            KnobOutputFilePtr fileKnob = _imp->outputFileKnob.lock();
            assert(fileKnob);
            std::string filename = fileKnob->getValue();
            _imp->createReadNodeAndConnectGraph(filename);
        } else {
            NodePtr input = _imp->inputNode.lock(), output = _imp->outputNode.lock();
            if (input && writer && output) {
                writer->replaceInput(input, 0);
                output->replaceInput(input, 0);
            }
        }
    } else if ( (k->getName() == kParamFirstFrame) ||
                ( k->getName() == kParamLastFrame) ||
                ( k->getName() == kParamFrameRange) ) {
        _imp->setReadNodeOriginalFrameRange();
        ret = false;
    } else {
        ret = false;
    }
    if (!ret && writer) {
        EffectInstancePtr effect = writer->getEffectInstance();
        if (effect) {
            ret |= effect->knobChanged(k, reason, view, time, originatedFromMainThread);
        }
    }

    return ret;
} // WriteNode::knobChanged


SequentialPreferenceEnum
WriteNode::getSequentialPreference() const
{
    NodePtr writer = getEmbeddedWriter();

    if (writer) {
        EffectInstancePtr effect = writer->getEffectInstance();
        if (effect) {
            return effect->getSequentialPreference();
        }
    }
    return EffectInstance::getSequentialPreference();
}


bool
WriteNode::isViewAware() const
{
    NodePtr writer = getEmbeddedWriter();

    if (writer) {
        EffectInstancePtr effect = writer->getEffectInstance();
        if (effect) {
            return effect->isViewAware();
        }
    }
    return false;
}

void
WriteNode::getFrameRange(double *first,
                         double *last)
{
    NodePtr writer = getEmbeddedWriter();

    if (writer) {
        EffectInstancePtr effect = writer->getEffectInstance();
        if (effect) {
            effect->getFrameRange(first, last);
            return;
        }
    }
    EffectInstance::getFrameRange(first, last);
    
}


void
WriteNode::onSequenceRenderStarted()
{
    NodePtr readNode = _imp->getReadBackNode();
    NodePtr outputNode = _imp->outputNode.lock();
    if (outputNode->getInput(0) == readNode) {
        outputNode->replaceInput(_imp->inputNode.lock(), 0);
    }

}

void
WriteNode::onSequenceRenderFinished()
{

    bool readFile = _imp->readBackKnob.lock()->getValue();

    NodePtr readNode = _imp->getReadBackNode();
    NodePtr outputNode = _imp->outputNode.lock();
    if (readFile && readNode) {
        outputNode->replaceInput(readNode, 0);
    }


}

// Overlay interacts.
// The OFX overlay interact belongs to the embedded writer plug-in (it is created when the embedded node
// is loaded, see Node::load()), but the viewer only asks the nodes that have a settings panel,
// i.e. this WriteNode. Forward every overlay action to the embedded effect through its _public
// function, so that the embedded effect handles its own render scale, recursion and
// "doing interact action" state (which its interact uses to redraw and to get its render scale).
// The embedded writer may change when the file type changes: it is fetched on every call, and the
// new one gets its viewport before each draw or event (see setCurrentViewportForOverlays).

EffectInstancePtr
WriteNode::getEmbeddedWriterEffect() const
{
    NodePtr p = getEmbeddedWriter();

    return p ? p->getEffectInstance() : EffectInstancePtr();
}

bool
WriteNode::hasOverlay() const
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->hasOverlay() : false;
}

bool
WriteNode::getOverlayCursor(CursorEnum* cursor,
                            std::string* customImage,
                            int* hotSpotX,
                            int* hotSpotY) const
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->getOverlayCursor(cursor, customImage, hotSpotX, hotSpotY) : false;
}

void
WriteNode::onInteractViewportSelectionCleared(KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    if (effect) {
        effect->onInteractViewportSelectionCleared(modifiers);
    }
}

void
WriteNode::onInteractViewportSelectionUpdated(const RectD& rectangle,
                                              bool onRelease,
                                              KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    if (effect) {
        effect->onInteractViewportSelectionUpdated(rectangle, onRelease, modifiers);
    }
}

void
WriteNode::setCurrentViewportForOverlays(OverlaySupport* viewport)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    if (effect) {
        effect->setCurrentViewportForOverlays_public(viewport);
    }
}

void
WriteNode::setInteractColourPicker(const OfxRGBAColourD& color,
                                   bool setColor,
                                   bool hasColor)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    // Not setInteractColourPicker_public(): the parameter interacts were already updated by ours,
    // since the knobs of the embedded writer are also the knobs of this node.
    if (effect) {
        effect->setInteractColourPicker(color, setColor, hasColor);
    }
}

void
WriteNode::drawOverlay(double time,
                       const RenderScale & renderScale,
                       ViewIdx view)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    if (effect) {
        effect->drawOverlay_public(time, renderScale, view);
    }
}

bool
WriteNode::onOverlayPenDown(double time,
                            const RenderScale & renderScale,
                            ViewIdx view,
                            const QPointF & viewportPos,
                            const QPointF & pos,
                            double pressure,
                            double timestamp,
                            PenType pen,
                            KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayPenDown_public(time, renderScale, view, viewportPos, pos, pressure, timestamp, pen, modifiers) : false;
}

bool
WriteNode::onOverlayPenDoubleClicked(double time,
                                     const RenderScale & renderScale,
                                     ViewIdx view,
                                     const QPointF & viewportPos,
                                     const QPointF & pos)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayPenDoubleClicked_public(time, renderScale, view, viewportPos, pos) : false;
}

bool
WriteNode::onOverlayPenMotion(double time,
                              const RenderScale & renderScale,
                              ViewIdx view,
                              const QPointF & viewportPos,
                              const QPointF & pos,
                              double pressure,
                              double timestamp,
                              KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayPenMotion_public(time, renderScale, view, viewportPos, pos, pressure, timestamp, modifiers) : false;
}

bool
WriteNode::onOverlayPenUp(double time,
                          const RenderScale & renderScale,
                          ViewIdx view,
                          const QPointF & viewportPos,
                          const QPointF & pos,
                          double pressure,
                          double timestamp,
                          KeyboardModifiers modifiers)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayPenUp_public(time, renderScale, view, viewportPos, pos, pressure, timestamp, modifiers) : false;
}

bool
WriteNode::onOverlayKeyDown(double time,
                            const RenderScale & renderScale,
                            ViewIdx view,
                            Key key,
                            KeyboardModifiers modifiers,
                            const QString& keyText)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayKeyDown_public(time, renderScale, view, key, modifiers, keyText) : false;
}

bool
WriteNode::onOverlayKeyUp(double time,
                          const RenderScale & renderScale,
                          ViewIdx view,
                          Key key,
                          KeyboardModifiers modifiers,
                          const QString& keyText)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayKeyUp_public(time, renderScale, view, key, modifiers, keyText) : false;
}

bool
WriteNode::onOverlayKeyRepeat(double time,
                              const RenderScale & renderScale,
                              ViewIdx view,
                              Key key,
                              KeyboardModifiers modifiers,
                              const QString& keyText)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayKeyRepeat_public(time, renderScale, view, key, modifiers, keyText) : false;
}

bool
WriteNode::onOverlayFocusGained(double time,
                                const RenderScale & renderScale,
                                ViewIdx view)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayFocusGained_public(time, renderScale, view) : false;
}

bool
WriteNode::onOverlayFocusLost(double time,
                              const RenderScale & renderScale,
                              ViewIdx view)
{
    EffectInstancePtr effect = getEmbeddedWriterEffect();

    return effect ? effect->onOverlayFocusLost_public(time, renderScale, view) : false;
}

NATRON_NAMESPACE_EXIT

NATRON_NAMESPACE_USING
#include "moc_WriteNode.cpp"
