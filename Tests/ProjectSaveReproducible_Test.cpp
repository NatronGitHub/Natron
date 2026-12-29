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

// Regression test for #3111: while SOURCE_DATE_EPOCH is set, the same project saved twice, in two sessions, gives the
// same .ntp file (Project::getSourceDateEpoch()).

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <string>
#include <vector>

#include <QtCore/QByteArray>
#include <QtCore/QDateTime>
#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>
#include <QtCore/QTimeZone>

#include <gtest/gtest.h>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/Bezier.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/NodeGroup.h"
#include "Engine/Project.h"
#include "Engine/RotoContext.h"

#include "TestUtils.h"

NATRON_NAMESPACE_USING

namespace {
// 2026-01-01T00:00:00Z
const qint64 kSourceDateEpoch = 1767225600;

// Sets SOURCE_DATE_EPOCH (to value, or unsets it if null) until the scope ends
class SourceDateEpochScope
{
    const QByteArray _old;
    const bool _wasSet;

public:
    explicit SourceDateEpochScope(const char* value)
        : _old( qgetenv("SOURCE_DATE_EPOCH") )
        , _wasSet( qEnvironmentVariableIsSet("SOURCE_DATE_EPOCH") )
    {
        if (value) {
            qputenv("SOURCE_DATE_EPOCH", value);
        } else {
            qunsetenv("SOURCE_DATE_EPOCH");
        }
    }

    SourceDateEpochScope(const SourceDateEpochScope&) = delete;
    SourceDateEpochScope& operator=(const SourceDateEpochScope&) = delete;

    ~SourceDateEpochScope()
    {
        if (_wasSet) {
            qputenv("SOURCE_DATE_EPOCH", _old);
        } else {
            qunsetenv("SOURCE_DATE_EPOCH");
        }
    }
};

const char* const kPyPlugID = "net.natron.test.ReproduciblePyPlug";
const char* const kPyPlugModule = "NatronTestReproduciblePyPlug";

// Makes a new project, as a script would in a new session, whose random cache ID tag is sessionTag: parameters with
// values, an expression and a link, a Roto shape, a Group with a node and a PyPlug. Check HasFatalFailure() after it.
void
makeProject(quint32 sessionTag)
{
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    project->resetProject();
    // a new process gives its first project the time of SOURCE_DATE_EPOCH (ProjectPrivate::newCreationTime(), which
    // only the NatronRenderer runs of the same script check); this one gave a time to every project of the tests
    // before
    project->setProjectCreationTime(kSourceDateEpoch * 1000, sessionTag);

    const NodePtr leader = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
    const NodePtr follower = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
    ASSERT_TRUE(leader && follower);
    leader->setScriptName("Leader");
    follower->setScriptName("Follower");
    const KnobDoublePtr translate = std::dynamic_pointer_cast<KnobDouble>( leader->getKnobByName("translate") );
    const KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( leader->getKnobByName("rotate") );
    const KnobIPtr followerRotate = follower->getKnobByName("rotate");
    ASSERT_TRUE(translate && rotate && followerRotate);
    translate->setValue(12.5, ViewSpec::all(), 1);
    rotate->setValue(30.);
    translate->setExpression(0, "frame * 2", false, true);
    ASSERT_TRUE( followerRotate->slaveTo(0, rotate, 0) );
    ASSERT_TRUE( follower->connectInput(leader, 0) );

    const NodePtr roto = NatronTest::createNode(PLUGINID_NATRON_ROTO);
    ASSERT_TRUE(roto);
    roto->setScriptName("Roto");
    const RotoContextPtr context = roto->getRotoContext();
    ASSERT_TRUE(context);
    const BezierPtr shape = context->makeBezier(10., 10., "Bezier", 0., false);
    ASSERT_TRUE(shape);
    shape->addControlPoint(50., 10., 0.);
    shape->addControlPoint(50., 50., 0.);
    shape->setCurveFinished(true);

    const NodePtr group = NatronTest::createNode(PLUGINID_NATRON_GROUP);
    ASSERT_TRUE(group);
    group->setScriptName("Group");
    NodeGroup* isGroup = group->isEffectGroup();
    ASSERT_TRUE(isGroup);
    const NodePtr inGroup = NatronTest::createNode( PLUGINID_OFX_TRANSFORM, std::dynamic_pointer_cast<NodeCollection>( group->getEffectInstance() ) );
    ASSERT_TRUE(inGroup);
    const KnobDoublePtr scale = std::dynamic_pointer_cast<KnobDouble>( inGroup->getKnobByName("scale") );
    ASSERT_TRUE(scale);
    scale->setValue(2.);

    const NodePtr pyPlug = NatronTest::createNode(kPyPlugID);
    ASSERT_TRUE(pyPlug);
    pyPlug->setScriptName("PyPlug");
}

// The bytes of the file that a save of the project of the top-level app as dir/fileName in format writes; empty on a
// failure
QByteArray
savedBytes(const QString& dir,
           const QString& fileName,
           ProjectFileFormatEnum format)
{
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    QString savedPath;
    if ( !project->saveProject(dir, fileName, &savedPath, format) ) {
        return QByteArray();
    }
    QFile file(dir + fileName);
    if ( !file.open(QIODevice::ReadOnly) ) {
        return QByteArray();
    }

    return file.readAll();
}
} // anonymous namespace

