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

// Regression test: the project format of an old project (functional). The format menu holds the built-in formats,
// then the formats of the project; Natron 2.2 added 4 built-in formats among the 16 of before, and moved HD.
// - Tests/data/ProjectFormat-1.0.ntp, in the format of Natron 1.0, chooses its first own format, 960x540, saved as
//   the index 16 and its label "  960 x 540  1", which the load matches (KnobChoice::choiceMatch());
// - Tests/data/ProjectFormat-0.9.ntp, the same without the label (as Natron 0.9 saved the choices), loaded as the
//   17th format of today, square_256, before the index was mapped through the formats of then;
// - Tests/data/ProjectFormat-0.9-HD.ntp, without the label, chooses HD, the built-in format 3 of then (NTSC_16:9
//   today), which the load finds by its name.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <gtest/gtest.h>

#include <string>

#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Format.h"
#include "Engine/Project.h"

NATRON_NAMESPACE_USING

namespace {
// the project format of the project file name of Tests/data, loaded from a copy
Format
loadedFormat(const char* name)
{
    Format f;
    QTemporaryDir tmpDir;
    if ( !tmpDir.isValid() ) {
        ADD_FAILURE() << "no temporary directory";

        return f;
    }
    const QString dir = tmpDir.path() + QLatin1Char('/');

    EXPECT_TRUE( QFile::copy( QString::fromUtf8(NATRON_TESTS_DATA_DIR "/") + QString::fromUtf8(name), dir + QString::fromUtf8(name) ) );
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    EXPECT_TRUE( project->loadProject( dir, QString::fromUtf8(name) ) );
    project->getProjectDefaultFormat(&f);
    // leave the shared app with an untitled empty project, as the other tests find it
    project->resetProject();

    return f;
}
} // anonymous namespace

TEST(ProjectFormatLoad, Natron10LabelGivesTheFormat)
{
    const Format f = loadedFormat("ProjectFormat-1.0.ntp");

    EXPECT_EQ(960, f.width());
    EXPECT_EQ(540, f.height());
    EXPECT_EQ(1., f.getPixelAspectRatio());
}

TEST(ProjectFormatLoad, Natron09IndexIsInTheFormatsOfThen)
{
    const Format f = loadedFormat("ProjectFormat-0.9.ntp");

    EXPECT_EQ(960, f.width());
    EXPECT_EQ(540, f.height());
    EXPECT_EQ(1., f.getPixelAspectRatio());
}

TEST(ProjectFormatLoad, Natron09BuiltinIndexIsFoundByName)
{
    const Format f = loadedFormat("ProjectFormat-0.9-HD.ntp");

    EXPECT_EQ(1920, f.width());
    EXPECT_EQ(1080, f.height());
    EXPECT_EQ(1., f.getPixelAspectRatio());
}

// The viewer names the format of an image by its rectangle (Project::getFormatNameFromRect()): a project format whose
// bottom is not at its left (here x1 = 0, y1 = 10) was never found, its y1 compared with the x1 of the rectangle.
TEST(ProjectFormatLoad, FormatNameFromARectangleWhoseOriginIsNotOnTheDiagonal)
{
    ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->setOrAddProjectFormat( Format(0, 10, 642, 491, "offsetFormat", 1.) );
    std::string name;
    EXPECT_TRUE( project->getFormatNameFromRect(RectI(0, 10, 642, 491), 1., &name) );
    EXPECT_EQ("offsetFormat", name);
    EXPECT_FALSE( project->getFormatNameFromRect(RectI(10, 0, 652, 481), 1., &name) ) << "the same size elsewhere";
    // leave the shared app with an untitled empty project, as the other tests find it
    project->resetProject();
}
