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

// net.natron.test.Thumbnail (Tests/OfxThumbnailRender_Test.cpp): a plug-in of the General context, with an optional
// Source clip and temporal clip access, that answers its actions otherwise in a thumbnail render (OFX 1.5.1
// kOfxImageEffectPropThumbnailRender "true" in the inArgs, ofxImageEffect.h: "A plugin could react to this property by
// - rendering a badge [...] - turning itself off in kOfxImageEffectActionIsIdentity - disabling temporal inputs in
// kOfxImageEffectActionGetFramesNeeded").
// - kOfxImageEffectActionGetRegionOfDefinition: (0,0)-(32,32) in a thumbnail render, else (0,0)-(64,64), so that a
//   64x64 preview and the ordinary renders of the tests render at scale 1;
// - kOfxImageEffectActionIsIdentity: Source in a thumbnail render at time 1 when Source is connected, else not an
//   identity (the tests preview at time 2 to see the other actions of a thumbnail render with Source connected);
// - kOfxImageEffectActionGetFramesNeeded: Source at the render time in a thumbnail render, else at the render time and
//   the frame before;
// - kOfxImageEffectActionRender: fills the output with 0.25 in a thumbnail render, else 0.5 when Source is connected
//   and 0.75 when it is not.
// It counts the actions that get "true" ("Thumbnail.<action>Thumbnail": regionOfDefinition, regionsOfInterest,
// framesNeeded, isIdentity, beginSequenceRender, render, endSequenceRender), its ordinary FramesNeeded and renders
// ("Thumbnail.framesNeededOrdinary", "Thumbnail.renderOrdinary"), and keeps the right and top edges of the render window
// of its last thumbnail render ("Thumbnail.renderWindowX2", "Thumbnail.renderWindowY2").

#include <cstring>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

#include "NatronTestPluginRegistry.h"

