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

// Where HostSupport's messages go (#2202): the messages of core HostSupport (OFX::Host::logMessage(): the plug-in
// scan and cache, Load and Describe failures, a write to a read-only property) and of its OpenGL component
// (Hooks::log) are errors, warnings, information or debug lines. Natron puts the errors and warnings in its error log,
// as for its other errors, and also prints them; core HostSupport printed them on stderr only. The OpenGL messages
// already start with "OpenGL: ", which Natron's OpenGL log added again ("OpenGL: OpenGL: ...").

// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include "Global/Macros.h"

#include <list>
#include <string>

#include <gtest/gtest.h>

#include <QtCore/QtGlobal>

#include <ofxhUtilities.h>

#include "Engine/AppManager.h"
#include "Engine/GPUContextPool.h"
#include "Engine/GPURender.h"
#include "Engine/LogEntry.h"

NATRON_NAMESPACE_USING

namespace {
// the messages of the error log in context
std::list<QString>
errorLogMessages(const char* context)
{
    std::list<LogEntry> entries;
    std::list<QString> ret;

    appPTR->getErrorLog_mt_safe(&entries);
    for (std::list<LogEntry>::const_iterator it = entries.begin(); it != entries.end(); ++it) {
        if ( it->context == QString::fromUtf8(context) ) {
            ret.push_back(it->message);
        }
    }

    return ret;
}

bool
contains(const std::list<QString>& messages,
         const char* message)
{
    for (std::list<QString>::const_iterator it = messages.begin(); it != messages.end(); ++it) {
        if ( *it == QString::fromUtf8(message) ) {
            return true;
        }
    }

    return false;
}

QtMessageHandler previousMessageHandler = nullptr;

// passes on every Qt message but the debug ones (qDebug(), which Debug builds print on stderr too)
void
dropDebugMessages(QtMsgType type,
                  const QMessageLogContext& context,
                  const QString& message)
{
    if ( (type != QtDebugMsg) && previousMessageHandler ) {
        previousMessageHandler(type, context, message);
    }
}
} // anonymous namespace

// A warning of core HostSupport is printed and goes to the error log, without its "OFX: " prefix (the context is
// "OpenFX"); an information line is only printed.
TEST(OfxLogHook, CoreMessagesInTheErrorLog)
{
    testing::internal::CaptureStderr();
    OFX::Host::logMessage(OFX::Host::LogLevel::Warning, "OFX: warning: a test warning of #2202");
    OFX::Host::logMessage(OFX::Host::LogLevel::Info, "OFX: a test information line of #2202");
    const std::string output = testing::internal::GetCapturedStderr();
    EXPECT_NE( std::string::npos, output.find("OFX: warning: a test warning of #2202\n") ) << output;
    EXPECT_NE( std::string::npos, output.find("OFX: a test information line of #2202\n") ) << output;
    const std::list<QString> messages = errorLogMessages("OpenFX");
    EXPECT_TRUE( contains(messages, "warning: a test warning of #2202") );
    EXPECT_FALSE( contains(messages, "a test information line of #2202") );
}

// An error of HostSupport's OpenGL component, which starts with "OpenGL: ", is printed with one "OpenGL: " prefix,
// and goes to the error log without it (the context is "OpenGL").
TEST(OfxLogHook, OpenGLMessagesHaveOnePrefix)
{
    GPUContextPool* pool = appPTR->getGPUContextPool();
    ASSERT_TRUE(pool);
    ASSERT_TRUE( bool( pool->hooks().log ) );
    testing::internal::CaptureStderr();
    pool->hooks().log(OFX::Host::LogLevel::Error, "OpenGL: a test error of #2202");
    const std::string output = testing::internal::GetCapturedStderr();
    EXPECT_NE( std::string::npos, output.find("OpenGL: a test error of #2202\n") ) << output;
    EXPECT_EQ( std::string::npos, output.find("OpenGL: OpenGL:") ) << output;
    EXPECT_TRUE( contains(errorLogMessages("OpenGL"), "a test error of #2202") );
}

// The OpenGL component's information lines go where those of the other GPU APIs go (logGPUMessage()): printed during
// the probe at startup, with one "OpenGL: " prefix. They went to qDebug only, which release builds don't print: the
// debug messages are dropped during the call, so that a line that goes to qDebug only isn't seen in Debug builds either.
TEST(OfxLogHook, OpenGLInformationIsPrintedAtStartup)
{
    GPUContextPool* pool = appPTR->getGPUContextPool();
    ASSERT_TRUE(pool);
    ASSERT_TRUE( bool( pool->hooks().log ) );
    testing::internal::CaptureStderr();
    previousMessageHandler = qInstallMessageHandler(dropDebugMessages);
    setGPUStartupLogging(true);
    pool->hooks().log(OFX::Host::LogLevel::Info, "OpenGL: a test information line at startup");
    setGPUStartupLogging(false);
    qInstallMessageHandler(previousMessageHandler);
    const std::string output = testing::internal::GetCapturedStderr();
    EXPECT_NE( std::string::npos, output.find("OpenGL: a test information line at startup\n") ) << output;
    EXPECT_EQ( std::string::npos, output.find("OpenGL: OpenGL:") ) << output;
    EXPECT_FALSE( contains(errorLogMessages("OpenGL"), "a test information line at startup") );
}