// The same project, made twice, saved twice in the same file, in the binary, text and Python formats: the same bytes,
// the date of the save that of SOURCE_DATE_EPOCH. Its loaded copy, saved again, too, also after a change and its undo.
// The knobs ages of the nodes and the cache ID tag of the project, drawn at random in each session (#1124, #2173), and
// the date of the save made two files of the same project differ (#3111).
TEST(ProjectSaveReproducible, SameProjectGivesSameFile)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM, PLUGINID_OFX_ROTO, PLUGINID_OFX_MERGE }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const std::string pyPlugScript = std::string("from NatronEngine import *\n"
                                                 "def getPluginID():\n"
                                                 "    return '") + kPyPlugID + "'\n"
                                                 "def getLabel():\n"
                                                 "    return 'ReproduciblePyPlug'\n"
                                                 "def getVersion():\n"
                                                 "    return 1\n"
                                                 "def createInstance(app, group):\n"
                                                 "    dot = app.createNode('" + PLUGINID_NATRON_DOT + "', -1, group)\n"
                                                 "    dot.setScriptName('Dot1')\n";
    ASSERT_TRUE( NatronTest::writeFile( dir + QString::fromUtf8(kPyPlugModule) + QString::fromUtf8(".py"), QByteArray( pyPlugScript.c_str() ) ) );
    NatronTest::ScopedPyPlugTestEnv env( tmpDir.path() );
    ASSERT_TRUE( env.isValid() );
    env.setLoadFromPyFile(true);
    ASSERT_TRUE( env.registerPyPlug(kPyPlugID, kPyPlugModule) );
    const NatronTest::ProjectResetScope resetProject; // before the PyPlug's environment is restored
    const SourceDateEpochScope sourceDateEpoch("1767225600");
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();

    const struct
    {
        ProjectFileFormatEnum format;
        const char* fileName;
    } formats[] = {
        { eProjectFileFormatBinary, "Reproducible.ntp" },
        { eProjectFileFormatText, "ReproducibleText.ntp" },
        { eProjectFileFormatPython, "Reproducible.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.fileName);
        const QString fileName = QString::fromUtf8(f.fileName);
        makeProject(0x1234);
        ASSERT_FALSE( HasFatalFailure() );
        const QByteArray first = savedBytes(dir, fileName, f.format);
        ASSERT_FALSE( first.isEmpty() );
        const KnobIPtr saveDate = project->getKnobByName(kProjectParamLastSaveDate);
        KnobStringBase* saveDateString = dynamic_cast<KnobStringBase*>( saveDate.get() );
        ASSERT_TRUE(saveDateString);
        EXPECT_EQ( QDateTime::fromSecsSinceEpoch( kSourceDateEpoch, QTimeZone::utc() ).toString().toStdString(), saveDateString->getValue(0) );

        makeProject(0x5678);
        ASSERT_FALSE( HasFatalFailure() );
        const QByteArray second = savedBytes(dir, fileName, f.format);
        EXPECT_TRUE( first == second ) << "two saves of the same project differ";

        // the loaded project, saved again: the ages that it loaded
        project->resetProject();
        ASSERT_TRUE( project->loadProject(dir, fileName) );
        const QByteArray loaded = savedBytes(dir, fileName, f.format);
        EXPECT_TRUE( first == loaded ) << "the loaded project, saved again, differs";

        // a change and its undo after the load: the node gets a new age, unique to this session (#1124), which the
        // save replaces by the one made from what it saves of the node
        const NodePtr leader = project->getNodeByName("Leader");
        ASSERT_TRUE(leader);
        const KnobDoublePtr rotate = std::dynamic_pointer_cast<KnobDouble>( leader->getKnobByName("rotate") );
        ASSERT_TRUE(rotate);
        rotate->setValue(31.);
        rotate->setValue(30.);
        const QByteArray edited = savedBytes(dir, fileName, f.format);
        EXPECT_TRUE( first == edited ) << "the loaded project, changed back and saved again, differs";
    }
}

