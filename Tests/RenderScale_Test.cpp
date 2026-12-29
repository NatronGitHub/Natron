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

// Renders to disk at a render scale (#2413, https://github.com/NatronGitHub/Natron/issues/2413): App.render() and
// NatronRenderer --render-scale render the frames at the scale of the viewer's proxy mode and write images of that size
// (AppInstance::RenderWork::mipMapLevel). The test writers of Tests/OfxTestPlugin/NatronTestPluginScaledWriter.cpp
// write the image they get to a PGM file, and record its size and render scale: net.natron.test.ScaledWriter renders at
// any scale, net.natron.test.FullSizeWriter only at scale 1, as openfx-io's writers did before they supported it. At a
// scale other than 1, a writer writes to its Proxy File ("proxy"), never to its File, as openfx-io's writers do since
// they render at a render scale; Natron refuses such a render for a writer that has no Proxy File or no Proxy Scale
// ("proxyScale"), whatever the writer does. Tests/gui/run_renderer_scale_test.py checks the same through Python and the
// command line.

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <mutex>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <QtCore/QFile>
#include <QtCore/QTemporaryDir>

#include "Engine/AppInstance.h"
#include "Engine/AppManager.h"
#include "Engine/CreateNodeArgs.h"
#include "Engine/Format.h"
#include "Engine/KnobFile.h"
#include "Engine/KnobTypes.h"
#include "Engine/Node.h"
#include "Engine/OutputEffectInstance.h"
#include "Engine/OutputSchedulerThread.h"
#include "Engine/Project.h"
#include "Engine/RenderScale.h"
#include "Engine/WriteNode.h"

#include "OfxTestPlugin.h"
#include "TestUtils.h"

#define kScaledWriterPluginID "net.natron.test.ScaledWriter"
#define kFullSizeWriterPluginID "net.natron.test.FullSizeWriter"
#define kScaledMovieWriterPluginID "net.natron.test.ScaledMovieWriter"
#define kFullSizeMovieWriterPluginID "net.natron.test.FullSizeMovieWriter"
#define kNoProxyWriterPluginID "net.natron.test.NoProxyWriter"
#define kNoProxyScaleWriterPluginID "net.natron.test.NoProxyScaleWriter"

NATRON_NAMESPACE_USING

namespace {
// the project format of the tests: odd sizes at the smaller scales (25x15 at 1/4), rounded up at 1/8 (13x8)
const int kWidth = 100;
const int kHeight = 60;

// The size in the header of the PGM file path, (-1, -1) if it has none
std::pair<int, int>
pgmSize(const QString& path)
{
    QFile file(path);

    if ( !file.open(QIODevice::ReadOnly) ) {
        return std::make_pair(-1, -1);
    }
    const QList<QByteArray> header = file.read(64).split('\n');
    if ( (header.size() < 2) || (header[0] != "P5") ) {
        return std::make_pair(-1, -1);
    }
    const QList<QByteArray> size = header[1].split(' ');
    if (size.size() != 2) {
        return std::make_pair(-1, -1);
    }

    return std::make_pair( size[0].toInt(), size[1].toInt() );
}

// The Proxy File of the writer node, or null if it has none
KnobOutputFilePtr
proxyKnob(const NodePtr& node)
{
    return node ? std::dynamic_pointer_cast<KnobOutputFile>( node->getKnobByName(kOfxImageEffectProxyParamName) ) : KnobOutputFilePtr();
}

// The Proxy Scale of the writer node (the render scale its Proxy File is for), or null if it has none
KnobDoublePtr
proxyScaleKnob(const NodePtr& node)
{
    return node ? std::dynamic_pointer_cast<KnobDouble>( node->getKnobByName("proxyScale") ) : KnobDoublePtr();
}

// The file that a render of path at a scale other than 1 writes to: "<dir>/proxy-<name>"
QString
proxyPathOf(const QString& path)
{
    const int slash = path.lastIndexOf( QChar::fromLatin1('/') );

    return path.left(slash + 1) + QString::fromUtf8("proxy-") + path.mid(slash + 1);
}

// A Generator connected to a writer of pluginID that writes to path, and at a scale other than 1 to proxyPathOf(path)
// if it has a Proxy File (render() sets its Proxy Scale to the scale of each render), in a project of kWidth x kHeight,
// through a writer of upstreamID that writes to upstreamPath if upstreamID is set; the project format is restored at
// the end, for the tests that follow
class ScaledRender
{
public:
    ScaledRender(const char* pluginID,
                 const QString& path,
                 const char* upstreamID = nullptr,
                 const QString& upstreamPath = QString())
        : _path(path)
        , _project( appPTR->getTopLevelInstance()->getProject() )
        , _autoSet( _project->isAutoSetProjectFormatEnabled() )
    {
        _project->getProjectDefaultFormat(&_format);
        // setOrAddProjectFormat() changes the format only if it may be auto-set, and disables the auto-set
        _project->setAutoSetProjectFormatEnabled(true);
        _project->setOrAddProjectFormat( Format(0, 0, kWidth, kHeight, "", 1.) );
        _generator = _nodes.create(kNatronTestPluginGenerator);
        _writer = _nodes.create(pluginID);
        if (_generator && _writer) {
            NodePtr input = _generator;
            if (upstreamID) {
                input = _nodes.create(upstreamID);
                if (input) {
                    input->connectInput(_generator, 0);
                    input->setOutputFilesForWriter( upstreamPath.toStdString() );
                } else {
                    _writer.reset();
                }
            }
            if (input) {
                _writer->connectInput(input, 0);
                _writer->setOutputFilesForWriter( path.toStdString() );
                if ( KnobOutputFilePtr proxy = proxyKnob(_writer) ) {
                    proxy->setValue( proxyPathOf(path).toStdString() );
                }
            }
        }
    }

