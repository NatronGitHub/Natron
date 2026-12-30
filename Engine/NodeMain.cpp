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

#include "NodePrivate.h"

#include <QThread>
#include <QRandomGenerator>
#include <QWriteLocker>

#include "Engine/SavedPaths.h"
#include "Engine/AppInstance.h"
#include "Engine/AppManager.h" // PythonGILUnlocker
#include "Engine/CreateNodeArgs.h"
#include "Engine/LibraryBinary.h"
#include "Engine/PlaceholderNode.h"
#include "Engine/ReadNode.h"
#include "Engine/RotoContext.h"
#include "Engine/WriteNode.h"
#include "Engine/EffectInstance.h"
#include "Engine/Project.h"
#include "Engine/NodeGuiI.h"
#include "Engine/KnobSerialization.h"
#include "Engine/KnobTypes.h"
#include "Engine/NodeSerialization.h"
#include "Engine/ProjectSerialization.h" // ProjectBeingLoadedInfo
#include "Engine/RotoContext.h"
#include "Engine/GenericSchedulerThreadWatcher.h"
#include "Engine/GPUContextPool.h"


NATRON_NAMESPACE_ENTER

void
Node::load(const CreateNodeArgs& args)
{
    ///Called from the main thread. MT-safe
    assert( QThread::currentThread() == qApp->thread() );

    ///cannot load twice
    assert(!_imp->effect);
    _imp->isPartOfProject = !args.getProperty<bool>(kCreateNodeArgsPropOutOfProject);

    _imp->ioContainer = args.getProperty<NodePtr>(kCreateNodeArgsPropMetaNodeContainer);
    if ( const NodePtr ioContainer = _imp->ioContainer.lock() ) {
        _imp->ioContainerEffect = ioContainer->getEffectInstance();
    }

    NodeCollectionPtr group = getGroup();
    std::string multiInstanceParentName = args.getProperty<std::string>(kCreateNodeArgsPropMultiInstanceParentName);
    if ( !multiInstanceParentName.empty() ) {
        _imp->multiInstanceParentName = multiInstanceParentName;
        _imp->isMultiInstance = false;
        fetchParentMultiInstancePointer();
    }


    _imp->wasCreatedSilently = args.getProperty<bool>(kCreateNodeArgsPropSilent);

    NodePtr thisShared = shared_from_this();
    LibraryBinary* binary = _imp->plugin->getLibraryBinary();
    std::pair<bool, EffectBuilder> func;
    if (binary) {
        func = binary->findFunction<EffectBuilder>("BuildEffect");
    }


    NodeSerializationPtr serialization = args.getProperty<NodeSerializationPtr>(kCreateNodeArgsPropNodeSerialization);

    bool isSilentCreation = args.getProperty<bool>(kCreateNodeArgsPropSilent);

    bool hasDefaultFilename = false;
    {
        std::vector<std::string> defaultParamValues = args.getPropertyN<std::string>(kCreateNodeArgsPropNodeInitialParamValues);
        std::vector<std::string>::iterator foundFileName  = std::find(defaultParamValues.begin(), defaultParamValues.end(), std::string(kOfxImageEffectFileParamName));
        if (foundFileName != defaultParamValues.end()) {
            std::string propName(kCreateNodeArgsPropParamValue);
            propName += "_";
            propName += kOfxImageEffectFileParamName;
            hasDefaultFilename = !args.getProperty<std::string>(propName).empty();
        }
    }
    bool canOpenFileDialog = !isSilentCreation && !serialization && _imp->isPartOfProject && !hasDefaultFilename && getGroup();

    std::string argFixedName = args.getProperty<std::string>(kCreateNodeArgsPropNodeInitialName);


    if (func.first) {
        /*
           We are creating a built-in plug-in
         */
        // destroyed on the main thread, also if its last reference drops on a render thread (#2240)
        _imp->effect.reset( func.second(thisShared), GPUContextPool::EffectDeleter() );
        assert(_imp->effect);
        if ( PlaceholderNode* placeholder = dynamic_cast<PlaceholderNode*>( _imp->effect.get() ) ) {
            // its inputs and its knobs follow the node it stands for
            placeholder->setSavedNode(serialization);
        }


        NodePtr ioContainer = _imp->ioContainer.lock();
        if (ioContainer) {
            ReadNode* isReader = dynamic_cast<ReadNode*>( ioContainer->getEffectInstance().get() );
            if (isReader) {
                isReader->setEmbeddedReader(thisShared);
            } else {
                WriteNode* isWriter = dynamic_cast<WriteNode*>( ioContainer->getEffectInstance().get() );
                assert(isWriter);
                if (isWriter) {
                    isWriter->setEmbeddedWriter(thisShared);
                }
            }
        }
        initNodeScriptName(serialization.get(), QString::fromUtf8(argFixedName.c_str()));

        _imp->effect->initializeData();

        createRotoContextConditionnally();
        createTrackerContextConditionnally();
        initializeInputs();
        initializeKnobs(serialization.get() != 0);

        refreshAcceptedBitDepths();

        _imp->effect->setDefaultMetadata();

        if (serialization) {

            _imp->effect->onKnobsAboutToBeLoaded(serialization);
            // A Read (Write) node has just created its decoder (encoder) from the serialization there, if it could:
            // the decoder loaded its knobs, and its create instance action may have changed them (#2407)
            NodePtr loadedEmbeddedNode;
            if ( ReadNode* isReader = dynamic_cast<ReadNode*>( _imp->effect.get() ) ) {
                loadedEmbeddedNode = isReader->getEmbeddedReader();
            } else if ( WriteNode* isWriter = dynamic_cast<WriteNode*>( _imp->effect.get() ) ) {
                loadedEmbeddedNode = isWriter->getEmbeddedWriter();
            }
            loadKnobs(*serialization, false, loadedEmbeddedNode, false /*overScriptValues*/, true /*creatingNode*/);
            // a PyPlug converted to a Group: Export as PyPlug proposes the ID, version, label... of the PyPlug (#1754)
            if ( !serialization->getConvertedPyPlugID().empty() ) {
                QMutexLocker k(&_imp->pyPluginInfoMutex);
                _imp->pyPlugInfo.pyPlugID = serialization->getConvertedPyPlugID();
                _imp->pyPlugInfo.pyPlugVersion = (int)serialization->getConvertedPyPlugVersion();
                _imp->pyPlugInfo.pyPlugLabel = serialization->getConvertedPyPlugLabel();
                _imp->pyPlugInfo.pyPlugDesc = serialization->getConvertedPyPlugDescription();
                _imp->pyPlugInfo.pyPlugIconFilePath = pyPlugIconToLoad( serialization->getConvertedPyPlugID(), (int)serialization->getConvertedPyPlugVersion(), serialization->getConvertedPyPlugIconFilePath() );
                const QStringList grouping = QString::fromUtf8( serialization->getConvertedPyPlugGrouping().c_str() )
                                             .split( QLatin1Char('/'), Qt::SkipEmptyParts );
                _imp->pyPlugInfo.pyPlugGrouping.clear();
                for (const QString& g : grouping) {
                    _imp->pyPlugInfo.pyPlugGrouping.push_back( g.toStdString() );
                }
            }
        }
        setValuesFromSerialization(args);



    } else {
        //ofx plugin
        _imp->effect = appPTR->createOFXEffect(thisShared, args);
        assert(_imp->effect);
        // Made by the script of a PyPlug while a project loads: the plug-in, which saw the values it was created with
        // in its create instance action, is told of the values that the script and the project set once the inputs are
        // restored (#2796). A decoder (encoder) is told of them by its Read (Write) node (#2423).
        if ( (!serialization || serialization->isNull()) && getApp()->isCreatingPythonGroup() &&
             getApp()->getProject()->isLoadingProject() && !_imp->effect->isReader() && !_imp->effect->isWriter() ) {
            recordKnobsSeenByCreateInstance();
        }
    }

    _imp->effect->initializeOverlayInteract();


    if ( _imp->supportedDepths.empty() ) {
        //From the spec:
        //The default for a plugin is to have none set, the plugin \em must define at least one in its describe action.
        throw std::runtime_error("Plug-in does not support 8bits, 16bits or 32bits floating point image processing.");
    }

    /*
       Set modifiable props
     */
    refreshDynamicProperties();
    onOpenGLEnabledKnobChangedOnProject(getApp()->getProject()->isGPURenderingEnabledInProject());

    if ( isTrackerNodePlugin() ) {
        _imp->isMultiInstance = true;
    }

    /*if (isMultiInstanceChild && !args.serialization) {
        updateEffectLabelKnob( QString::fromUtf8( getScriptName().c_str() ) );
     }*/
    restoreSublabel();

    declarePythonFields();
    if  ( getRotoContext() ) {
        declareRotoPythonField();
    }
    if ( getTrackerContext() ) {
        declareTrackerPythonField();
    }


    if (group) {
        group->notifyNodeActivated(thisShared);
    }

    //This flag is used for the Roto plug-in and for the Merge inside the rotopaint tree
    //so that if the input of the roto node is RGB, it gets converted with alpha = 0, otherwise the user
    //won't be able to paint the alpha channel
    const QString& pluginID = _imp->plugin->getPluginID();
    if ( isRotoPaintingNode() || ( pluginID == QString::fromUtf8(PLUGINID_OFX_ROTO) ) ) {
        _imp->useAlpha0ToConvertFromRGBToRGBA = true;
    }

    if (!serialization) {
        // A node created from scratch may already have non-default values (initial values given at creation, which
        // don't increment the knobs age before the node is fully created). Give it an age unique to this session, so
        // that its hash can't match a node created with other values in an earlier session (#1124).
        {
            QWriteLocker l(&_imp->knobsAgeMutex);
            _imp->knobsAge = QRandomGenerator::global()->generate64();
            _imp->knobsAgeIsUniqueToSession = true;
        }
        computeHash();
    }

    assert(_imp->effect);

    _imp->pluginSafety = _imp->effect->renderThreadSafety();
    _imp->currentThreadSafety = _imp->pluginSafety;


    bool isLoadingPyPlug = getApp()->isCreatingPythonGroup();

    _imp->effect->onEffectCreated(canOpenFileDialog, args);

    // a placeholder, or a node of a plug-in that is not offered (a project's), is disabled from the start, with its
    // message (#2800)
    refreshPluginAvailability();

    _imp->nodeCreated = true;

    if ( !getApp()->isCreatingNodeTree() ) {
        refreshAllInputRelatedData(!serialization);
    }


    _imp->runOnNodeCreatedCB(!serialization && !isLoadingPyPlug);
} // load