// Two projects that differ only in their format, saved under the same SOURCE_DATE_EPOCH (as a generator does with the
// time of its last commit), each with a Transform of the same name and values: the files, .ntp and .py, give them
// different cache ID tags, cache IDs and node hashes, so that the disk cache never gives one project the images of the
// other (#1124, #2173). A tag of 0 for every project made them share both.
TEST(ProjectSaveReproducible, DifferentProjectsGetDifferentCacheKeys)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_TRANSFORM }, "openfx-misc") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString dir = tmpDir.path() + QLatin1Char('/');
    const NatronTest::ProjectResetScope resetProject;
    const SourceDateEpochScope sourceDateEpoch("1767225600");
    const ProjectPtr project = appPTR->getTopLevelInstance()->getProject();
    const KnobIPtr outputFormat = project->getKnobByName("outputFormat");
    ASSERT_TRUE(outputFormat);
    KnobChoice* format = dynamic_cast<KnobChoice*>( outputFormat.get() );
    ASSERT_TRUE(format);
    ASSERT_LT( 1, format->getNumEntries() );

    struct Saved
    {
        quint32 tag;
        std::string cacheID;
        U64 hash;
    };
    const struct
    {
        ProjectFileFormatEnum format;
        const char* fileName;
    } formats[] = {
        { eProjectFileFormatBinary, "project%1.ntp" },
        { eProjectFileFormatPython, "project%1.py" },
    };
    for (const auto& f : formats) {
        SCOPED_TRACE(f.fileName);
        std::vector<Saved> saved;
        for (int i = 0; i < 2; ++i) {
            const QString name = QString::fromUtf8(f.fileName).arg(i);
            project->resetProject();
            // the same session: the same creation time and random tag
            project->setProjectCreationTime(kSourceDateEpoch * 1000, 0x1234);
            format->setValue(i);
            const NodePtr transform = NatronTest::createNode(PLUGINID_OFX_TRANSFORM);
            ASSERT_TRUE(transform);
            transform->setScriptName("Transform");
            ASSERT_TRUE( project->saveProject(dir, name, 0, f.format) );
            project->resetProject();
            ASSERT_TRUE( project->loadProject(dir, name) );
            const NodePtr loaded = project->getNodeByName("Transform");
            ASSERT_TRUE(loaded);
            saved.push_back( Saved{ project->getCacheIDTag(), loaded->getCacheID(), loaded->getHashValue() } );
        }
        EXPECT_NE( saved[0].tag, saved[1].tag );
        EXPECT_NE( saved[0].cacheID, saved[1].cacheID );
        EXPECT_NE( saved[0].hash, saved[1].hash );
    }
}

// SOURCE_DATE_EPOCH: a number of seconds since 1970-01-01 00:00:00 UTC, which QDateTime can hold; anything else is
// ignored (with a warning, once per process)
TEST(ProjectSaveReproducible, SourceDateEpochValues)
{
    const struct
    {
        const char* value; // null: not set
        bool valid;
        qint64 secs;
    } cases[] = {
        { 0, false, 0 },
        { "", false, 0 },
        { "1767225600", true, 1767225600 },
        { " 1767225600\n", true, 1767225600 },
        { "0", true, 0 },
        { "253402300799", true, Q_INT64_C(253402300799) },
        { "253402300800", false, 0 },
        { "-1", false, 0 },
        { "1.5", false, 0 },
        { "abc", false, 0 },
    };
    for (const auto& c : cases) {
        SCOPED_TRACE( c.value ? c.value : "(not set)" );
        const SourceDateEpochScope sourceDateEpoch(c.value);
        qint64 secs = -42;
        EXPECT_EQ( c.valid, Project::getSourceDateEpoch(&secs) );
        if (c.valid) {
            EXPECT_EQ(c.secs, secs);
        } else {
            EXPECT_EQ(-42, secs);
        }
    }
}