    ScaledRender(const ScaledRender&) = delete;
    ScaledRender& operator=(const ScaledRender&) = delete;

    ~ScaledRender()
    {
        _project->setAutoSetProjectFormatEnabled(true);
        _project->setOrAddProjectFormat(_format);
        _project->setAutoSetProjectFormatEnabled(_autoSet);
    }

    bool isValid() const
    {
        return _generator && _writer && output();
    }

    const NodePtr& writer() const
    {
        return _writer;
    }

    OutputEffectInstance* output() const
    {
        return _writer ? dynamic_cast<OutputEffectInstance*>( _writer->getEffectInstance().get() ) : 0;
    }

    // renders frame 1 at the render scale mipMapLevel, as App.render() does (the render blocks in background mode),
    // with the Proxy Scale of the writer set to that scale if setProxyScale; returns the messages of its failures
    // (RenderEngine::renderFailed())
    std::vector<std::string> render(unsigned int mipMapLevel,
                                    bool setProxyScale = true)
    {
        if ( KnobDoublePtr proxyScale = proxyScaleKnob(_writer) ) {
            if (setProxyScale && mipMapLevel != 0) {
                proxyScale->setValue( RenderScale::fromMipmapLevel(mipMapLevel).toOfxPointD().x );
            }
        }
        QFile::remove(_path);
        QFile::remove( proxyPathOf(_path) );
        std::mutex mutex;
        std::vector<std::string> failures;
        // the scheduler thread emits it
        RenderEngine* const engine = output()->getRenderEngine().get();
        NatronTest::ConnectionGuard connection( QObject::connect( engine, &RenderEngine::renderFailed, engine,
        [&](const QString & message) {
            std::lock_guard<std::mutex> lock(mutex);
            failures.push_back( message.toStdString() );
        }, Qt::DirectConnection ) );
        AppInstance::RenderWork work(output(), 1, 1, 1, false);
        work.mipMapLevel = mipMapLevel;
        std::list<AppInstance::RenderWork> works(1, work);
        _writer->getApp()->startWritersRendering(false, works);
        connection.disconnect();
        std::lock_guard<std::mutex> lock(mutex);

        return failures;
    }

private:
    QString _path;
    ProjectPtr _project;
    Format _format;
    bool _autoSet;
    NatronTest::NodeScope _nodes;
    NodePtr _generator;
    NodePtr _writer;
};
} // anonymous namespace