void
Node::setValuesFromSerialization(const CreateNodeArgs& args)
{

    std::vector<std::string> params = args.getPropertyN<std::string>(kCreateNodeArgsPropNodeInitialParamValues);

    assert( QThread::currentThread() == qApp->thread() );
    assert(_imp->knobsInitialized);
    const std::vector<KnobIPtr> & nodeKnobs = getKnobs();

    for (std::size_t i = 0; i < params.size(); ++i) {
        for (U32 j = 0; j < nodeKnobs.size(); ++j) {
            if (nodeKnobs[j]->getName() == params[i]) {

                KnobBoolBase* isBool = dynamic_cast<KnobBoolBase*>(nodeKnobs[j].get());
                KnobIntBase* isInt = dynamic_cast<KnobIntBase*>(nodeKnobs[j].get());
                KnobDoubleBase* isDbl = dynamic_cast<KnobDoubleBase*>(nodeKnobs[j].get());
                KnobStringBase* isStr = dynamic_cast<KnobStringBase*>(nodeKnobs[j].get());
                int nDims = nodeKnobs[j]->getDimension();

                std::string propName = kCreateNodeArgsPropParamValue;
                propName += "_";
                propName += params[i];
                if (isBool) {
                    std::vector<bool> v = args.getPropertyN<bool>(propName);
                    nDims = std::min((int)v.size(), nDims);
                    for (int d = 0; d < nDims; ++d) {
                        isBool->setValue(v[d], ViewSpec(0), d);
                    }
                } else if (isInt) {
                    std::vector<int> v = args.getPropertyN<int>(propName);
                    nDims = std::min((int)v.size(), nDims);
                    for (int d = 0; d < nDims; ++d) {
                        isInt->setValue(v[d], ViewSpec(0), d);
                    }
                } else if (isDbl) {
                    std::vector<double> v = args.getPropertyN<double>(propName);
                    nDims = std::min((int)v.size(), nDims);
                    for (int d = 0; d < nDims; ++d) {
                        isDbl->setValue(v[d], ViewSpec(0), d );
                    }
                } else if (isStr) {
                    std::vector<std::string> v = args.getPropertyN<std::string>(propName);
                    nDims = std::min((int)v.size(), nDims);
                    for (int d = 0; d < nDims; ++d) {
                        isStr->setValue(v[d],ViewSpec(0), d );
                    }
                }
                break;
            }
        }
    }


}


