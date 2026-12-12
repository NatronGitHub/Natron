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

// createKnobCopy() copies every knob that holds a value: the undo of Restore Defaults (RestoreDefaultsCommand) keeps
// such a copy of each knob that it resets, and the Project Settings panel's Restore Defaults aborted on the assertion
// of MultipleKnobEditsUndoCommand::createCopyForKnob() in a Debug build, and its undo didn't give the Default Layers
// back in a Release build, because the copy of the project's Default Layers (a KnobLayers) was NULL (#2787).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/KnobTypes.h"
#include "Engine/Project.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

// the knobs that Restore Defaults resets (all but the buttons, pages, groups and separators) each have a copy
TEST(KnobCopy, ProjectKnobsWithValuesAreCopied)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const std::vector<KnobIPtr>& knobs = project->getKnobs();

    ASSERT_FALSE( knobs.empty() );
    for (std::vector<KnobIPtr>::const_iterator it = knobs.begin(); it != knobs.end(); ++it) {
        const KnobIPtr& knob = *it;
        const bool isButton = dynamic_cast<KnobButton*>( knob.get() ) != 0;
        const bool isPage = dynamic_cast<KnobPage*>( knob.get() ) != 0;
        const bool isGroup = dynamic_cast<KnobGroup*>( knob.get() ) != 0;
        const bool isSeparator = dynamic_cast<KnobSeparator*>( knob.get() ) != 0;
        if (isButton || isPage || isGroup || isSeparator) {
            EXPECT_FALSE( createKnobCopy(knob) ) << knob->getName();
            continue;
        }
        const KnobIPtr copy = createKnobCopy(knob);
        ASSERT_TRUE(copy) << knob->getName() << " (" << knob->typeName() << ")";
        EXPECT_EQ( knob->typeName(), copy->typeName() ) << knob->getName();
        EXPECT_EQ( knob->getDimension(), copy->getDimension() ) << knob->getName();
    }
}

// Restore Defaults (RestoreDefaultsCommand::redo() resets with KnobHolder::resetKnobsToDefaultValues()) of an edited
// Default Layers, then its undo (cloneAndUpdateGui() of the copy), give back the edited layers
TEST(KnobCopy, DefaultLayersComeBack)
{
    // the project, Default Layers included, is reset when the test ends, also when an ASSERT fails
    const NatronTest::ProjectResetScope resetProject;
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    KnobLayersPtr layers = std::dynamic_pointer_cast<KnobLayers>( project->getKnobByName("defaultLayers") );

    ASSERT_TRUE(layers);
    const std::string original = layers->getValue();
    std::vector<std::string> row;
    row.push_back("KnobCopyTest");
    row.push_back("R");
    layers->appendRow(row);
    const std::string edited = layers->getValue();
    ASSERT_NE(original, edited);

    const KnobIPtr copy = createKnobCopy(layers);
    ASSERT_TRUE(copy);
    project->resetKnobsToDefaultValues(std::list<KnobIPtr>(1, layers), -1, 0.);
    EXPECT_EQ( layers->getDefaultValue(0), layers->getValue() );
    layers->cloneAndUpdateGui( copy.get() );
    EXPECT_EQ( edited, layers->getValue() );
}
