/* ***** BEGIN LICENSE BLOCK *****
 * This file is part of Natron <https://natrongithub.github.io/>,
 * (C) 2018-2023 The Natron developers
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

#include "Global/Macros.h"

#include <exception>
#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/ImagePlaneDesc.h"
#include "Engine/KnobTypes.h"
#include "Engine/Project.h"

NATRON_NAMESPACE_USING

namespace {
bool
hasLayer(const std::list<ImagePlaneDesc>& layers,
         const std::string& planeID)
{
    for (std::list<ImagePlaneDesc>::const_iterator it = layers.begin(); it != layers.end(); ++it) {
        if (it->getPlaneID() == planeID) {
            return true;
        }
    }

    return false;
}

// Gives the "Default Layers" parameter of the project its value back when the test ends, also when an ASSERT
// fails, so that the next tests, which share the project, see the default layers (E.19).
class DefaultLayersRestore
{
public:
    explicit DefaultLayersRestore(const KnobLayersPtr& knob)
        : _knob(knob)
        , _value( knob->getValue() )
    {
    }

    DefaultLayersRestore(const DefaultLayersRestore&) = delete;
    DefaultLayersRestore& operator=(const DefaultLayersRestore&) = delete;

    // a destructor must not throw (C.36): a failure is reported as a test failure
    ~DefaultLayersRestore()
    {
        try {
            _knob->setValue(_value);
        } catch (const std::exception& e) {
            ADD_FAILURE() << "restoring the default layers of the project: " << e.what();
        }
    }

    // the value of the parameter when the guard was created
    const std::string& value() const
    {
        return _value;
    }

private:
    KnobLayersPtr _knob;
    std::string _value;
};
} // namespace

// Project::getProjectDefaultLayers() keeps the layers that it decoded from the "Default Layers" parameter of the
// project (it is called several times per node when the layer menus of the nodes are refreshed). It must still follow
// the parameter: a layer added by Project::addProjectDefaultLayer(), then a value given to the parameter itself.
// https://github.com/NatronGitHub/Natron/pull/2213
TEST(ProjectDefaultLayers, FollowTheParameter)
{
    AppInstancePtr app = appPTR->getTopLevelInstance();

    ASSERT_TRUE( bool(app) );
    ProjectPtr project = app->getProject();
    ASSERT_TRUE( bool(project) );
    KnobLayersPtr knob = std::dynamic_pointer_cast<KnobLayers>( project->getKnobByName("defaultLayers") );
    ASSERT_TRUE( bool(knob) );
    const DefaultLayersRestore restore(knob);
    const std::list<ImagePlaneDesc> before = project->getProjectDefaultLayers();

    EXPECT_FALSE( before.empty() );
    EXPECT_TRUE( hasLayer(before, kNatronColorPlaneID) );
    EXPECT_FALSE( hasLayer(before, "NatronTestLayer") );
    // twice the same value of the parameter: the same layers
    EXPECT_TRUE(project->getProjectDefaultLayers() == before);

    std::vector<std::string> channels;
    channels.push_back("U");
    channels.push_back("V");
    project->addProjectDefaultLayer( ImagePlaneDesc("NatronTestLayer", "NatronTestLayer", "", channels) );
    const std::list<ImagePlaneDesc> added = project->getProjectDefaultLayers();
    EXPECT_EQ( before.size() + 1, added.size() );
    ASSERT_TRUE( hasLayer(added, "NatronTestLayer") );
    EXPECT_EQ( 2, added.back().getNumComponents() );

    // the parameter set directly: one layer
    std::list<std::vector<std::string> > table;
    std::vector<std::string> row(2);
    row[0] = "NatronTestOnlyLayer";
    row[1] = "X Y Z";
    table.push_back(row);
    knob->setTable(table);
    const std::list<ImagePlaneDesc> only = project->getProjectDefaultLayers();
    ASSERT_EQ( 1u, only.size() );
    EXPECT_EQ( "NatronTestOnlyLayer", only.front().getPlaneID() );
    EXPECT_EQ( 3, only.front().getNumComponents() );

    // back to the value of before (the guard also does it if an ASSERT fails)
    knob->setValue( restore.value() );
    EXPECT_TRUE(project->getProjectDefaultLayers() == before);
}