void
Node::restoreUserKnobs(const NodeSerialization& serialization)
{
    const std::list<GroupKnobSerializationPtr>& userPages = serialization.getUserPages();

    for (std::list<GroupKnobSerializationPtr>::const_iterator it = userPages.begin(); it != userPages.end(); ++it) {
        KnobIPtr found = getKnobByName( (*it)->getName() );
        KnobPagePtr page;
        if (!found) {
            page = AppManager::createKnob<KnobPage>(_imp->effect.get(), (*it)->getLabel(), 1, false);
            page->setAsUserKnob(true);
            page->setName( (*it)->getName() );
        } else {
            page = std::dynamic_pointer_cast<KnobPage>(found);
        }
        if (page) {
            _imp->restoreUserKnobsRecursive( (*it)->getChildren(), KnobGroupPtr(), page );
        }
    }
    setPagesOrder( serialization.getPagesOrdered() );
}

void
Node::Implementation::restoreUserKnobsRecursive(const std::list<KnobSerializationBasePtr>& knobs,
                                                const KnobGroupPtr& group,
                                                const KnobPagePtr& page)
{
    for (std::list<KnobSerializationBasePtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        GroupKnobSerialization* isGrp = dynamic_cast<GroupKnobSerialization*>( it->get() );
        KnobSerialization* isRegular = dynamic_cast<KnobSerialization*>( it->get() );
        assert(isGrp || isRegular);

        KnobIPtr found = _publicInterface->getKnobByName( (*it)->getName() );

        if (isGrp) {
            KnobGroupPtr grp;
            if (!found) {
                grp = AppManager::createKnob<KnobGroup>(effect.get(), isGrp->getLabel(), 1, false);
            } else {
                grp = std::dynamic_pointer_cast<KnobGroup>(found);
                if (!grp) {
                    continue;
                }
            }
            grp->setAsUserKnob(true);
            grp->setName( (*it)->getName() );
            if ( isGrp && isGrp->isSetAsTab() ) {
                grp->setAsTab();
            }
            page->addKnob(grp);
            if (group) {
                group->addKnob(grp);
            }
            grp->setValue( isGrp->isOpened() );
            restoreUserKnobsRecursive(isGrp->getChildren(), grp, page);
        } else if (isRegular) {
            assert( isRegular->isUserKnob() );
            KnobIPtr sKnob = isRegular->getKnob();
            KnobIPtr knob;
            KnobInt* isInt = dynamic_cast<KnobInt*>( sKnob.get() );
            KnobDouble* isDbl = dynamic_cast<KnobDouble*>( sKnob.get() );
            KnobBool* isBool = dynamic_cast<KnobBool*>( sKnob.get() );
            KnobChoice* isChoice = dynamic_cast<KnobChoice*>( sKnob.get() );
            KnobColor* isColor = dynamic_cast<KnobColor*>( sKnob.get() );
            KnobString* isStr = dynamic_cast<KnobString*>( sKnob.get() );
            KnobFile* isFile = dynamic_cast<KnobFile*>( sKnob.get() );
            KnobOutputFile* isOutFile = dynamic_cast<KnobOutputFile*>( sKnob.get() );
            KnobPath* isPath = dynamic_cast<KnobPath*>( sKnob.get() );
            KnobButton* isBtn = dynamic_cast<KnobButton*>( sKnob.get() );
            KnobSeparator* isSep = dynamic_cast<KnobSeparator*>( sKnob.get() );
            KnobParametric* isParametric = dynamic_cast<KnobParametric*>( sKnob.get() );

            assert(isInt || isDbl || isBool || isChoice || isColor || isStr || isFile || isOutFile || isPath || isBtn || isSep || isParametric);

            if (isInt) {
                KnobIntPtr k;

                if (!found) {
                    k = AppManager::createKnob<KnobInt>(effect.get(), isRegular->getLabel(),
                                                        sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobInt>(found);
                    if (!k) {
                        continue;
                    }
                }
                const ValueExtraData* data = dynamic_cast<const ValueExtraData*>( isRegular->getExtraData() );
                assert(data);
                if (data) {
                    std::vector<int> minimums, maximums, dminimums, dmaximums;
                    for (int i = 0; i < k->getDimension(); ++i) {
                        minimums.push_back(data->min);
                        maximums.push_back(data->max);
                        dminimums.push_back(data->dmin);
                        dmaximums.push_back(data->dmax);
                    }
                    k->setMinimumsAndMaximums(minimums, maximums);
                    k->setDisplayMinimumsAndMaximums(dminimums, dmaximums);
                }
                knob = k;
            } else if (isDbl) {
                KnobDoublePtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobDouble>(effect.get(), isRegular->getLabel(),
                                                           sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobDouble>(found);
                    if (!k) {
                        continue;
                    }
                }
                const ValueExtraData* data = dynamic_cast<const ValueExtraData*>( isRegular->getExtraData() );
                assert(data);
                if (data) {
                    std::vector<double> minimums, maximums, dminimums, dmaximums;
                    for (int i = 0; i < k->getDimension(); ++i) {
                        minimums.push_back(data->min);
                        maximums.push_back(data->max);
                        dminimums.push_back(data->dmin);
                        dmaximums.push_back(data->dmax);
                    }
                    k->setMinimumsAndMaximums(minimums, maximums);
                    k->setDisplayMinimumsAndMaximums(dminimums, dmaximums);
                    // a copy of a param of a deprecated OpenFX Normalised type (#3043); none in older files
                    for (int i = 0; i < std::min( k->getDimension(), static_cast<int>( data->valueIsNormalized.size() ) ); ++i) {
                        const int state = data->valueIsNormalized[i];
                        if ( (state == eValueIsNormalizedX) || (state == eValueIsNormalizedY) ) {
                            k->setValueIsNormalized( i, static_cast<ValueIsNormalizedEnum>(state) );
                        }
                    }
                    // and of its default values, which a reset reads
                    for (int i = 0; i < std::min( k->getDimension(), static_cast<int>( data->defaultValueIsNormalized.size() ) ); ++i) {
                        const int axis = data->defaultValueIsNormalized[i];
                        if ( (axis == eValueIsNormalizedX) || (axis == eValueIsNormalizedY) ) {
                            k->setDefaultValueIsNormalized( i, static_cast<ValueIsNormalizedEnum>(axis) );
                        }
                    }
                }
                knob = k;

                if ( isRegular->getUseHostOverlayHandle() ) {
                    KnobDouble* isDbl = dynamic_cast<KnobDouble*>( knob.get() );
                    if (isDbl) {
                        isDbl->setHasHostOverlayHandle(true);
                    }
                }
            } else if (isBool) {
                KnobBoolPtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobBool>(effect.get(), isRegular->getLabel(),
                                                         sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobBool>(found);
                    if (!k) {
                        continue;
                    }
                }
                knob = k;
            } else if (isChoice) {
                KnobChoicePtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobChoice>(effect.get(), isRegular->getLabel(),
                                                           sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobChoice>(found);
                    if (!k) {
                        continue;
                    }
                }
                const ChoiceExtraData* data = dynamic_cast<const ChoiceExtraData*>( isRegular->getExtraData() );
                assert(data);
                if (data) {
                    std::vector<ChoiceOption> options(data->_entries.size());
                    for (std::size_t i =  0; i < options.size(); ++i) {
                        options[i].id = data->_entries[i];
                        if (i < data->_helpStrings.size()) {
                            options[i].tooltip = data->_helpStrings[i];
                        }
                    }
                    k->populateChoices(options);
                }
                knob = k;
            } else if (isColor) {
                KnobColorPtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobColor>(effect.get(), isRegular->getLabel(),
                                                          sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobColor>(found);
                    if (!k) {
                        continue;
                    }
                }
                const ValueExtraData* data = dynamic_cast<const ValueExtraData*>( isRegular->getExtraData() );
                assert(data);
                if (data) {
                    std::vector<double> minimums, maximums, dminimums, dmaximums;
                    for (int i = 0; i < k->getDimension(); ++i) {
                        minimums.push_back(data->min);
                        maximums.push_back(data->max);
                        dminimums.push_back(data->dmin);
                        dmaximums.push_back(data->dmax);
                    }
                    k->setMinimumsAndMaximums(minimums, maximums);
                    k->setDisplayMinimumsAndMaximums(dminimums, dmaximums);
                }
                knob = k;
            } else if (isStr) {
                KnobStringPtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobString>(effect.get(), isRegular->getLabel(),
                                                           sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobString>(found);
                    if (!k) {
                        continue;
                    }
                }
                const TextExtraData* data = dynamic_cast<const TextExtraData*>( isRegular->getExtraData() );
                assert(data);
                if (data) {
                    if (data->label) {
                        k->setAsLabel();
                    } else if (data->multiLine) {
                        k->setAsMultiLine();
                        if (data->richText) {
                            k->setUsesRichText(true);
                        }
                    }
                }
                knob = k;
            } else if (isFile) {
                KnobFilePtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobFile>(effect.get(), isRegular->getLabel(),
                                                         sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobFile>(found);
                    if (!k) {
                        continue;
                    }
                }
                const FileExtraData* data = dynamic_cast<const FileExtraData*>( isRegular->getExtraData() );
                assert(data);
                if (data && data->useSequences) {
                    k->setAsInputImage();
                }
                knob = k;
            } else if (isOutFile) {
                KnobOutputFilePtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobOutputFile>(effect.get(), isRegular->getLabel(),
                                                               sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobOutputFile>(found);
                    if (!k) {
                        continue;
                    }
                }
                const FileExtraData* data = dynamic_cast<const FileExtraData*>( isRegular->getExtraData() );
                assert(data);
                if (data && data->useSequences) {
                    k->setAsOutputImageFile();
                }
                knob = k;
            } else if (isPath) {
                KnobPathPtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobPath>(effect.get(), isRegular->getLabel(),
                                                         sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobPath>(found);
                    if (!k) {
                        continue;
                    }
                }
                const PathExtraData* data = dynamic_cast<const PathExtraData*>( isRegular->getExtraData() );
                assert(data);
                if (data && data->multiPath) {
                    k->setMultiPath(true);
                }
                knob = k;
            } else if (isBtn) {
                KnobButtonPtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobButton>(effect.get(), isRegular->getLabel(),
                                                           sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobButton>(found);
                    if (!k) {
                        continue;
                    }
                }
                knob = k;
            } else if (isSep) {
                KnobSeparatorPtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobSeparator>(effect.get(), isRegular->getLabel(),
                                                              sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobSeparator>(found);
                    if (!k) {
                        continue;
                    }
                }
                knob = k;
            } else if (isParametric) {
                KnobParametricPtr k;
                if (!found) {
                    k = AppManager::createKnob<KnobParametric>(effect.get(), isRegular->getLabel(), sKnob->getDimension(), false);
                } else {
                    k = std::dynamic_pointer_cast<KnobParametric>(found);
                    if (!k) {
                        continue;
                    }
                }
                knob = k;
            }

            assert(knob);
            if (!knob) {
                continue;
            }
            knob->cloneDefaultValues( sKnob.get() );
            KnobChoice* isChoiceKnob = isChoice ? dynamic_cast<KnobChoice*>( knob.get() ) : NULL;
            assert(!isChoice || isChoiceKnob);
            if ( !isChoiceKnob || !restoreChoiceByOptionID(*isChoiceKnob, *isRegular) ) {
                knob->clone( sKnob.get() );
            }
            knob->setAsUserKnob(true);
            if (group) {
                group->addKnob(knob);
            } else if (page) {
                page->addKnob(knob);
            }

            knob->setIsPersistent( isRegular->isPersistent() );
            knob->setAnimationEnabled( isRegular->isAnimationEnabled() );
            // the interpolation of the new keyframes of a copy of a param whose plug-in set kOfxParamInterpType
            const ValueExtraData* valueData = dynamic_cast<const ValueExtraData*>( isRegular->getExtraData() );
            if ( valueData && (valueData->keyFrameInterpolation >= 0) && (valueData->keyFrameInterpolation < eKeyframeTypeNone) &&
                 KnobI::isDefaultKeyFrameInterpolation( static_cast<KeyframeTypeEnum>(valueData->keyFrameInterpolation) ) ) {
                knob->setDefaultKeyFrameInterpolation( static_cast<KeyframeTypeEnum>(valueData->keyFrameInterpolation) );
            }
            knob->dropKeyFramesIfNotAnimating();
            knob->setEvaluateOnChange( isRegular->getEvaluatesOnChange() );
            knob->setName( isRegular->getName() );
            knob->setHintToolTip( isRegular->getHintToolTip() );
            if ( !isRegular->triggerNewLine() ) {
                knob->setAddNewLine(false);
            }
        }
    }
} // Node::Implementation::restoreUserKnobsRecursive


void
Node::Implementation::storeKnobLinksRecursive(const GroupKnobSerialization* group,
                                              const std::map<std::string, std::string>& oldNewScriptNamesMapping)
{
    const std::list<KnobSerializationBasePtr>&  children = group->getChildren();

    for (std::list<KnobSerializationBasePtr>::const_iterator it = children.begin(); it != children.end(); ++it) {
        GroupKnobSerialization* isGrp = dynamic_cast<GroupKnobSerialization*>( it->get() );
        KnobSerialization* isRegular = dynamic_cast<KnobSerialization*>( it->get() );
        assert(isGrp || isRegular);
        if (isGrp) {
            storeKnobLinksRecursive(isGrp, oldNewScriptNamesMapping);
        } else if (isRegular) {
            KnobIPtr knob =  _publicInterface->getKnobByName( isRegular->getName() );
            if (!knob) {
                LogEntry::LogEntryColor c;
                if (_publicInterface->getColor(&c.r, &c.g, &c.b)) {
                    c.colorSet = true;
                }

                QString err = tr("Could not find a parameter named %1").arg( QString::fromUtf8( (*it)->getName().c_str() ) );
                appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( _publicInterface->getScriptName_mt_safe().c_str() ), QDateTime::currentDateTime(), err, false, c);
                continue;
            }
            isRegular->storeKnobLinks(knob);
            isRegular->restoreExpressions(knob, oldNewScriptNamesMapping);
        }
    }
}


