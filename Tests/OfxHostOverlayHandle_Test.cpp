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

// kOfxParamPropHasHostOverlayHandle (#1932): "If set to 1, then the host is flagging that there is some sort
// of native user overlay interface handle available for the given parameter" (OFX 1.5.1 ofxParam.h). Natron
// has a native point handle for the Double2D parameters of type kOfxParamDoubleTypeXYAbsolute and
// kOfxParamDoubleTypeNormalisedXYAbsolute. The plug-in sets the type after defining the parameter: Natron
// used to compute the property before that, so it was always 0, and a plug-in that asks for the native
// handle only where the host has one (kOfxParamPropUseHostOverlayHandle) never got it.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>

#include <QtCore/QTemporaryDir>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/PyParameter.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

// Tests/OfxTestPlugin/NatronTestPluginHostOverlayHandle.cpp
#define kNatronTestPluginHostOverlayHandle "net.natron.test.HostOverlayHandle"

NATRON_NAMESPACE_USING

namespace {
// whether Natron draws its native handle for the Double2D parameter name of node
bool
hasNativeHandle(const NodePtr& node,
                const std::string& name)
{
    KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName(name) );

    return knob && knob->getHasHostOverlayHandle();
}
}

TEST(OfxHostOverlayHandle, SetForXYAbsoluteTypes)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginHostOverlayHandle) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginHostOverlayHandle);

        return;
    }
    NodePtr node = NatronTestPlugin::createNode(kNatronTestPluginHostOverlayHandle);
    ASSERT_TRUE( bool(node) );

    // what the plug-in read in kOfxImageEffectActionDescribeInContext, after setting the type
    EXPECT_EQ( 1, NatronTestPlugin::counter("HostOverlayHandle.xyAbsolute.has") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("HostOverlayHandle.normalisedXYAbsolute.has") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HostOverlayHandle.xy.has") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HostOverlayHandle.plain.has") );
    // the value follows the type when the plug-in changes it
    EXPECT_EQ( 0, NatronTestPlugin::counter("HostOverlayHandle.changedToXY.has") );

    // the parameter instances have the descriptors' values (overlays such as openfx-supportext's
    // PositionInteract read them there)
    EXPECT_EQ( 1, NatronTestPlugin::counter("HostOverlayHandle.xyAbsolute.instanceHas") );
    EXPECT_EQ( 1, NatronTestPlugin::counter("HostOverlayHandle.normalisedXYAbsolute.instanceHas") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HostOverlayHandle.xy.instanceHas") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HostOverlayHandle.plain.instanceHas") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("HostOverlayHandle.changedToXY.instanceHas") );

    // the plug-in has an overlay interact: Natron draws its native handles where the plug-in asked for them
    // (kOfxParamPropUseHostOverlayHandle, set to the value read)
    EXPECT_TRUE( hasNativeHandle(node, "xyAbsolute") );
    EXPECT_TRUE( hasNativeHandle(node, "normalisedXYAbsolute") );
    EXPECT_FALSE( hasNativeHandle(node, "xy") );
    EXPECT_FALSE( hasNativeHandle(node, "plain") );
    EXPECT_FALSE( hasNativeHandle(node, "changedToXY") );

    node->destroyNode(true /*blockingDestroy*/, false /*autoReconnect*/);
}

