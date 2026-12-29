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

// A parameter that a plug-in sets in an instance-changed action (kOfxActionInstanceChanged, for a parameter or a clip,
// or kOfxActionEndInstanceChanged) is evaluated once the action has returned, whatever path called the action: the
// evaluation refreshes the clip preferences, and a plug-in may hold, while it sets the parameter, a lock that its clip
// preferences action takes. ReadOIIO sets its layer under the lock of its layer menu, which its getClipComponents
// takes: a call outside a beginChanges()/endChanges() block of the node deadlocked when a Python project loaded
// (#2099), and the other such paths could deadlock the same way (#2102), the actions of its overlay interact
// included (#2479). The plug-in,
// net.natron.test.InstanceChangedLock (Tests/OfxTestPlugin/NatronTestPluginInstanceChangedLock.cpp), counts the clip
// preferences actions run while it holds its "lock", instead of deadlocking.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <functional>
#include <list>
#include <string>

#include <gtest/gtest.h>

#include <QFile>
#include <QPointF>
#include <QString>
#include <QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OfxEffectInstance.h"
#include "Engine/Project.h"
#include "Engine/ReadNode.h"
#include "Engine/RenderScale.h"
#include "Engine/WriteNode.h"

#include "OfxTestPlugin.h"

#define kInstanceChangedLock "net.natron.test.InstanceChangedLock"
// its reader variant, with the ID of a bundled reader (see the plug-in)
#define kInstanceChangedLockReader "net.sf.openfx.BlackmagicRAW"

NATRON_NAMESPACE_USING