void
Node::storeKnobsLinks(const NodeSerialization & serialization,
                      const std::map<std::string, std::string>& oldNewScriptNamesMapping)
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    const NodeSerialization::KnobValues & knobsValues = serialization.getKnobsValues();
    const ProjectBeingLoadedInfo projectInfos = getApp()->getProjectBeingLoadedInfo();
    // a Roto node: the expressions restored on its parameters are not given to the selected shapes, which restore theirs
    const RotoContext::RestoringExpressions restoringRotoExpressions(_imp->rotoContext);
    // indexed once for all the knobs (SavedKnobs)
    const SavedKnobs saved(*this, knobsValues);
    ///try to find a serialized value for this knob
    for (NodeSerialization::KnobValues::const_iterator it = knobsValues.begin(); it != knobsValues.end(); ++it) {
        KnobIPtr knob = getKnobByName( (*it)->getName() );
        if (!knob) {
            // a parameter renamed since the project was saved, which loadKnob() loaded under its new name
            std::string name = (*it)->getName();
            if ( filterKnobNameCompat(getPluginID(), getMajorVersion(), getMinorVersion(), projectInfos.vMajor, projectInfos.vMinor, projectInfos.vRev, &name) ) {
                knob = getKnobByName(name);
            }
        }
        if (!knob) {
            // a parameter renamed by letter case only, which loadKnob() loaded (#2935)
            knob = getKnobOfSavedCaseVariant(*it, saved);
        }
        if (!knob) {
            std::string savedChoiceName;
            if ( getChoiceOfPre23PlaneHelper(**it, &savedChoiceName) && !(*it)->hasLinksOrExpressions() ) {
                // the helper string of a multi-plane choice before Natron 2.3, whose value loadKnob() gave to the choice
                continue;
            }
            if ( isWriterColorLayerHelper(**it) ) {
                // the output layer of a writer before Natron 2.3, the Color plane, which writers write
                continue;
            }
            if ( filterKnobObsoleteCompat(getPluginID(), getMajorVersion(), **it) ) {
                // a parameter that the plug-in no longer has, saved with the value that made no difference
                continue;
            }
        }
        if (!knob) {
            LogEntry::LogEntryColor c;
            if (getColor(&c.r, &c.g, &c.b)) {
                c.colorSet = true;
            }

            QString err = tr("Could not find a parameter named %1").arg( QString::fromUtf8( (*it)->getName().c_str() ) );
            appPTR->writeToErrorLog_mt_safe(QString::fromUtf8( getScriptName_mt_safe().c_str() ), QDateTime::currentDateTime(), err, false, c);
            continue;
        }
        (*it)->storeKnobLinks(knob);
        (*it)->restoreExpressions(knob, oldNewScriptNamesMapping);
    }

    const std::list<GroupKnobSerializationPtr>& userKnobs = serialization.getUserPages();
    for (std::list<GroupKnobSerializationPtr>::const_iterator it = userKnobs.begin(); it != userKnobs.end(); ++it) {
        _imp->storeKnobLinksRecursive( (*it).get(), oldNewScriptNamesMapping );
    }

    // the expressions of the shapes and strokes of a Roto node, as those of its parameters
    if (_imp->rotoContext) {
        _imp->rotoContext->restoreItemsExpressions( oldNewScriptNamesMapping, !serialization.isSavedByNatron26OrLater() );
    }
}