// At each scale of the proxy mode, the writer gets images of the project format at that scale, and writes them to its
// Proxy File: a render at scale 1 writes full-size images to its File, as before
TEST(RenderScale, WriterWritesScaledImages)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kScaledWriterPluginID }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString path = tmpDir.path() + QString::fromUtf8("/scaled.pgm");
    ScaledRender render(kScaledWriterPluginID, path);
    ASSERT_TRUE( render.isValid() );
    const struct
    {
        unsigned int level;
        int width, height;
    } cases[] = { { 0, 100, 60 }, { 1, 50, 30 }, { 2, 25, 15 }, { 3, 13, 8 }, { 5, 4, 2 } };
    for (const auto& c : cases) {
        const int renders = NatronTestPlugin::counter("ScaledWriter.render");
        const std::vector<std::string> failures = render.render(c.level);
        EXPECT_TRUE( failures.empty() ) << "level " << c.level << ": " << ( failures.empty() ? std::string() : failures.front() );
        EXPECT_EQ( renders + 1, NatronTestPlugin::counter("ScaledWriter.render") ) << "level " << c.level;
        EXPECT_EQ( (int)(RenderScale::fromMipmapLevel(c.level).toOfxPointD().x * 1000. + 0.5), NatronTestPlugin::counter("ScaledWriter.scale") ) << "level " << c.level;
        EXPECT_EQ( c.width, NatronTestPlugin::counter("ScaledWriter.width") ) << "level " << c.level;
        EXPECT_EQ( c.height, NatronTestPlugin::counter("ScaledWriter.height") ) << "level " << c.level;
        // read back from the file: the File at scale 1, else the Proxy File, and never the other
        EXPECT_EQ( std::make_pair(c.width, c.height), pgmSize(c.level == 0 ? path : proxyPathOf(path)) ) << "level " << c.level;
        EXPECT_FALSE( QFile::exists(c.level == 0 ? proxyPathOf(path) : path) ) << "level " << c.level;
    }
}

// A writer that renders only at scale 1 (as openfx-io's did) fails a render at another scale before it renders a frame,
// with a message that says why, instead of writing full-size images; at scale 1 it renders, as before
TEST(RenderScale, FullSizeWriterFailsAScaledRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kFullSizeWriterPluginID }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString path = tmpDir.path() + QString::fromUtf8("/full.pgm");
    ScaledRender render(kFullSizeWriterPluginID, path);
    ASSERT_TRUE( render.isValid() );
    const int renders = NatronTestPlugin::counter("FullSizeWriter.render");
    const int scaledBegins = NatronTestPlugin::counter("FullSizeWriter.beginScaled");
    std::vector<std::string> failures = render.render(1);
    ASSERT_EQ( 1u, failures.size() );
    EXPECT_NE( std::string::npos, failures.front().find("cannot render at the render scale 0.5") ) << failures.front();
    EXPECT_EQ( renders, NatronTestPlugin::counter("FullSizeWriter.render") );
    EXPECT_EQ( scaledBegins, NatronTestPlugin::counter("FullSizeWriter.beginScaled") );
    EXPECT_FALSE( QFile::exists(path) );

    failures = render.render(0);
    EXPECT_TRUE( failures.empty() ) << ( failures.empty() ? std::string() : failures.front() );
    EXPECT_EQ( renders + 1, NatronTestPlugin::counter("FullSizeWriter.render") );
    EXPECT_EQ( std::make_pair(kWidth, kHeight), pgmSize(path) );
}