namespace {
OfxHost* gHost = 0;
const OfxPropertySuiteV1* gPropSuite = 0;
const OfxImageEffectSuiteV1* gEffectSuite = 0;

// kOfxImageEffectPropThumbnailRender of inArgs (absent: "false")
bool
isThumbnail(OfxPropertySetHandle inArgs)
{
    const char* value = 0;

    return inArgs && (gPropSuite->propGetString(inArgs, kOfxImageEffectPropThumbnailRender, 0, &value) == kOfxStatOK) &&
           value && (std::strcmp(value, "true") == 0);
}

bool
isSourceConnected(OfxImageEffectHandle effect)
{
    OfxImageClipHandle clip = 0;
    OfxPropertySetHandle props = 0;
    int connected = 0;

    return (gEffectSuite->clipGetHandle(effect, kOfxImageEffectSimpleSourceClipName, &clip, &props) == kOfxStatOK) &&
           (gPropSuite->propGetInt(props, kOfxImageClipPropConnected, 0, &connected) == kOfxStatOK) && connected;
}

OfxStatus
thumbnailMain(const char* action,
              const void* handle,
              OfxPropertySetHandle inArgs,
              OfxPropertySetHandle outArgs)
{
    OfxImageEffectHandle effect = (OfxImageEffectHandle)handle;

    if (std::strcmp(action, kOfxActionLoad) == 0) {
        if (!gHost) {
            return kOfxStatErrMissingHostFeature;
        }
        gPropSuite = (const OfxPropertySuiteV1*)gHost->fetchSuite(gHost->host, kOfxPropertySuite, 1);
        gEffectSuite = (const OfxImageEffectSuiteV1*)gHost->fetchSuite(gHost->host, kOfxImageEffectSuite, 1);

        return (gPropSuite && gEffectSuite) ? kOfxStatOK : kOfxStatErrMissingHostFeature;
    }
    if (std::strcmp(action, kOfxActionDescribe) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->getPropertySet(effect, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxPropLabel, 0, "Thumbnail");
        gPropSuite->propSetString(props, kOfxImageEffectPluginPropGrouping, 0, "Other/Test");
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedContexts, 0, kOfxImageEffectContextGeneral);
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedPixelDepths, 0, kOfxBitDepthFloat);
        gPropSuite->propSetString(props, kOfxImageEffectPluginRenderThreadSafety, 0, kOfxImageEffectRenderFullySafe);
        gPropSuite->propSetInt(props, kOfxImageEffectPropTemporalClipAccess, 0, 1);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionDescribeInContext) == 0) {
        OfxPropertySetHandle props;
        OfxStatus stat = gEffectSuite->clipDefine(effect, kOfxImageEffectSimpleSourceClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);
        gPropSuite->propSetInt(props, kOfxImageClipPropOptional, 0, 1);
        gPropSuite->propSetInt(props, kOfxImageEffectPropTemporalClipAccess, 0, 1);
        stat = gEffectSuite->clipDefine(effect, kOfxImageEffectOutputClipName, &props);
        if (stat != kOfxStatOK) {
            return stat;
        }
        gPropSuite->propSetString(props, kOfxImageEffectPropSupportedComponents, 0, kOfxImageComponentRGBA);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionOfDefinition) == 0) {
        const bool thumbnail = isThumbnail(inArgs);
        if (thumbnail) {
            natronTestIncrementCounter("Thumbnail.regionOfDefinitionThumbnail");
        }
        const double size = thumbnail ? 32. : 64.;
        const double rod[4] = { 0., 0., size, size };

        return gPropSuite->propSetDoubleN(outArgs, kOfxImageEffectPropRegionOfDefinition, 4, rod);
    }
    if (std::strcmp(action, kOfxImageEffectActionGetRegionsOfInterest) == 0) {
        if ( isThumbnail(inArgs) ) {
            natronTestIncrementCounter("Thumbnail.regionsOfInterestThumbnail");
        }

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxImageEffectActionGetFramesNeeded) == 0) {
        OfxTime time = 0.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        const bool thumbnail = isThumbnail(inArgs);
        natronTestIncrementCounter(thumbnail ? "Thumbnail.framesNeededThumbnail" : "Thumbnail.framesNeededOrdinary");
        const double range[2] = { thumbnail ? time : time - 1., time };

        return gPropSuite->propSetDoubleN(outArgs, "OfxImageClipPropFrameRange_" kOfxImageEffectSimpleSourceClipName, 2,
                                          range);
    }
    if (std::strcmp(action, kOfxImageEffectActionIsIdentity) == 0) {
        if ( !isThumbnail(inArgs) ) {
            return kOfxStatReplyDefault;
        }
        natronTestIncrementCounter("Thumbnail.isIdentityThumbnail");
        OfxTime time = 0.;
        gPropSuite->propGetDouble(inArgs, kOfxPropTime, 0, &time);
        if ( (time != 1.) || !isSourceConnected(effect) ) {
            return kOfxStatReplyDefault;
        }
        gPropSuite->propSetString(outArgs, kOfxPropName, 0, kOfxImageEffectSimpleSourceClipName);

        return kOfxStatOK;
    }
    if (std::strcmp(action, kOfxImageEffectActionBeginSequenceRender) == 0) {
        if ( isThumbnail(inArgs) ) {
            natronTestIncrementCounter("Thumbnail.beginSequenceRenderThumbnail");
        }

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxImageEffectActionEndSequenceRender) == 0) {
        if ( isThumbnail(inArgs) ) {
            natronTestIncrementCounter("Thumbnail.endSequenceRenderThumbnail");
        }

        return kOfxStatReplyDefault;
    }
    if (std::strcmp(action, kOfxImageEffectActionRender) == 0) {
        float value;
        if ( isThumbnail(inArgs) ) {
            natronTestIncrementCounter("Thumbnail.renderThumbnail");
            int window[4] = { 0, 0, 0, 0 };
            gPropSuite->propGetIntN(inArgs, kOfxImageEffectPropRenderWindow, 4, window);
            natronTestSetCounter("Thumbnail.renderWindowX2", window[2]);
            natronTestSetCounter("Thumbnail.renderWindowY2", window[3]);
            value = 0.25f;
        } else {
            natronTestIncrementCounter("Thumbnail.renderOrdinary");
            value = isSourceConnected(effect) ? 0.5f : 0.75f;
        }

        return natronTestFillOutput(gPropSuite, gEffectSuite, effect, inArgs, value);
    }

    return kOfxStatReplyDefault;
}

void
setHost(OfxHost* host)
{
    gHost = host;
}

OfxPlugin gPlugin = { kOfxImageEffectPluginApi, 1, "net.natron.test.Thumbnail", 1, 0, setHost, thumbnailMain };
NatronTestPluginRegistrar gRegistrar(&gPlugin);
} // anonymous namespace
