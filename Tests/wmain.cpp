// ***** BEGIN PYTHON BLOCK *****
// from <https://docs.python.org/3/c-api/intro.html#include-files>:
// "Since Python may define some pre-processor definitions which affect the standard headers on some systems, you must include Python.h before any standard headers are included."
#include <Python.h>
// ***** END PYTHON BLOCK *****

#include <stdio.h>
#ifdef _WIN32
#include <stdlib.h> // _wputenv_s
#endif

#include "gtest/gtest.h"

#include <memory>

#include <QtCore/QByteArray>
#include <QtCore/QDir>
#include <QtCore/QStandardPaths>
#include <QtCore/QString>
#include <QtCore/QTemporaryDir>
#include <QtCore/QtGlobal>

#include "Engine/AppManager.h"
#include "Engine/CLArgs.h"
#include "Engine/GPURenderCUDA.h"
#include "GuiRecorder/GuiRecorder.h"

#if defined(NATRON_HAVE_CUDA) && defined(NATRON_TESTS_FAKE_CUDA_LIBRARY)
#ifdef _WIN32
#include <windows.h>
#else
#include <dlfcn.h>
#endif
#endif

using namespace NATRON_NAMESPACE;

#if defined(_WIN32) && defined(UNICODE)
GTEST_API_ int wmain(int argc, wchar_t **argv); // declared, for -Wmissing-declarations
GTEST_API_ int wmain(int argc, wchar_t **argv)
#else
GTEST_API_ int main(int argc, char **argv)
#endif
{
    printf("Running main() from wmain.cpp\n");
    ::testing::InitGoogleTest(&argc, argv);
#ifdef NATRON_TESTS_OFX_PLUGIN_DIR
    // The OFX plug-in built for the tests (Tests/OfxTestPlugin.h), before the plug-in cache reads
    // OFX_PLUGIN_PATH.
    {
#ifdef _WIN32
        // in UTF-16: qgetenv() and qputenv() use the ANSI code page on Windows, which would lose a
        // directory with other characters (HostSupport reads OFX_PLUGIN_PATH in UTF-16)
        QString path = QString::fromUtf8(NATRON_TESTS_OFX_PLUGIN_DIR);
        const QString userPath = qEnvironmentVariable("OFX_PLUGIN_PATH");
        if ( !userPath.isEmpty() ) {
            path += QLatin1Char(';');
            path += userPath;
        }
        _wputenv_s( L"OFX_PLUGIN_PATH", path.toStdWString().c_str() );
#else
        QByteArray path(NATRON_TESTS_OFX_PLUGIN_DIR);
        const QByteArray userPath = qgetenv("OFX_PLUGIN_PATH");
        if ( !userPath.isEmpty() ) {
            path += ':';
            path += userPath;
        }
        qputenv("OFX_PLUGIN_PATH", path);
#endif
    }
#endif
    // The tests never use the user's caches (#1569): the OFX plug-in cache file
    // (OFXLoadCache/OFXCache_<version>.xml) is the same for every build of a version, so two test runs at the
    // same time would rewrite each other's. The folder is NATRON_DISK_CACHE_PATH, if set. Otherwise ctest gives
    // Tests and TestsOfxCache the same directory of the build tree (NATRON_TESTS_CACHE_DIR), since
    // TestsOfxCache reads the OFX plug-in cache that Tests wrote; a run by hand uses a temporary
    // directory, removed at exit (destroyed after the AppManager): with NATRON_TESTS_KEEP_OFX_CACHE, set
    // one of the two variables to the directory of the previous run. It is given with --cache-dir, so that its
    // cache version is in the folder, not in the user's preferences (#2276).
    std::unique_ptr<QTemporaryDir> tmpCacheDir;
    // (in UTF-8; on Windows from the wide environment, as OFX_PLUGIN_PATH above)
#ifdef _WIN32
    QByteArray cacheDir = qEnvironmentVariable(NATRON_DISK_CACHE_PATH_ENV_VAR).toUtf8();
    if ( cacheDir.isEmpty() ) {
        cacheDir = qEnvironmentVariable("NATRON_TESTS_CACHE_DIR").toUtf8();
    }
#else
    QByteArray cacheDir = qgetenv(NATRON_DISK_CACHE_PATH_ENV_VAR);
    if ( cacheDir.isEmpty() ) {
        cacheDir = qgetenv("NATRON_TESTS_CACHE_DIR");
    }
#endif
    if ( cacheDir.isEmpty() ) {
        tmpCacheDir.reset( new QTemporaryDir( QDir::tempPath() + QString::fromUtf8("/NatronTests-cache-XXXXXX") ) );
        if ( !tmpCacheDir->isValid() ) {
            printf( "Cannot create a temporary cache directory in %s\n", QDir::tempPath().toUtf8().constData() );

            return 1;
        }
        cacheDir = tmpCacheDir->path().toUtf8();
    }
    printf( "Disk caches in %s\n", cacheDir.constData() );
    // The auto-saves that the tests write (in Project::autoSavesDir()) do not go to the user's
    // auto-saves, which a Natron started meanwhile would offer to restore.
    QStandardPaths::setTestModeEnabled(true);

#if defined(NATRON_HAVE_CUDA) && defined(NATRON_TESTS_FAKE_CUDA_LIBRARY)
    // NATRON_TESTS_FAKE_CUDA_AT_STARTUP=1 (TestsCUDAFake, Tests/CMakeLists.txt): the CUDA backend probes the tests' fake
    // driver (Tests/FakeCUDA/NatronFakeCUDA.h, two devices) at startup, so that the plug-in scan offers the test
    // plug-ins that can only render with a GPU API (kOfxImageEffectPropCPURenderSupported "false") on any machine.
    // Otherwise the CUDA tests install it after the scan (CUDARender_Test.cpp), and the other tests keep the
    // machine's driver.
    if (qgetenv("NATRON_TESTS_FAKE_CUDA_AT_STARTUP") == "1") {
#ifdef _WIN32
        HMODULE library = LoadLibraryA(NATRON_TESTS_FAKE_CUDA_LIBRARY);
        void* getProcAddress = library ? (void*)GetProcAddress(library, "natronFakeCudaGetProcAddress") : nullptr;
#else
        void* library = dlopen(NATRON_TESTS_FAKE_CUDA_LIBRARY, RTLD_NOW | RTLD_LOCAL);
        void* getProcAddress = library ? dlsym(library, "natronFakeCudaGetProcAddress") : nullptr;
#endif
        if (!getProcAddress) {
            printf("Cannot load the fake CUDA driver %s\n", NATRON_TESTS_FAKE_CUDA_LIBRARY);

            return 1;
        }
        // the CUDA render of the test plug-in loads the same library
        qputenv("NATRON_TEST_CUDA_LIBRARY", NATRON_TESTS_FAKE_CUDA_LIBRARY);
        setCUDAProcAddressForTests( (void* (*)(const char*))getProcAddress );
    }
#endif

    // the Python API of the GUI part of the Python projects
    GuiRecorder::install();
    AppManager manager;

    {
        int argc = 0;
        QStringList args;
#if defined(_WIN32) && defined(UNICODE)
        args << QString::fromWCharArray(argv[0]);
#else
        args << QString::fromUtf8(argv[0]);
#endif
        args << QString::fromUtf8("--clear-cache");
        args << QString::fromUtf8("--cache-dir") << QString::fromUtf8( cacheDir.constData() );
        // NATRON_TESTS_KEEP_OFX_CACHE: use the OFX plug-in cache written by the previous run, to test
        // the plug-ins known from the cache (loaded at their first use) instead of the scan
        if ( qgetenv("NATRON_TESTS_KEEP_OFX_CACHE").isEmpty() ) {
            args << QString::fromUtf8("--clear-openfx-cache");
        }
        args << QString::fromUtf8("--no-settings");
        args << QString::fromUtf8("--setting") << QString::fromUtf8("useStdOFXPluginsLocation=False");
        CLArgs cl(args, true);
        if (!manager.load(argc, 0, cl)) {
            printf("Failed to load AppManager\n");

            return 1;
        }
    }
    int retval = RUN_ALL_TESTS();
    return retval;
}