// Regression test (#3043): the copy of a param of a deprecated OpenFX Normalised type on a group ("Create alias on
// group", "Pick...") stores normalised values, as the param does, and shows and drags them in pixels
// (KnobDouble::getValueIsNormalized()). Projects didn't store that: the reloaded copy was a plain param, which showed
// and set its normalised values as pixels. The .ntp file (a field of the user knob) and the Python project
// (DoubleParam.setValueIsNormalized()) now keep it, and a copy of a param that is not normalised stays so. The copy
// also has the normalisation of the default values of the param (KnobDouble::getDefaultValuesAreNormalized()), which
// the projects keep (DoubleParam.setDefaultValueIsNormalized()): a reset gives it the default of the param, where it
// normalised the default once more.
TEST(OfxHostOverlayHandle, CopyOfNormalisedParamStaysNormalisedInProjects)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginHostOverlayHandle) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginHostOverlayHandle);

        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    const QString dir = tmpDir.path() + QLatin1Char('/');
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    for (ProjectFileFormatEnum format : { eProjectFileFormatText, eProjectFileFormatPython }) {
        const bool python = (format == eProjectFileFormatPython);
        SCOPED_TRACE(python ? "py" : "ntp");
        project->resetProject();
        std::string groupName;
        {
            NodePtr groupNode = NatronTest::createNode(PLUGINID_NATRON_GROUP, project, NatronTest::GroupInitialNodes::eNone);
            ASSERT_TRUE( bool(groupNode) );
            groupName = groupNode->getScriptName_mt_safe();
            NodeGroupPtr group = std::dynamic_pointer_cast<NodeGroup>( groupNode->getEffectInstance() );
            ASSERT_TRUE( bool(group) );
            NodePtr node = NatronTest::createNode(kNatronTestPluginHostOverlayHandle, group);
            ASSERT_TRUE( bool(node) );
            for (const char * name : { "normalisedXYAbsolute", "xyAbsolute" }) {
                KnobDoublePtr knob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName(name) );
                ASSERT_TRUE( bool(knob) ) << name;
                // (defaults that are not 0, which the normalisation would leave as they are)
                knob->setDefaultValueWithoutApplying(0.5, 0);
                knob->setDefaultValueWithoutApplying(0.125, 1);
                knob->setValue(0.25, ViewSpec::all(), 0);
                knob->setValue(0.75, ViewSpec::all(), 1);
                const std::string copyName = std::string(name) + "Copy";
                KnobDoublePtr copy = std::dynamic_pointer_cast<KnobDouble>(
                                         knob->createDuplicateOnHolder(group.get(), KnobPagePtr(), KnobGroupPtr(), -1, true /*makeAlias*/,
                                                                       copyName, copyName, std::string(), true /*refreshParams*/, true /*isUserKnob*/) );
                ASSERT_TRUE( bool(copy) ) << name;
                for (int i = 0; i < 2; ++i) {
                    EXPECT_EQ( knob->getValueIsNormalized(i), copy->getValueIsNormalized(i) ) << name << " " << i;
                    EXPECT_EQ( knob->getDefaultValueIsNormalized(i), copy->getDefaultValueIsNormalized(i) ) << name << " " << i;
                }
            }
        }
        const QString name = QString::fromUtf8(python ? "NormalisedCopy.py" : "NormalisedCopy.ntp");
        QString savedPath;
        ASSERT_TRUE( project->saveProject(dir, name, &savedPath, format) );
        if (python) {
            const QByteArray script = NatronTest::readFile(dir + name);
            EXPECT_NE( -1, script.indexOf("param.setValueIsNormalized(NatronEngine.Natron.ValueIsNormalizedEnum.eValueIsNormalizedY, 1)") )
                    << script.constData();
            EXPECT_NE( -1, script.indexOf("param.setDefaultValueIsNormalized(NatronEngine.Natron.ValueIsNormalizedEnum.eValueIsNormalizedY, 1)") )
                    << script.constData();
        }

        ASSERT_TRUE( project->loadProject(dir, name) );
        NodePtr groupNode = project->getNodeByName(groupName);
        ASSERT_TRUE( bool(groupNode) );
        KnobDoublePtr copy = std::dynamic_pointer_cast<KnobDouble>( groupNode->getKnobByName("normalisedXYAbsoluteCopy") );
        ASSERT_TRUE( bool(copy) );
        EXPECT_EQ( eValueIsNormalizedX, copy->getValueIsNormalized(0) );
        EXPECT_EQ( eValueIsNormalizedY, copy->getValueIsNormalized(1) );
        EXPECT_EQ( 0.25, copy->getValue(0) );
        EXPECT_EQ( 0.75, copy->getValue(1) );
        EXPECT_EQ( eValueIsNormalizedX, copy->getDefaultValueIsNormalized(0) );
        EXPECT_EQ( eValueIsNormalizedY, copy->getDefaultValueIsNormalized(1) );
        // a reset gives the default of the param, normalised as the values (none of them is converted)
        copy->resetToDefaultValue(0);
        copy->resetToDefaultValue(1);
        EXPECT_EQ( 0.5, copy->getValue(0) );
        EXPECT_EQ( 0.125, copy->getValue(1) );
        // and the copy is at its default (it compared its normalised values with the default in pixels)
        EXPECT_FALSE( copy->hasModifications() );
        KnobDoublePtr plain = std::dynamic_pointer_cast<KnobDouble>( groupNode->getKnobByName("xyAbsoluteCopy") );
        ASSERT_TRUE( bool(plain) );
        EXPECT_EQ( eValueIsNormalizedNone, plain->getValueIsNormalized(0) );
        EXPECT_EQ( eValueIsNormalizedNone, plain->getValueIsNormalized(1) );
        EXPECT_EQ( eValueIsNormalizedNone, plain->getDefaultValueIsNormalized(0) );
        EXPECT_EQ( eValueIsNormalizedNone, plain->getDefaultValueIsNormalized(1) );
        plain->resetToDefaultValue(0);
        plain->resetToDefaultValue(1);
        EXPECT_EQ( 0.5, plain->getValue(0) );
        EXPECT_EQ( 0.125, plain->getValue(1) );
        if (python) {
            // the getters of the Python API give the same
            const std::string param = appPTR->getTopLevelInstance()->getAppIDString() + ".getNode('" + groupName + "').getParam(";
            std::string script = "import NatronEngine\n";
            script += "e = NatronEngine.Natron.ValueIsNormalizedEnum\n";
            script += "n = " + param + "'normalisedXYAbsoluteCopy')\n";
            script += "p = " + param + "'xyAbsoluteCopy')\n";
            script += "got = (n.getValueIsNormalized(1), n.getDefaultValueIsNormalized(1), p.getValueIsNormalized(1), ";
            script += "p.getDefaultValueIsNormalized(1))\n";
            script += "if got != (e.eValueIsNormalizedY, e.eValueIsNormalizedY, e.eValueIsNormalizedNone, e.eValueIsNormalizedNone):\n";
            script += "    raise RuntimeError('the getters give ' + str(got))\n";
            std::string error, output;
            EXPECT_TRUE( NATRON_NAMESPACE::NATRON_PYTHON_NAMESPACE::interpretPythonScript(script, &error, &output) ) << error << output;
        }
    }
}