void
Node::Implementation::restoreKnobLinksRecursive(const NodesList & allNodes,
                                                const KnobGroupPtr& group,
                                                const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                                                bool throwOnFailure)
{
    const std::vector<KnobIPtr>& children = group->getChildren();

    for (std::vector<KnobIPtr>::const_iterator it = children.begin(); it != children.end(); ++it) {
        (*it)->restoreLinks(allNodes, oldNewScriptNamesMapping, throwOnFailure);
        KnobGroupPtr isGroup = std::dynamic_pointer_cast<KnobGroup>(*it);
        if (isGroup) {
            restoreKnobLinksRecursive(allNodes, isGroup, oldNewScriptNamesMapping, throwOnFailure);
        }
    }
}


void
Node::restoreKnobsLinks(const NodesList & allNodes,
                        const std::map<std::string, std::string>& oldNewScriptNamesMapping,
                        bool throwOnFailure)
{
    ////Only called by the main-thread
    assert( QThread::currentThread() == qApp->thread() );

    std::vector<KnobIPtr> knobs = getKnobs();
    for (std::vector<KnobIPtr>::iterator it = knobs.begin(); it != knobs.end(); ++it) {
        (*it)->restoreLinks(allNodes, oldNewScriptNamesMapping, throwOnFailure);
        KnobGroupPtr group = std::dynamic_pointer_cast<KnobGroup>(*it);
        if (group) {
            _imp->restoreKnobLinksRecursive(allNodes, group, oldNewScriptNamesMapping, throwOnFailure);
        }
    }
}