// A writer that renders sequentially (a movie writer) begins and ends the sequence render at the render scale of the
// render, and writes images of that scale
TEST(RenderScale, SequentialWriterBeginsTheSequenceAtTheScale)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kScaledMovieWriterPluginID }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString path = tmpDir.path() + QString::fromUtf8("/movie.pgm");
    ScaledRender render(kScaledMovieWriterPluginID, path);
    ASSERT_TRUE( render.isValid() );
    for (unsigned int level : { 1u, 0u }) {
        const int begins = NatronTestPlugin::counter("ScaledMovieWriter.begin");
        const int ends = NatronTestPlugin::counter("ScaledMovieWriter.end");
        const std::vector<std::string> failures = render.render(level);
        EXPECT_TRUE( failures.empty() ) << "level " << level << ": " << ( failures.empty() ? std::string() : failures.front() );
        const int scale = (int)(RenderScale::fromMipmapLevel(level).toOfxPointD().x * 1000. + 0.5);
        EXPECT_LT( begins, NatronTestPlugin::counter("ScaledMovieWriter.begin") ) << "level " << level;
        EXPECT_EQ( scale, NatronTestPlugin::counter("ScaledMovieWriter.beginScale") ) << "level " << level;
        EXPECT_LT( ends, NatronTestPlugin::counter("ScaledMovieWriter.end") ) << "level " << level;
        EXPECT_EQ( scale, NatronTestPlugin::counter("ScaledMovieWriter.endScale") ) << "level " << level;
        EXPECT_EQ( scale, NatronTestPlugin::counter("ScaledMovieWriter.scale") ) << "level " << level;
        EXPECT_EQ( std::make_pair(kWidth >> level, kHeight >> level), pgmSize(level == 0 ? path : proxyPathOf(path)) ) << "level " << level;
        EXPECT_FALSE( QFile::exists(level == 0 ? proxyPathOf(path) : path) ) << "level " << level;
    }
}

// A movie writer that renders only at scale 1 fails a render at another scale before the sequence render begins (it
// would fail to begin it, with a message that doesn't say why)
TEST(RenderScale, FullSizeSequentialWriterFailsBeforeTheSequenceBegins)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kFullSizeMovieWriterPluginID }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString path = tmpDir.path() + QString::fromUtf8("/fullmovie.pgm");
    ScaledRender render(kFullSizeMovieWriterPluginID, path);
    ASSERT_TRUE( render.isValid() );
    const int begins = NatronTestPlugin::counter("FullSizeMovieWriter.begin");
    const int renders = NatronTestPlugin::counter("FullSizeMovieWriter.render");
    const std::vector<std::string> failures = render.render(1);
    ASSERT_EQ( 1u, failures.size() );
    EXPECT_NE( std::string::npos, failures.front().find("cannot render at the render scale 0.5") ) << failures.front();
    EXPECT_EQ( begins, NatronTestPlugin::counter("FullSizeMovieWriter.begin") );
    EXPECT_EQ( renders, NatronTestPlugin::counter("FullSizeMovieWriter.render") );
    EXPECT_FALSE( QFile::exists(path) );
}

// A writer upstream of the writer rendered to disk at 1/2 is pulled by that render: it passes its input through, writes
// nothing, and is called at scale 1 (EffectInstance::supportsRenderScaleMaybe()), while the writer rendered writes its
// image at 1/2
TEST(RenderScale, WriterUpstreamIsCalledAtScaleOne)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kScaledWriterPluginID, kScaledMovieWriterPluginID }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const QString path = tmpDir.path() + QString::fromUtf8("/downstream.pgm");
    const QString upstreamPath = tmpDir.path() + QString::fromUtf8("/upstream.pgm");
    ScaledRender render(kScaledWriterPluginID, path, kScaledMovieWriterPluginID, upstreamPath);
    ASSERT_TRUE( render.isValid() );
    NatronTestPlugin::setCounter("ScaledMovieWriter.render", 0);
    NatronTestPlugin::setCounter("ScaledMovieWriter.scaledActions", 0);
    NatronTestPlugin::setCounter("ScaledMovieWriter.begin", 0);
    const std::vector<std::string> failures = render.render(1);
    EXPECT_TRUE( failures.empty() ) << ( failures.empty() ? std::string() : failures.front() );
    EXPECT_EQ( std::make_pair(kWidth / 2, kHeight / 2), pgmSize( proxyPathOf(path) ) );
    EXPECT_FALSE( QFile::exists(path) );
    EXPECT_FALSE( QFile::exists(upstreamPath) );
    EXPECT_FALSE( QFile::exists( proxyPathOf(upstreamPath) ) );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledMovieWriter.render") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledMovieWriter.begin") );
    EXPECT_EQ( 0, NatronTestPlugin::counter("ScaledMovieWriter.scaledActions") );
}