// DoubleParam.setValueIsNormalized() and setDefaultValueIsNormalized() (#3043) change only a user param, as
// setMaximum(): the OFX conversion of a plug-in's Normalised param relies on its normalisation, which no project saves
// for a plug-in's param.
TEST(OfxHostOverlayHandle, SetValueIsNormalizedOnlyChangesUserParams)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginHostOverlayHandle) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginHostOverlayHandle);

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginHostOverlayHandle);
    ASSERT_TRUE( bool(node) );
    KnobDoublePtr pluginKnob = std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("normalisedXYAbsolute") );
    ASSERT_TRUE( bool(pluginKnob) );
    ASSERT_FALSE( pluginKnob->isUserKnob() );
    // the param at its default is not modified, so that a project doesn't save it (the comparison denormalised the
    // default, but not the normalised values)
    pluginKnob->setDefaultValueWithoutApplying(0.5, 0);
    pluginKnob->setDefaultValueWithoutApplying(0.125, 1);
    pluginKnob->resetToDefaultValue(0);
    pluginKnob->resetToDefaultValue(1);
    EXPECT_EQ( 0.5, pluginKnob->getValue(0) );
    EXPECT_FALSE( pluginKnob->hasModifications() );
    pluginKnob->setValue(0.25, ViewSpec::all(), 0);
    EXPECT_TRUE( pluginKnob->hasModifications(0) );
    {
        ::Natron::Python::Double2DParam param(pluginKnob);
        param.setValueIsNormalized(eValueIsNormalizedNone, 1);
        EXPECT_EQ( eValueIsNormalizedY, pluginKnob->getValueIsNormalized(1) );
        EXPECT_EQ( eValueIsNormalizedY, param.getValueIsNormalized(1) );
        param.setDefaultValueIsNormalized(eValueIsNormalizedNone, 1);
        EXPECT_TRUE( pluginKnob->getDefaultValuesAreNormalized() );
        EXPECT_EQ( eValueIsNormalizedY, param.getDefaultValueIsNormalized(1) );
    }
    KnobDoublePtr userKnob = AppManager::createKnob<KnobDouble>(node->getEffectInstance().get(), std::string("userNormalised"), 2);
    ASSERT_TRUE( bool(userKnob) );
    userKnob->setAsUserKnob(true);
    {
        ::Natron::Python::Double2DParam param(userKnob);
        param.setValueIsNormalized(eValueIsNormalizedY, 1);
        EXPECT_EQ( eValueIsNormalizedNone, userKnob->getValueIsNormalized(0) );
        EXPECT_EQ( eValueIsNormalizedY, userKnob->getValueIsNormalized(1) );
        param.setValueIsNormalized(eValueIsNormalizedX, 2); // a dimension that the param doesn't have
        EXPECT_EQ( eValueIsNormalizedNone, param.getValueIsNormalized(2) );
        param.setDefaultValueIsNormalized(eValueIsNormalizedY, 0);
        EXPECT_EQ( eValueIsNormalizedY, userKnob->getDefaultValueIsNormalized(0) );
        param.setDefaultValueIsNormalized(eValueIsNormalizedNone, 1); // every dimension
        EXPECT_FALSE( userKnob->getDefaultValuesAreNormalized() );
        EXPECT_EQ( eValueIsNormalizedNone, param.getDefaultValueIsNormalized(0) );
    }
}