// Each path that calls an instance-changed action of the plug-in, in which it sets "layer" under its lock: the clip
// preferences are refreshed after the action, never inside it.
TEST(OfxInstanceChangedLock, ClipPreferencesAreRefreshedAfterTheAction)
{
    if (!NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kInstanceChangedLock })) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr source = nodes.create(kNatronTestPluginGenerator);
    NodePtr node = nodes.create(kInstanceChangedLock);
    ASSERT_TRUE(source && node);
    ASSERT_TRUE(node->getApp()->getProject()->connectNodes(0, source, node));
    const EffectInstancePtr effect = node->getEffectInstance();
    const KnobIntPtr trigger = std::dynamic_pointer_cast<KnobInt>(node->getKnobByName("trigger"));
    const KnobIntPtr triggerEnd = std::dynamic_pointer_cast<KnobInt>(node->getKnobByName("triggerEnd"));
    const KnobIntPtr layer = std::dynamic_pointer_cast<KnobInt>(node->getKnobByName("layer"));
    ASSERT_TRUE(effect && trigger && triggerEnd && layer);
    const double time = effect->getCurrentTime();

    struct Case
    {
        const char* name;
        std::function<void()> change;
    };
    const Case cases[] = {
        // a control: setValue() is in its own block, already safe before #2102
        {
            "a user edit (setValue)", [&]()
            {
                trigger->setValue(trigger->getValue() + 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
            }
        },
        // as the multi-instance panel, the tracker and the viewer toolbar of a node do
        {
            "a direct call of onKnobValueChanged_public()", [&]()
            {
                effect->onKnobValueChanged_public(trigger.get(), eValueChangedReasonPluginEdited, time, ViewIdx(0), true);
            }
        },
        // a value set on another thread: its change is handled on the main thread (KnobHolder::endChanges())
        {
            "a value set on another thread", [&]()
            {
                {
                    NatronTest::JoiningThread thread([&trigger]() {
                        trigger->setValue(trigger->getValue() + 1, ViewSpec::all(), 0, eValueChangedReasonUserEdited, NULL);
                    });
                }
                KnobHolder::handleChangesPostedToMainThread();
            }
        },
        {
            "a restore defaults (resetKnobsToDefaultValues())", [&]()
            {
                effect->resetKnobsToDefaultValues(std::list<KnobIPtr>(1, trigger), -1, time);
            }
        },
        // the plug-in sets "layer" in the kOfxActionEndInstanceChanged of the group of the restored values
        {
            "a restore defaults, set in kOfxActionEndInstanceChanged", [&]()
            {
                effect->resetKnobsToDefaultValues(std::list<KnobIPtr>(1, triggerEnd), -1, time);
            }
        },
        {
            "a set in kOfxActionEndInstanceChanged", [&]()
            {
                effect->onKnobValueChanged_public(triggerEnd.get(), eValueChangedReasonUserEdited, time, ViewIdx(0), true);
            }
        },
        // the input clip changes. A control: Node::onInputChanged() is in an input edition, during which the node is
        // not evaluated (KnobHolder::endChanges()), already safe before #2102
        {
            "an input connection (onInputChanged())", [&]()
            {
                ASSERT_TRUE(node->getApp()->getProject()->disconnectNodes(source, node));
                ASSERT_TRUE(node->getApp()->getProject()->connectNodes(0, source, node));
            }
        },
        // kOfxActionSyncPrivateData, which may set parameters (ofxParameter.rst, "Setting Parameters"), e.g. before the
        // node is saved or copied, or in a metadata refresh (EffectInstance::getPreferredMetadata_public())
        {
            "kOfxActionSyncPrivateData (onSyncPrivateDataRequested())", [&]()
            {
                OfxEffectInstance* ofx = dynamic_cast<OfxEffectInstance*>( effect.get() );
                ASSERT_TRUE(ofx);
                ofx->onSyncPrivateDataRequested();
            }
        },
        // the same action, run by kOfxActionPurgeCaches's caller after the purge (OfxEffectInstance::purgeCaches())
        {
            "kOfxActionSyncPrivateData after a purge (purgeCaches())", [&]()
            {
                effect->purgeCaches();
            }
        },
        // as after a paste, a PyPlug instance or a Python project (AppInstance::notifyInputsConnectedInNodeTree())
        {
            "the inputs restored after a node tree is created (onInputsRestoredAfterProjectLoad())", [&]()
            {
                node->onInputsRestoredAfterProjectLoad();
            }
        },
    };

    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        const int layerBefore = layer->getValue();
        const int clipPreferences = NatronTestPlugin::counter("InstanceChangedLock.clipPreferences");
        const int underLock = NatronTestPlugin::counter("InstanceChangedLock.clipPreferencesUnderLock");
        ASSERT_NO_FATAL_FAILURE(c.change());
        EXPECT_LT(layerBefore, layer->getValue()) << "the plug-in did not set its parameter";
        EXPECT_EQ(underLock, NatronTestPlugin::counter("InstanceChangedLock.clipPreferencesUnderLock"))
                << "the clip preferences were refreshed inside the action, under the plug-in's lock (a deadlock with ReadOIIO)";
        EXPECT_LT(clipPreferences, NatronTestPlugin::counter("InstanceChangedLock.clipPreferences"))
                << "the clip preferences were not refreshed";
    }
}

