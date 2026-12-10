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

#ifndef NATRON_TESTS_OFXTESTPLUGIN_NATRONTESTPLUGINREGISTRY_H
#define NATRON_TESTS_OFXTESTPLUGIN_NATRONTESTPLUGINREGISTRY_H

// The test plug-in bundle (NatronTestPlugin.cpp) can hold plug-ins defined in other source files of
// the bundle, so that each group of tests keeps its plug-ins in its own file. Such a file defines its
// OfxPlugin structures and registers them with a static NatronTestPluginRegistrar; the bundle lists
// them after its own plug-ins. They count events with natronTestIncrementCounter(), which the tests
// read with NatronTestPlugin::counter() (Tests/OfxTestPlugin.h).

#include <string>
#include <vector>

#include <ofxCore.h>
#include <ofxImageEffect.h>
#include <ofxProperty.h>

// the plug-ins registered by the other source files of the bundle
std::vector<OfxPlugin*>& natronTestExtraPlugins();

struct NatronTestPluginRegistrar
{
    explicit NatronTestPluginRegistrar(OfxPlugin* plugin)
    {
        natronTestExtraPlugins().push_back(plugin);
    }
};

// add delta to the named counter of the bundle (thread-safe)
void natronTestIncrementCounter(const std::string& name, int delta = 1);

// the value of the named counter of the bundle, 0 if it was never set (thread-safe)
int natronTestGetCounter(const std::string& name);

// set the named counter of the bundle to value (thread-safe)
void natronTestSetCounter(const std::string& name, int value);

// set the named counter of the bundle to value and return its previous value, in one step (thread-safe):
// e.g. natronTestExchangeCounter(name, 0) != 0 is true for only one of the threads that test-and-clear it
int natronTestExchangeCounter(const std::string& name, int value);

// fill the render window of the output image with value, in the CPU render action whose arguments are inArgs,
// with the suites of the calling plug-in: RGBA, RGB or Alpha, float, short or byte (value in [0, 1] for the
// integer depths), kOfxStatErrUnsupported for other components or depths. Every render action of the bundle writes
// its output, if only through this: a plug-in whose render action leaves its output unwritten makes the host read
// uninitialised memory (#2571; the NaN check, the previews, a downstream node), which the valgrind run of the
// Linux packages reports as an error.
OfxStatus natronTestFillOutput(const OfxPropertySuiteV1* propSuite, const OfxImageEffectSuiteV1* effectSuite,
                               OfxImageEffectHandle effect, OfxPropertySetHandle inArgs, float value);

// the same, with value in red, green and blue and alpha in alpha (Alpha images: alpha)
OfxStatus natronTestFillOutput(const OfxPropertySuiteV1* propSuite, const OfxImageEffectSuiteV1* effectSuite,
                               OfxImageEffectHandle effect, OfxPropertySetHandle inArgs, float value, float alpha);

#endif // NATRON_TESTS_OFXTESTPLUGIN_NATRONTESTPLUGINREGISTRY_H