void
Node::doDestroyNodeInternalEnd(bool autoReconnect)
{
    // The app may be gone when a destruction that waited for the renders to quit ends (see
    // destroyNode()): the internal app of a Precomp node quits when the Precomp node is
    // destroyed (#1501), and its project is gone with it. The node is then not removed from the
    // project (deactivate() and the input changes it causes need the app and the project), but
    // its renders, cache entries and effect are still cleaned up below (its Python variable is
    // deleted by deactivate() only, see below).
    AppInstancePtr app = getApp();

    ///Remove the node from the project
    if (app) {
        deactivate(NodesList(),
                   true,
                   autoReconnect,
                   true,
                   false);
    }


    {
        NodeGuiIPtr guiPtr = _imp->guiPointer.lock();
        if (guiPtr) {
            guiPtr->destroyGui();
        }
    }

    ///If its a group, clear its nodes
    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( _imp->effect.get() );
    if (isGrp) {
        isGrp->clearNodesBlocking();
    }

    // The internal nodes of the shapes and strokes of a Roto or RotoPaint node are in the project (the items create them
    // with no group, RotoDrawableItem::createNodes()), not in the node: they go with it. They stayed in the project until
    // it closed, and since the Python attribute of the node leaked its RotoContext, until Natron quit (#2615).
    if (_imp->rotoContext) {
        // the functions of the items' expressions hold the items (thisItem)
        _imp->rotoContext->uninstallAllExpressions();
        NodesList internalNodes;
        _imp->rotoContext->getRotoPaintTreeNodes(&internalNodes);
        for (const NodePtr& internalNode : internalNodes) {
            internalNode->destroyNode(false /*blockingDestroy: they render only for it, and it no longer does*/, false /*autoReconnect*/);
        }
    }
    // So is the decoder of a Read node (ReadNodePrivate::createReadNode() creates it with no group; the encoder of a
    // Write node is in the Write node, a group, cleared above): it goes with it. It stayed in the project, deactivated,
    // until the project closed.
    ReadNode* isRead = dynamic_cast<ReadNode*>( _imp->effect.get() );
    if (isRead) {
        isRead->destroyEmbeddedReader();
    }


    ///Quit any rendering
    OutputEffectInstance* isOutput = dynamic_cast<OutputEffectInstance*>( _imp->effect.get() );
    if (isOutput) {
        isOutput->getRenderEngine()->quitEngine(true);
    }

    ///Remove all images in the cache associated to this node
    ///This will not remove from the disk cache if the project is closing
    const bool cacheEntriesRemoved = removeAllImagesFromCache(false);
    {
        // The cleaner threads of the caches remove the entries later: a node created in the meantime must not get
        // this cache ID, else they would remove its entries too (#1848). When the project closes, nothing is removed
        // (the disk cache keeps its entries for the next time the project is opened): the cache ID is not retired,
        // and the node gets it again then (#1855).
        std::string cacheID;
        bool reserved;
        {
            QMutexLocker l(&_imp->nameMutex);
            reserved = _imp->cacheIDReserved;
            _imp->cacheIDReserved = false;
            cacheID = _imp->cacheID;
        }
        if (reserved) {
            appPTR->releaseCacheID(cacheID, cacheEntriesRemoved);
        }
    }

    if (app) {
        app->recheckInvalidExpressions();
    }

    // The node goes for good: the expressions that read its knobs no longer depend on them, else the dependencies
    // would outlive the knobs (KnobHelper::clearExpression()). deactivate() keeps them, for an undo that activates the
    // node again. It also leaves the expressions of the parameters of the node's Group valid, for that undo: they are
    // now invalid, as a project load that deletes the node makes them (unlinkDependentsOfDeletedNode()). After the
    // check above, which would have found the node again.
    {
        const KnobHolder* parentGroup = dynamic_cast<const NodeGroup*>( getGroup().get() );
        const KnobsVec knobs = getKnobs();
        for (KnobsVec::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
            KnobHelper* knob = dynamic_cast<KnobHelper*>( it->get() );
            if (!knob) {
                continue;
            }
            KnobI::ListenerDimsMap listeners;
            knob->getListeners(listeners);
            for (KnobI::ListenerDimsMap::const_iterator l = listeners.begin(); l != listeners.end(); ++l) {
                const KnobIPtr listener = l->first.lock();
                if ( !listener || !parentGroup || (listener->getHolder() != parentGroup) ) {
                    continue;
                }
                for (std::size_t dim = 0; dim < l->second.size(); ++dim) {
                    if ( l->second[dim].isListening && l->second[dim].isExpr && !listener->getExpression( (int)dim ).empty() ) {
                        listener->setExpressionInvalid( (int)dim, false, tr("Missing node %1 in expression.")
                                                        .arg( QString::fromUtf8( getFullyQualifiedName().c_str() ) ).toStdString() );
                    }
                }
            }
            knob->removeDependenciesOfListeners();
        }
    }

    // The Python variable of the node is not deleted here: deactivate() deleted it (above, or when the node was
    // deleted in the node graph or by a deferred destroyNode()), and its script name may now be the name of
    // another node, whose variable this would delete (#1805). Without an app, there is no variable to delete.

    ///Disconnect all inputs
    /*int maxInputs = getNInputs();
       for (int i = 0; i < maxInputs; ++i) {
       disconnectInput(i);
       }*/

    ///Kill the effect
    if (_imp->effect) {
        _imp->effect->clearPluginMemoryChunks();
    }
    {
        // a render thread may copy it meanwhile (getEffectInstance()); the effect itself is released outside the
        // lock, by the last of its owners
        EffectInstancePtr effect;
        {
            QMutexLocker k(&_imp->effectMutex);
            effect.swap(_imp->effect);
        }
    }

    ///If inside the group, remove it from the group
    ///the use_count() after the call to removeNode should be 2 and should be the shared_ptr held by the caller and the
    ///thisShared ptr

    ///If not inside a gorup or inside fromDest the shared_ptr is probably invalid at this point
    NodeCollectionPtr thisGroup = getGroup();
    if ( thisGroup ) {
        thisGroup->removeNode(this);
    }

} // Node::doDestroyNodeInternalEnd