// ReadOIIO's path (#2099): the decoder inside a Read node sets "layer" under its lock in the kOfxActionInstanceChanged of
// its file, called directly, as AppInstance::runPythonProjectScript() and ReadNode do. The knobs of the decoder belong
// to the Read node (OfxParamToKnob::getKnobHolder()), so the block must be the Read node's.
TEST(OfxInstanceChangedLock, DecoderInsideARead)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kInstanceChangedLockReader }) ) {
        return;
    }
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    const QString file = dir.filePath( QString::fromUtf8("image.natrontestlock") );
    {
        QFile f(file);
        ASSERT_TRUE( f.open(QIODevice::WriteOnly) );
    }
    NatronTest::NodeScope nodes;
    // a Read node with the test decoder, as app.createReader() creates it
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( kInstanceChangedLockReader, app->getProject() );
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, file.toStdString() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    NodePtr read = nodes.add( app->createNode(args) );
    ASSERT_TRUE(read);
    ReadNode* isRead = dynamic_cast<ReadNode*>( read->getEffectInstance().get() );
    ASSERT_TRUE(isRead);
    const NodePtr decoder = isRead->getEmbeddedReader();
    ASSERT_TRUE(decoder);
    ASSERT_EQ( std::string(kInstanceChangedLockReader), decoder->getPluginID() ) << "the Read node did not take the test decoder";
    const KnobIPtr fileKnob = decoder->getKnobByName(kOfxImageEffectFileParamName);
    const KnobIntPtr layer = std::dynamic_pointer_cast<KnobInt>( decoder->getKnobByName("layer") );
    ASSERT_TRUE(fileKnob && layer);
    ASSERT_EQ( read->getEffectInstance().get(), fileKnob->getHolder() ) << "the knobs of the decoder are not the Read node's";

    const int layerBefore = layer->getValue();
    const int clipPreferences = NatronTestPlugin::counter("InstanceChangedLock.clipPreferences");
    const int underLock = NatronTestPlugin::counter("InstanceChangedLock.clipPreferencesUnderLock");
    decoder->getEffectInstance()->onKnobValueChanged_public(fileKnob.get(), eValueChangedReasonUserEdited, decoder->getEffectInstance()->getCurrentTime(),
                                                            ViewIdx(0), true);
    EXPECT_LT( layerBefore, layer->getValue() ) << "the decoder did not set its parameter";
    EXPECT_EQ( underLock, NatronTestPlugin::counter("InstanceChangedLock.clipPreferencesUnderLock") )
        << "the clip preferences were refreshed inside the action, under the decoder's lock (the deadlock of #2099)";
    EXPECT_LT( clipPreferences, NatronTestPlugin::counter("InstanceChangedLock.clipPreferences") )
        << "the clip preferences were not refreshed";
}

// The encoder inside a Write node sets a clip preferences parameter under its lock in the kOfxActionInstanceChanged of its
// Source clip, when its input changes (Node::onInputChanged()). The input edition keeps the encoder's node from being
// evaluated, but the knobs of the encoder belong to the Write node, so the block must be the Write node's (#2479). The
// test writer has the ID of WritePFM (Tests/OfxTestPlugin/NatronTestPluginVersions.cpp), whose newest major it is in
// this process.
TEST(OfxInstanceChangedLock, EncoderInsideAWrite)
{
    if ( !NatronTestPlugin::requireTestPlugins({ PLUGINID_OFX_WRITEPFM }) ) {
        return;
    }
    QTemporaryDir dir;
    ASSERT_TRUE( dir.isValid() );
    NatronTest::NodeScope nodes;
    // a Write node with the test encoder, as app.createWriter() creates it
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_OFX_WRITEPFM, app->getProject() );
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName,
                                            dir.filePath( QString::fromUtf8("image.natrontestversion") ).toStdString() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    NodePtr write = nodes.add( app->createNode(args) );
    ASSERT_TRUE(write);
    WriteNode* isWrite = dynamic_cast<WriteNode*>( write->getEffectInstance().get() );
    ASSERT_TRUE(isWrite);
    const NodePtr encoder = isWrite->getEmbeddedWriter();
    ASSERT_TRUE(encoder);
    ASSERT_EQ( std::string(PLUGINID_OFX_WRITEPFM), encoder->getPluginID() );
    ASSERT_LE( 90, encoder->getMajorVersion() ) << "the Write node did not take the test encoder";
    const KnobIntPtr setByPlugin = std::dynamic_pointer_cast<KnobInt>( encoder->getKnobByName("natronTestSetByPlugin") );
    ASSERT_TRUE(setByPlugin);
    ASSERT_EQ( write->getEffectInstance().get(), setByPlugin->getHolder() ) << "the knobs of the encoder are not the Write node's";

    const int clipPreferences = NatronTestPlugin::counter("VersionWriter.clipPreferences");
    const int underLock = NatronTestPlugin::counter("VersionWriter.clipPreferencesUnderLock");
    NatronTestPlugin::setCounter("VersionWriter.setOnClipChange", 1);
    encoder->onInputChanged(0);
    NatronTestPlugin::setCounter("VersionWriter.setOnClipChange", 0);
    EXPECT_EQ( 2, setByPlugin->getValue() ) << "the encoder did not set its parameter";
    EXPECT_EQ( underLock, NatronTestPlugin::counter("VersionWriter.clipPreferencesUnderLock") )
        << "the clip preferences were refreshed inside the action, under the encoder's lock";
    EXPECT_LT( clipPreferences, NatronTestPlugin::counter("VersionWriter.clipPreferences") )
        << "the clip preferences were not refreshed";
}