// A render at a scale other than 1 fails, with the writer's message and without writing anything, as openfx-io's
// writers do: when the Proxy Scale is 0 or 1 (its range is 0 to 1), or is not the render scale, or when the Proxy File
// is empty, has another extension than the File, or is the same file (it would overwrite the full-size images); the
// movie writer fails before the sequence render begins. At scale 1, the Proxy File and the Proxy Scale are not used.
TEST(RenderScale, ScaledRenderNeedsTheProxyScaleAndAProxyFileOtherThanTheFile)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kScaledWriterPluginID, kScaledMovieWriterPluginID }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    for (const char* pluginID : { kScaledWriterPluginID, kScaledMovieWriterPluginID }) {
        const std::string id = std::string(pluginID).substr( std::string("net.natron.test.").size() );
        const QString path = tmpDir.path() + QString::fromUtf8("/") + QString::fromUtf8( id.c_str() ) + QString::fromUtf8(".pgm");
        ScaledRender render(pluginID, path);
        ASSERT_TRUE( render.isValid() ) << id;
        const KnobOutputFilePtr proxy = proxyKnob( render.writer() );
        ASSERT_TRUE( bool(proxy) ) << id;
        const KnobDoublePtr proxyScale = proxyScaleKnob( render.writer() );
        ASSERT_TRUE( bool(proxyScale) ) << id;
        EXPECT_EQ( 0.5, proxyScale->getDefaultValue(0) ) << id;
        const struct
        {
            const char* what;
            std::string proxy;
            double proxyScale;
            std::string reason; // the writer's check that refuses it
        } cases[] = {
            { "a render at 0.5 with the Proxy Scale 0.25", proxyPathOf(path).toStdString(), 0.25, "scale" },
            { "the Proxy Scale 0", proxyPathOf(path).toStdString(), 0., "range" },
            { "the Proxy Scale 1", proxyPathOf(path).toStdString(), 1., "range" },
            { "an empty Proxy File", std::string(), 0.5, "empty" },
            { "a Proxy File with another extension", ( proxyPathOf(path) + QString::fromUtf8(".ppm") ).toStdString(), 0.5, "extension" },
            { "the File as the Proxy File", path.toStdString(), 0.5, "same" },
        };
        for (const auto& c : cases) {
            proxy->setValue(c.proxy);
            proxyScale->setValue(c.proxyScale);
            const int renders = NatronTestPlugin::counter(id + ".render");
            const int begins = NatronTestPlugin::counter(id + ".begin");
            const int proxyFailures = NatronTestPlugin::counter(id + ".proxyFailures");
            const int reasonFailures = NatronTestPlugin::counter(id + ".proxyFailure." + c.reason);
            const std::vector<std::string> failures = render.render(1, false);
            EXPECT_FALSE( failures.empty() ) << id << ": " << c.what;
            // refused by the writer's check of that case (in background mode, its message is only printed)
            EXPECT_EQ( proxyFailures + 1, NatronTestPlugin::counter(id + ".proxyFailures") ) << id << ": " << c.what;
            EXPECT_EQ( reasonFailures + 1, NatronTestPlugin::counter(id + ".proxyFailure." + c.reason) ) << id << ": " << c.what;
            if (id == "ScaledMovieWriter") {
                // refused when the sequence render begins: no frame is rendered
                EXPECT_EQ( begins + 1, NatronTestPlugin::counter(id + ".begin") ) << id << ": " << c.what;
                EXPECT_EQ( renders, NatronTestPlugin::counter(id + ".render") ) << id << ": " << c.what;
            } else {
                // refused by the render action of the frame
                EXPECT_EQ( renders + 1, NatronTestPlugin::counter(id + ".render") ) << id << ": " << c.what;
            }
            EXPECT_FALSE( QFile::exists(path) ) << id << ": " << c.what;
            EXPECT_FALSE( QFile::exists( QString::fromUtf8( c.proxy.c_str() ) ) ) << id << ": " << c.what;
        }
        // the Proxy Scale within its relative tolerance (1e-6)
        proxy->setValue( proxyPathOf(path).toStdString() );
        proxyScale->setValue(0.5 * (1. + 1e-7));
        std::vector<std::string> failures = render.render(1, false);
        EXPECT_TRUE( failures.empty() ) << id << ": " << ( failures.empty() ? std::string() : failures.front() );
        EXPECT_EQ( std::make_pair(kWidth / 2, kHeight / 2), pgmSize( proxyPathOf(path) ) ) << id;
        // at scale 1, an empty Proxy File and another Proxy Scale don't matter
        proxy->setValue( std::string() );
        proxyScale->setValue(0.25);
        failures = render.render(0);
        EXPECT_TRUE( failures.empty() ) << id << ": " << ( failures.empty() ? std::string() : failures.front() );
        EXPECT_EQ( std::make_pair(kWidth, kHeight), pgmSize(path) ) << id;
    }
}