NATRON_NAMESPACE_ANONYMOUS_ENTER

class NodeDestroyNodeInternalArgs
    : public GenericWatcherCallerArgs
{
public:

    bool autoReconnect;

    NodeDestroyNodeInternalArgs()
        : GenericWatcherCallerArgs()
        , autoReconnect(false)
    {}

    virtual ~NodeDestroyNodeInternalArgs() {}
};

typedef std::shared_ptr<NodeDestroyNodeInternalArgs> NodeDestroyNodeInternalArgsPtr;

NATRON_NAMESPACE_ANONYMOUS_EXIT


void
Node::onProcessingQuitInDestroyNodeInternal(int taskID,
                                            const GenericWatcherCallerArgsPtr& args)
{
    if (!_imp->renderWatcher) {
        // a blocking destroyNode() ended the destruction meanwhile, before this queued signal was delivered
        return;
    }
    assert(taskID == (int)NodeRenderWatcher::eBlockingTaskQuitAnyProcessing);
    Q_UNUSED(taskID);
    assert(args);
    NodeDestroyNodeInternalArgs* thisArgs = dynamic_cast<NodeDestroyNodeInternalArgs*>( args.get() );
    assert(thisArgs);
    doDestroyNodeInternalEnd(thisArgs ? thisArgs->autoReconnect : false);
    _imp->renderWatcher.reset();
}


NATRON_NAMESPACE_ANONYMOUS_ENTER
// The number of PythonCallbackScope objects alive in this thread
thread_local int pythonCallbacksRunning = 0;
NATRON_NAMESPACE_ANONYMOUS_EXIT

Node::PythonCallbackScope::PythonCallbackScope()
{
    ++pythonCallbacksRunning;
}

Node::PythonCallbackScope::~PythonCallbackScope()
{
    --pythonCallbacksRunning;
}

bool
Node::PythonCallbackScope::isRunning()
{
    return pythonCallbacksRunning > 0;
}

bool
Node::markDestroyPending()
{
    return !_imp->destroyPending.exchange(true);
}

void
Node::unmarkDestroyPending()
{
    assert( QThread::currentThread() == qApp->thread() );
    _imp->destroyPending = false;
}

