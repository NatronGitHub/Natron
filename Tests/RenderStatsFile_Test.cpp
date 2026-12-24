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

// The render statistics file that a render with statistics writes next to each frame (NatronRenderer -s,
// OutputEffectInstance::reportStats()).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <map>
#include <string>

#include <gtest/gtest.h>

#include <QtCore/QFile>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/EffectInstance.h"
#include "Engine/Node.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/Project.h"
#include "Engine/RenderStats.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

NATRON_NAMESPACE_USING

// Regression test for #2020 (https://github.com/NatronGitHub/Natron/issues/2020): the "Nb cache hit:" line of
// the statistics file printed the number of cache misses. The counts are those of NodeRenderStats: 1 miss,
// 3 hits, 1 of them on an image that had to be downscaled.
TEST(RenderStatsFile, CacheAccessCounts)
{
    // the encoder of the .natrontestversion files, so that the Write node needs no other plug-in
    if ( !NatronTestPlugin::requireTestPlugins({ PLUGINID_OFX_WRITEPFM }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    AppInstancePtr app = appPTR->getTopLevelInstance();
    CreateNodeArgs args( PLUGINID_NATRON_WRITE, app->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, tmpDir.path().toStdString() + "/out.natrontestversion" );
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.add( app->createNode(args) );
    ASSERT_TRUE( bool(node) );
    OutputEffectInstance* output = dynamic_cast<OutputEffectInstance*>( node->getEffectInstance().get() );
    ASSERT_TRUE(output != NULL);

    std::map<NodePtr, NodeRenderStats> stats;
    NodeRenderStats& nodeStats = stats[node];
    nodeStats.addCacheAccessInfo(true /*isCacheMiss*/, false /*hasDownscaled*/);
    nodeStats.addCacheAccessInfo(false, false);
    nodeStats.addCacheAccessInfo(false, false);
    nodeStats.addCacheAccessInfo(false, true);
    output->reportStats(1, ViewIdx(0), 0., stats);

    // the file name of the frame without its extension, then "-stats.txt"
    QFile file( tmpDir.path() + QString::fromUtf8("/out-stats.txt") );
    // a text file: its lines end with "\r\n" on Windows, read as "\n"
    ASSERT_TRUE( file.open(QIODevice::ReadOnly | QIODevice::Text) ) << "no statistics file " << file.fileName().toStdString();
    const std::string contents = QString::fromUtf8( file.readAll() ).toStdString();
    EXPECT_NE( std::string::npos, contents.find("\nNb cache hit: 3\n") ) << contents;
    EXPECT_NE( std::string::npos, contents.find("\nNb cache miss: 1\n") ) << contents;
    EXPECT_NE( std::string::npos, contents.find("\nNb cache hit requiring mipmap downscaling: 1\n") ) << contents;
}

// The statistics file of a Write node whose file is in the project's folder, as a project saves it ([Project]/out.exr,
// #3097), is next to the frame: it was written to a relative "[Project]" folder of the working directory, which doesn't
// exist, and failed.
TEST(RenderStatsFile, FileThroughProjectPath)
{
    if ( !NatronTestPlugin::requireTestPlugins({ PLUGINID_OFX_WRITEPFM }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const NatronTest::ProjectResetScope resetProject; // destroyed before tmpDir
    AppInstancePtr app = appPTR->getTopLevelInstance();
    ProjectPtr project = app->getProject();
    project->resetProject();
    QString savedPath;
    // [Project] = the temporary folder
    ASSERT_TRUE( project->saveProject(tmpDir.path() + QLatin1Char('/'), QString::fromUtf8("stats.ntp"), &savedPath, eProjectFileFormatText) );
    CreateNodeArgs args( PLUGINID_NATRON_WRITE, project );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.setProperty<bool>(kCreateNodeArgsPropAutoConnect, false);
    args.setProperty<bool>(kCreateNodeArgsPropSettingsOpened, false);
    args.addParamDefaultValue<std::string>( kOfxImageEffectFileParamName, std::string("[Project]/out.natrontestversion") );
    NatronTest::NodeScope nodes;
    NodePtr node = nodes.add( app->createNode(args) );
    ASSERT_TRUE( bool(node) );
    OutputEffectInstance* output = dynamic_cast<OutputEffectInstance*>( node->getEffectInstance().get() );
    ASSERT_TRUE(output != NULL);

    std::map<NodePtr, NodeRenderStats> stats;
    stats[node].addCacheAccessInfo(true /*isCacheMiss*/, false /*hasDownscaled*/);
    output->reportStats(1, ViewIdx(0), 0., stats);

    QFile file( tmpDir.path() + QString::fromUtf8("/out-stats.txt") );
    ASSERT_TRUE( file.open(QIODevice::ReadOnly | QIODevice::Text) ) << "no statistics file " << file.fileName().toStdString();
    const std::string contents = QString::fromUtf8( file.readAll() ).toStdString();
    EXPECT_NE( std::string::npos, contents.find("\nNb cache miss: 1\n") ) << contents;
}