// Natron refuses a render at a scale other than 1 for a writer that renders at any scale but has no Proxy File (it
// would write the reduced images over its File), or no Proxy Scale, before the writer renders anything, with a message
// that says why; at scale 1 they render to their File, as before
TEST(RenderScale, WriterWithoutAProxyFileOrAProxyScaleFailsAScaledRender)
{
    if ( !NatronTestPlugin::requireTestPlugins({ kNatronTestPluginGenerator, kNoProxyWriterPluginID, kNoProxyScaleWriterPluginID }) ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const struct
    {
        const char* pluginID;
        const char* message;
    } writers[] = {
        { kNoProxyWriterPluginID, "has no Proxy File" },
        { kNoProxyScaleWriterPluginID, "has no Proxy Scale" },
    };
    for (const auto& w : writers) {
        const std::string id = std::string(w.pluginID).substr( std::string("net.natron.test.").size() );
        const QString path = tmpDir.path() + QString::fromUtf8("/") + QString::fromUtf8( id.c_str() ) + QString::fromUtf8(".pgm");
        ScaledRender render(w.pluginID, path);
        ASSERT_TRUE( render.isValid() ) << id;
        EXPECT_EQ( std::string(w.pluginID) == kNoProxyScaleWriterPluginID, bool( proxyKnob( render.writer() ) ) ) << id;
        EXPECT_FALSE( bool( proxyScaleKnob( render.writer() ) ) ) << id;
        const int renders = NatronTestPlugin::counter(id + ".render");
        std::vector<std::string> failures = render.render(1);
        ASSERT_EQ( 1u, failures.size() ) << id;
        EXPECT_NE( std::string::npos, failures.front().find("cannot render at the render scale 0.5") ) << id << ": " << failures.front();
        EXPECT_NE( std::string::npos, failures.front().find(w.message) ) << id << ": " << failures.front();
        EXPECT_EQ( renders, NatronTestPlugin::counter(id + ".render") ) << id;
        EXPECT_FALSE( QFile::exists(path) ) << id;
        EXPECT_FALSE( QFile::exists( proxyPathOf(path) ) ) << id;

        failures = render.render(0);
        EXPECT_TRUE( failures.empty() ) << id << ": " << ( failures.empty() ? std::string() : failures.front() );
        EXPECT_EQ( renders + 1, NatronTestPlugin::counter(id + ".render") ) << id;
        EXPECT_EQ( std::make_pair(kWidth, kHeight), pgmSize(path) ) << id;
    }
}

// A Write node keeps its Proxy File and its Proxy Scale when a new File replaces its encoder (the File's extension
// chooses it: WritePNG, then WriteOIIO, then WritePNG), as it keeps its File: they are the user's, whatever the
// encoder. They are parameters of the Write node for openfx-io's writers, as their File is
// (WriteNode::isBundledWriter()).
TEST(RenderScale, WriteNodeKeepsTheProxyFileWhenItsEncoderChanges)
{
    if ( !NatronTest::requirePlugins({ PLUGINID_OFX_WRITEPNG, PLUGINID_OFX_WRITEOIIO }, "openfx-io") ) {
        return;
    }
    QTemporaryDir tmpDir;
    ASSERT_TRUE( tmpDir.isValid() );
    const std::string dir = tmpDir.path().toStdString();
    NatronTest::NodeScope nodes;
    CreateNodeArgs args( PLUGINID_NATRON_WRITE, appPTR->getTopLevelInstance()->getProject() );
    args.setProperty<bool>(kCreateNodeArgsPropAddUndoRedoCommand, false);
    args.addParamDefaultValue<std::string>(kOfxImageEffectFileParamName, dir + "/full.png");
    const NodePtr node = nodes.add( appPTR->getTopLevelInstance()->createNode(args) );
    ASSERT_TRUE( bool(node) );
    WriteNode* write = dynamic_cast<WriteNode*>( node->getEffectInstance().get() );
    ASSERT_TRUE(write != NULL);
    ASSERT_TRUE( bool( write->getEmbeddedWriter() ) );
    ASSERT_EQ( std::string(PLUGINID_OFX_WRITEPNG), write->getEmbeddedWriter()->getPluginID() );
    KnobOutputFilePtr proxy = proxyKnob(node);
    ASSERT_TRUE( bool(proxy) ) << "WritePNG has no Proxy File: openfx-io's writers have one since "
        "https://github.com/NatronGitHub/openfx-io/pull/830";
    const std::string proxyPath = dir + "/half.png";
    proxy->setValue(proxyPath);
    KnobDoublePtr proxyScale = proxyScaleKnob(node);
    ASSERT_TRUE( bool(proxyScale) ) << "WritePNG has no Proxy Scale: openfx-io's writers have one since "
        "https://github.com/NatronGitHub/openfx-io/pull/830";
    proxyScale->setValue(0.25);

    const struct
    {
        const char* file;
        const char* encoder;
    } files[] = { { "/full.exr", PLUGINID_OFX_WRITEOIIO }, { "/full2.png", PLUGINID_OFX_WRITEPNG } };
    for (const auto& f : files) {
        KnobOutputFilePtr fileKnob = std::dynamic_pointer_cast<KnobOutputFile>( node->getKnobByName(kOfxImageEffectFileParamName) );
        ASSERT_TRUE( bool(fileKnob) ) << f.file;
        fileKnob->setValue(dir + f.file);
        ASSERT_TRUE( bool( write->getEmbeddedWriter() ) ) << f.file;
        EXPECT_EQ( std::string(f.encoder), write->getEmbeddedWriter()->getPluginID() ) << f.file;
        proxy = proxyKnob(node);
        ASSERT_TRUE( bool(proxy) ) << f.file;
        EXPECT_EQ( proxyPath, proxy->getValue() ) << f.file;
        proxyScale = proxyScaleKnob(node);
        ASSERT_TRUE( bool(proxyScale) ) << f.file;
        EXPECT_EQ( 0.25, proxyScale->getValue() ) << f.file;
    }
}

// The scales of the proxy mode, 1 to 1/32, are the only render scales of a render to disk (App.render(),
// NatronRenderer --render-scale): another factor has no mipmap level
TEST(RenderScale, ProxyScales)
{
    for (unsigned int level = 0; level <= RenderScale::kMaxProxyMipmapLevel; ++level) {
        const std::optional<RenderScale> scale = RenderScale::fromProxyScale( 1. / (1 << level) );
        ASSERT_TRUE( bool(scale) ) << level;
        EXPECT_EQ( level, scale->toMipmapLevel() );
    }
    for (double factor : { 0., -0.5, 0.3, 0.75, 2., 1. / 64 }) {
        EXPECT_FALSE( bool( RenderScale::fromProxyScale(factor) ) ) << factor;
    }
    // the list of the error messages of --render-scale and App.render()
    EXPECT_EQ( std::string("1, 0.5, 0.25, 0.125, 0.0625 or 0.03125"), RenderScale::proxyScalesText() );
}