// The axis of a normalised default (DoubleParam.getDefaultValueIsNormalized()) is the axis of the values when they are
// normalised: Y for a 1D param of the deprecated OpenFX type NormalisedY, where it said X, the axis of the first
// dimension of a default (KnobDouble::getDefaultValueAxis()). A dimension without an axis (3 and 4 of a 4D param) gives
// None, which setDefaultValueIsNormalized() takes as "no change" there, so that a script that copies the states one
// dimension at a time keeps them; None on a dimension with an axis still makes the defaults not normalised.
TEST(OfxHostOverlayHandle, DefaultValueIsNormalizedCopiesOneDimensionAtATime)
{
    if ( !NatronTestPlugin::isAvailable(kNatronTestPluginHostOverlayHandle) ) {
        NatronTestPlugin::reportMissing(kNatronTestPluginHostOverlayHandle);

        return;
    }
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.create(kNatronTestPluginHostOverlayHandle);
    ASSERT_TRUE( bool(node) );
    // as OfxDoubleInstance makes a NormalisedY param
    KnobDoublePtr normalisedY = AppManager::createKnob<KnobDouble>(node->getEffectInstance().get(), std::string("normalisedY"), 1);
    ASSERT_TRUE( bool(normalisedY) );
    normalisedY->setValueIsNormalized(0, eValueIsNormalizedY);
    normalisedY->setDefaultValuesAreNormalized(true);
    EXPECT_EQ( eValueIsNormalizedY, normalisedY->getDefaultValueIsNormalized(0) );
    EXPECT_EQ( eValueIsNormalizedY, ::Natron::Python::DoubleParam(normalisedY).getDefaultValueIsNormalized(0) );

    KnobDoublePtr a = AppManager::createKnob<KnobDouble>(node->getEffectInstance().get(), std::string("normalised4D"), 4);
    KnobDoublePtr b = AppManager::createKnob<KnobDouble>(node->getEffectInstance().get(), std::string("copy4D"), 4);
    ASSERT_TRUE( a && b );
    a->setDefaultValuesAreNormalized(true);
    b->setAsUserKnob(true);
    ::Natron::Python::DoubleParam pa(a), pb(b);
    const ValueIsNormalizedEnum expected[4] = { eValueIsNormalizedX, eValueIsNormalizedY, eValueIsNormalizedNone, eValueIsNormalizedNone };
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ( expected[i], pa.getDefaultValueIsNormalized(i) ) << i;
        pb.setDefaultValueIsNormalized(pa.getDefaultValueIsNormalized(i), i);
    }
    EXPECT_TRUE( b->getDefaultValuesAreNormalized() );
    for (int i = 0; i < 4; ++i) {
        EXPECT_EQ( expected[i], pb.getDefaultValueIsNormalized(i) ) << i;
    }
    // and the copy of a param whose defaults are not normalised
    a->setDefaultValuesAreNormalized(false);
    for (int i = 0; i < 4; ++i) {
        pb.setDefaultValueIsNormalized(pa.getDefaultValueIsNormalized(i), i);
    }
    EXPECT_FALSE( b->getDefaultValuesAreNormalized() );
}