// The actions of the plug-in's overlay interact, in which it sets "layer" under its lock (#2479): as in the
// instance-changed actions, the clip preferences are refreshed after the action, never inside it.
TEST(OfxInstanceChangedLock, OverlayActions)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kInstanceChangedLock }) ) {
        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr source = nodes.create(kNatronTestPluginGenerator);
    NodePtr node = nodes.create(kInstanceChangedLock);
    ASSERT_TRUE(source && node);
    ASSERT_TRUE( node->getApp()->getProject()->connectNodes(0, source, node) );
    const EffectInstancePtr effect = node->getEffectInstance();
    const KnobIntPtr layer = std::dynamic_pointer_cast<KnobInt>( node->getKnobByName("layer") );
    ASSERT_TRUE(effect && layer);
    ASSERT_TRUE( effect->hasOverlay() );
    const double time = effect->getCurrentTime();
    const RenderScale scale;
    const QPointF viewportPos(10., 20.);
    const QPointF pos(0., 0.);
    const QString a = QString::fromUtf8("a");

    struct Case
    {
        const char* name;
        std::function<bool()> action;
    };
    const Case cases[] = {
        {
            "pen down", [&]()
            {
                return effect->onOverlayPenDown_public(time, scale, ViewIdx(0), viewportPos, pos, 1., 0., ePenTypeLMB, KeyboardModifiers());
            }
        },
        {
            "pen motion", [&]()
            {
                return effect->onOverlayPenMotion_public(time, scale, ViewIdx(0), viewportPos, pos, 1., 0., KeyboardModifiers());
            }
        },
        {
            "pen up", [&]()
            {
                return effect->onOverlayPenUp_public(time, scale, ViewIdx(0), viewportPos, pos, 0., 0., KeyboardModifiers());
            }
        },
        {
            "key down", [&]()
            {
                return effect->onOverlayKeyDown_public(time, scale, ViewIdx(0), Key_a, KeyboardModifiers(), a);
            }
        },
        {
            "key repeat", [&]()
            {
                return effect->onOverlayKeyRepeat_public(time, scale, ViewIdx(0), Key_a, KeyboardModifiers(), a);
            }
        },
        {
            "key up", [&]()
            {
                return effect->onOverlayKeyUp_public(time, scale, ViewIdx(0), Key_a, KeyboardModifiers(), a);
            }
        },
        {
            "focus gained", [&]()
            {
                return effect->onOverlayFocusGained_public(time, scale, ViewIdx(0));
            }
        },
        {
            "focus lost", [&]()
            {
                return effect->onOverlayFocusLost_public(time, scale, ViewIdx(0));
            }
        },
    };

    for (const Case& c : cases) {
        SCOPED_TRACE(c.name);
        const int actions = NatronTestPlugin::counter("InstanceChangedLock.interactActions");
        const int layerBefore = layer->getValue();
        const int clipPreferences = NatronTestPlugin::counter("InstanceChangedLock.clipPreferences");
        const int underLock = NatronTestPlugin::counter("InstanceChangedLock.clipPreferencesUnderLock");
        ignore_result( c.action() );
        ASSERT_EQ( actions + 1, NatronTestPlugin::counter("InstanceChangedLock.interactActions") ) << "the interact action was not called";
        EXPECT_LT( layerBefore, layer->getValue() ) << "the plug-in did not set its parameter";
        EXPECT_EQ( underLock, NatronTestPlugin::counter("InstanceChangedLock.clipPreferencesUnderLock") )
                << "the clip preferences were refreshed inside the interact action, under the plug-in's lock";
        EXPECT_LT( clipPreferences, NatronTestPlugin::counter("InstanceChangedLock.clipPreferences") )
                << "the clip preferences were not refreshed";
    }
}