bool
Node::isDestroyPending() const
{
    return _imp->destroyPending;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER
// The innermost RenderCallbackScope of this thread
thread_local const Node::RenderCallbackScope* renderCallbackOfThread = nullptr;
NATRON_NAMESPACE_ANONYMOUS_EXIT

Node::RenderCallbackScope::RenderCallbackScope(const NodePtr& node)
    : _node(node)
    , _running( std::make_shared<int>(0) )
    , _previous(renderCallbackOfThread)
{
    if (_node) {
        ++_node->_imp->renderCallbacksRunning;
    }
    renderCallbackOfThread = this;
}

Node::RenderCallbackScope::~RenderCallbackScope()
{
    renderCallbackOfThread = _previous;
    if (_node) {
        --_node->_imp->renderCallbacksRunning;
    }
}

std::weak_ptr<int>
Node::RenderCallbackScope::runningCallbackOfThread()
{
    return renderCallbackOfThread ? std::weak_ptr<int>(renderCallbackOfThread->_running) : std::weak_ptr<int>();
}

bool
Node::isRenderCallbackRunning() const
{
    return _imp->renderCallbacksRunning > 0;
}

NATRON_NAMESPACE_ANONYMOUS_ENTER
// Quits the processing of the nodes that still process, as the watcher of a deferred destruction does, with the Python
// GIL released if this thread holds it: the renders that are quit may need it (their callbacks)
void
quitProcessing_blocking(const NodesList& nodes)
{
    PythonGILUnlocker gilUnlocker; // if this thread holds the GIL

    for (NodesList::const_iterator it = nodes.begin(); it != nodes.end(); ++it) {
        if ( !(*it)->areAllProcessingThreadsQuit() ) {
            (*it)->quitAnyProcessing_blocking(false);
        }
    }
}
NATRON_NAMESPACE_ANONYMOUS_EXIT

void
Node::stopDeferredDestruction_blocking()
{
    if (!_imp->renderWatcher) {
        return;
    }
    assert( QThread::currentThread() == qApp->thread() );
    {
        PythonGILUnlocker gilUnlocker; // if this thread holds the GIL: the watcher's task may need it
        // Quit the watched nodes here first: the watcher's quit may wait for this thread (a scheduler that waits for
        // a function run on the main thread, e.g. a viewer's playback), so that waiting for the watcher could block
        NodesList nodesToQuit;
        nodesToQuit.push_back( shared_from_this() );
        NodeGroup* isGrp = dynamic_cast<NodeGroup*>( _imp->effect.get() );
        if (isGrp) {
            isGrp->getNodes_recursive(nodesToQuit, false);
        }
        quitProcessing_blocking(nodesToQuit);
        // Drops the watcher's task if it hasn't started, else waits for it, which the quit above has ended
        _imp->renderWatcher->stopWatching();
    }
    // A signal that the watcher already queued then finds no destruction pending
    // (onProcessingQuitInDestroyNodeInternal())
    _imp->renderWatcher.reset();
}

void
Node::destroyNode(bool blockingDestroy, bool autoReconnect)
{
    if (!_imp->effect) {
        return;
    }

    {
        QMutexLocker k(&_imp->isBeingDestroyedMutex);
        _imp->isBeingDestroyed = true;
    }

    // No preview starts from now on
    _imp->forbidPreviews();
    if (blockingDestroy) {
        // A deferred destruction may be pending (a destroyNode() that didn't block while the node processed, e.g.
        // Effect.destroy() from a Python callback, see below): its watcher thread quits the processing, and its
        // queued signal ends the destruction, which nothing delivers once no event loop runs (the closing of the
        // project at the exit of NatronRenderer -t). The node and its watcher then held each other (the nodes to
        // watch), so neither was ever deleted, and the watcher's thread could still be quitting the node while this
        // thread destroyed it. End the processing and the watcher first.
        stopDeferredDestruction_blocking();
        if ( !areAllProcessingThreadsQuit() ) {
            quitAnyProcessing_blocking(false);
        }
        doDestroyNodeInternalEnd(autoReconnect);

        return;
    }

    // A deferred destruction is already pending (e.g. a second Effect.destroy())
    if (_imp->renderWatcher) {
        return;
    }

    NodeGroup* isGrp = dynamic_cast<NodeGroup*>( _imp->effect.get() );
    NodesList nodesToWatch;
    nodesToWatch.push_back( shared_from_this() );
    if (isGrp) {
        isGrp->getNodes_recursive(nodesToWatch, false);
    }
    // The node is destroyed at once (#1805), unless it or a node in it is processing, or a Python callback of a
    // node is running: the code that runs the callback may still use the node (e.g. a node that destroys itself
    // from its onParamChanged callback). The destruction is then done once the processing has quit, from the
    // event loop.
    const bool callbackRunning = PythonCallbackScope::isRunning();
    bool destroyNow = !callbackRunning;
    for (NodesList::const_iterator it = nodesToWatch.begin(); it != nodesToWatch.end(); ++it) {
        (*it)->_imp->forbidPreviews();
        destroyNow = destroyNow && (*it)->areAllProcessingThreadsQuit();
    }
    if (destroyNow) {
        doDestroyNodeInternalEnd(autoReconnect);
    } else if ( !callbackRunning && appPTR->isBackground() && ( QThread::currentThread() == qApp->thread() ) ) {
        // Only the processing defers the destruction, and in background mode (NatronRenderer) no event loop delivers
        // the watcher's signal that ends it: a Write destroyed just after app.render(), whose scheduler thread is still
        // there, stayed in the project with its watcher thread (one per destroyed node) until the project closed at
        // exit, where they raced that close (#2623). Quit the processing here and destroy the node at once, as that
        // close does.
        quitProcessing_blocking(nodesToWatch);
        doDestroyNodeInternalEnd(autoReconnect);
    } else {
        _imp->renderWatcher = std::make_shared<NodeRenderWatcher>(nodesToWatch);
        QObject::connect( _imp->renderWatcher.get(), SIGNAL(taskFinished(int,GenericWatcherCallerArgsPtr)), this, SLOT(onProcessingQuitInDestroyNodeInternal(int,GenericWatcherCallerArgsPtr)) );
        NodeDestroyNodeInternalArgsPtr args = std::make_shared<NodeDestroyNodeInternalArgs>();
        args->autoReconnect = autoReconnect;
        _imp->renderWatcher->scheduleBlockingTask(NodeRenderWatcher::eBlockingTaskQuitAnyProcessing, args);
        // Until then, the node is deactivated, as a node deleted in the node graph is (and as
        // doDestroyNodeInternalEnd() does first): it is no longer found, its script name is free and its outputs
        // are reconnected before destroy() returns (#1805). After the watcher is set, so that a destroyNode() from
        // the callbacks that deactivate() runs (e.g. onNodeDeletion) finds the destruction pending.
        if ( getApp() ) {
            deactivate(NodesList(),
                       true,
                       autoReconnect,
                       true,
                       false);
        }
    }
} // Node::destroyNodeInternal


bool
Node::isSupportedComponent(int inputNb,
                           const ImagePlaneDesc& comp) const
{
    QMutexLocker l(&_imp->inputsMutex);

    if (inputNb >= 0) {
        // While a GroupInput is being activated, getNInputs() may be larger than inputsComponents.size()
        if ( inputNb >= (int)_imp->inputsComponents.size() ) {
            return false;
        }
        std::list<ImagePlaneDesc>::const_iterator found =
            std::find(_imp->inputsComponents[inputNb].begin(), _imp->inputsComponents[inputNb].end(), comp);

        return found != _imp->inputsComponents[inputNb].end();
    } else {
        assert(inputNb == -1);
        std::list<ImagePlaneDesc>::const_iterator found =
            std::find(_imp->outputComponents.begin(), _imp->outputComponents.end(), comp);

        return found != _imp->outputComponents.end();
    }
}


// depth if the plug-in supports it, whatever the order of its supported depths; else float, short or 8 bits, the first
// that it supports (a plug-in that listed float before 8 bits got float for an 8-bit input)
ImageBitDepthEnum
Node::getClosestSupportedBitDepth(ImageBitDepthEnum depth)
{
    if ( isSupportedBitDepth(depth) ) {
        return depth;
    }

    bool foundShort = false;
    bool foundByte = false;

    for (std::list<ImageBitDepthEnum>::const_iterator it = _imp->supportedDepths.begin(); it != _imp->supportedDepths.end(); ++it) {
        if (*it == eImageBitDepthFloat) {
            return eImageBitDepthFloat;
        } else if (*it == eImageBitDepthShort) {
            foundShort = true;
        } else if (*it == eImageBitDepthByte) {
            foundByte = true;
        }
    }
    if (foundShort) {
        return eImageBitDepthShort;
    } else if (foundByte) {
        return eImageBitDepthByte;
    } else {
        ///The plug-in doesn't support any bitdepth, the program shouldn't even have reached here.
        assert(false);

        return eImageBitDepthNone;
    }
}

ImageBitDepthEnum
Node::getBestSupportedBitDepth() const
{
    bool foundShort = false;
    bool foundByte = false;

    for (std::list<ImageBitDepthEnum>::const_iterator it = _imp->supportedDepths.begin(); it != _imp->supportedDepths.end(); ++it) {
        switch (*it) {
        case eImageBitDepthByte:
            foundByte = true;
            break;

        case eImageBitDepthShort:
            foundShort = true;
            break;

        case eImageBitDepthHalf:
            break;

        case eImageBitDepthFloat:

            return eImageBitDepthFloat;

        case eImageBitDepthNone:
            break;
        }
    }

    if (foundShort) {
        return eImageBitDepthShort;
    } else if (foundByte) {
        return eImageBitDepthByte;
    } else {
        ///The plug-in doesn't support any bitdepth, the program shouldn't even have reached here.
        assert(false);

        return eImageBitDepthNone;
    }
}

bool
Node::isSupportedBitDepth(ImageBitDepthEnum depth) const
{
    return std::find(_imp->supportedDepths.begin(), _imp->supportedDepths.end(), depth) != _imp->supportedDepths.end();
}


NATRON_NAMESPACE_EXIT
