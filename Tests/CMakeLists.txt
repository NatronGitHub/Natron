# ***** BEGIN LICENSE BLOCK *****
# This file is part of Natron <https://natrongithub.github.io/>,
# (C) 2018-2027 The Natron developers
#
# Natron is free software: you can redistribute it and/or modify
# it under the terms of the GNU General Public License as published by
# the Free Software Foundation; either version 2 of the License, or
# (at your option) any later version.
#
# Natron is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
# GNU General Public License for more details.
#
# You should have received a copy of the GNU General Public License
# along with Natron.  If not, see <http://www.gnu.org/licenses/gpl-2.0.html>
# ***** END LICENSE BLOCK *****

set(Tests_HEADERS BaseTest.h NaNGuards_FastMath.h OfxTestPlugin.h TestUtils.h)
set(Tests_SOURCES
    BaseTest.cpp
    AboutInfo_Test.cpp
    AbortableRenderInfo_Test.cpp
    AlphaToColor25_Test.cpp
    AppTLS_Test.cpp
    BezierCPClone_Test.cpp
    BezierMoveKeyframe_Test.cpp
    BezierOrientation_Test.cpp
    BezierReverseFeather_Test.cpp
    CLArgs_Test.cpp
    CacheHolderID_Test.cpp
    CpuCheck_Test.cpp
    CrashReport_Test.cpp
    CreateNodeArgs_Test.cpp
    CUDARender_Test.cpp
    Curve_Test.cpp
    CurveChanges_Test.cpp
    DebuggerBacktrace_Test.cpp
    DeepGraphRender_Test.cpp
    DiskCache_Test.cpp
    DocumentationPage_Test.cpp
    DocumentationServer_Test.cpp
    ExpressionDepsRenderArgs_Test.cpp
    ExpressionFrame_Test.cpp
    ExpressionSetError_Test.cpp
    ExpressionThisApp_Test.cpp
    ExprUtils_Test.cpp
    FailedRoDRender_Test.cpp
    FileSystemModel_Test.cpp
    GenericSchedulerThread_Test.cpp
    GPUChain_Test.cpp
    GPUOnlyInChain_Test.cpp
    GPURender_Test.cpp
    Hash64_Test.cpp
    IdentityFramesNeeded_Test.cpp
    ImageCache_Test.cpp
    Image_Test.cpp
    InOrderRender_Test.cpp
    InputImagesLookup_Test.cpp
    KnobChangeOnAnotherThread_Test.cpp
    KnobChoiceOptionCompat_Test.cpp
    KnobCopy_Test.cpp
    KnobDimensionRange_Test.cpp
    KnobDimensionsChange_Test.cpp
    KnobDuplicate_Test.cpp
    KnobExpressionCache_Test.cpp
    KnobInvalidExpression_Test.cpp
    KnobLockOrder_Test.cpp
    KnobNonAnimatingKeys_Test.cpp
    KnobPluginEnabled_Test.cpp
    KnobRename_Test.cpp
    KnobFile_Test.cpp
    KnobHolderCreateKnob_Test.cpp
    KnobHolderPanel_Test.cpp
    KnobSlave_Test.cpp
    KnobStringAnimation_Test.cpp
    LibTess_Test.cpp
    LoadPythonScript_Test.cpp
    LRUHashTable_Test.cpp
    Lut_Test.cpp
    Markdown_Test.cpp
    MaskChannel_Test.cpp
    MemoryInfo_Test.cpp
    MemoryPressure_Test.cpp
    MissingPlugins_Test.cpp
    MultiInputLinks_Test.cpp
    Mutex_Test.cpp
    NaNGuards_FastMath.cpp
    NaNGuards_Test.cpp
    Natron25OcioRoles_Test.cpp
    NatronPath_Test.cpp
    NewerMajorNodes_Test.cpp
    NodeCreatedCallback_Test.cpp
    NodeDestroyed_Test.cpp
    NodeGroup_Test.cpp
    NodeInfo_Test.cpp
    NodeInputs_Test.cpp
    NodePresets_Test.cpp
    NodePreview_Test.cpp
    NodeScriptName_Test.cpp
    NodeTreeHash_Test.cpp
    NodeUpgrade_Test.cpp
    NoDialogs_Test.cpp
    OfxBundlePyPlugs_Test.cpp
    OfxBytesParam_Test.cpp
    OfxChoiceOrder_Test.cpp
    OfxChoiceRestore_Test.cpp
    OfxContexts_Test.cpp
    OfxCPURenderSupport_Test.cpp
    OfxClipComponents_Test.cpp
    OfxClipComponentsView_Test.cpp
    OfxClipConnected_Test.cpp
    OfxClipDepth_Test.cpp
    OfxClipGetImage_Test.cpp
    OfxClipPreferences_Test.cpp
    OfxClipRoDView_Test.cpp
    OfxClipTLS_Test.cpp
    OfxCustomParamInterp_Test.cpp
    OfxDrawSuite_Test.cpp
    OfxFrameRange_Test.cpp
    OfxGotoTime_Test.cpp
    OfxHeldImage_Test.cpp
    OfxHostCanAddPlanes_Test.cpp
    OfxHostOverlayHandle_Test.cpp
    OfxHostProperties_Test.cpp
    OfxImageIdentifier_Test.cpp
    OfxImageMemory_Test.cpp
    OfxInstanceChanged_Test.cpp
    OfxInstanceChangedGIL_Test.cpp
    OfxInstanceChangedLock_Test.cpp
    OfxInstanceEdit_Test.cpp
    OfxLogHook_Test.cpp
    OfxMultiThreadSuite_Test.cpp
    OfxMultiplePAR_Test.cpp
    OfxPageSecret_Test.cpp
    OfxParamKeys_Test.cpp
    OfxParamAnimating_Test.cpp
    OfxParamNormalisedDefault_Test.cpp
    OfxParamReadAsOne_Test.cpp
    OfxParamRange_Test.cpp
    OfxParamUI_Test.cpp
    OfxParamScriptName_Test.cpp
    OfxParamInterpType_Test.cpp
    OfxStringValues_Test.cpp
    OfxParamCopy_Test.cpp
    OfxOpenGLSupport_Test.cpp
    OfxOverlayInput_Test.cpp
    OfxParamInteract_Test.cpp
    OfxParamLinkedProperties_Test.cpp
    OfxParamUndo_Test.cpp
    OfxPluginLabel_Test.cpp
    OfxPluginObsolete_Test.cpp
    OfxPluginScan_Test.cpp
    OfxProjectLoad_Test.cpp
    OfxQuestion_Test.cpp
    OfxRegionsOfInterest_Test.cpp
    OfxRenderClone_Test.cpp
    OfxRenderLock_Test.cpp
    OfxSequenceRenderArgs_Test.cpp
    OfxSingleInstance_Test.cpp
    OfxStrChoiceParam_Test.cpp
    OfxSuiteStatus_Test.cpp
    OfxSyncPrivateData_Test.cpp
    OfxTestPlugin_Test.cpp
    OfxThumbnailRender_Test.cpp
    OfxTransformEdges_Test.cpp
    OfxViewParams_Test.cpp
    MetalRender_Test.cpp
    OpenCLRender_Test.cpp
    OpenGLRender_Test.cpp
    OpenGLRenderFailed_Test.cpp
    OpenGLRenderers_Test.cpp
    OpenGLStartup_Test.cpp
    OperationCost_Test.cpp
    ParamRandom_Test.cpp
    PixelAspectReformat_Test.cpp
    PlaneToColor_Test.cpp
    PluginGrouping_Test.cpp
    PrecompLoad_Test.cpp
    ProcessHandler_Test.cpp
    ProjectAutoSave_Test.cpp
    ProjectDefaultLayers_Test.cpp
    PyEffectEquality_Test.cpp
    PyPlugExportVersion_Test.cpp
    PyPlugOutOfProject_Test.cpp
    PyPlugRegisterAgain_Test.cpp
    PyPlugSavedVersion_Test.cpp
    PyPlugToolset_Test.cpp
    PyPlugUpgrade_Test.cpp
    PyExprUtilsNoise_Test.cpp
    PyParamDefault_Test.cpp
    PyParamReadAsOne_Test.cpp
    PythonEnvPaths_Test.cpp
    PythonGILUnlocker_Test.cpp
    PythonScript_Test.cpp
    PythonUndoGroup_Test.cpp
    QHttpServer_Test.cpp
    ProjectFileFormat_Test.cpp
    ProjectFormatLoad_Test.cpp
    ProjectLoadManyParams_Test.cpp
    ProjectObsoleteParams_Test.cpp
    ProjectOcioConfig_Test.cpp
    ProjectPythonRoundTrip_Test.cpp
    ProjectSaveReproducible_Test.cpp
    PythonExpressionScope_Test.cpp
    QtLocks_Test.cpp
    ReadNodeDecoderCreation_Test.cpp
    ReadNodeInputs_Test.cpp
    ReadNodeOverlay_Test.cpp
    ReadWriteDecoderChoice_Test.cpp
    ReadWriteVersion_Test.cpp
    RecentFiles_Test.cpp
    RenderScale_Test.cpp
    RenderSetup_Test.cpp
    RenderStatsFile_Test.cpp
    RenderTLSLifetime_Test.cpp
    RenderThreadSafety_Test.cpp
    RenderThreads_Test.cpp
    RenderTimeHold_Test.cpp
    RotoPaint_Test.cpp
    RotoPaintStrokeRender_Test.cpp
    RotoRender_Test.cpp
    SequentialRender_Test.cpp
    Settings_Test.cpp
    ShadertoyOSMesa_Test.cpp
    SharedMutex_Test.cpp
    ShuffleAutoConnect_Test.cpp
    Singleton_Test.cpp
    StrUtilsFormat_Test.cpp
    StrUtilsPaths_Test.cpp
    StrUtilsUnicode_Test.cpp
    Timer_Test.cpp
    LibMVTrackRegion_Test.cpp
    RobustSampling_Test.cpp
    Tracker_Test.cpp
    TrackerHeadless_Test.cpp
    TrackerTransformClamp_Test.cpp
    TransformDownscaleFiltering_Test.cpp
    UpdateCheck_Test.cpp
    ViewerCache_Test.cpp
    ViewerDownscale_Test.cpp
    ViewerTexture_Test.cpp
    WriteNodeReadBack_Test.cpp
    WriteNodeViews_Test.cpp
    wmain.cpp
)
# the viewer's shader sources (only strings, no Gui dependency): Lut_Test.cpp checks the shader's curves against the CPU's
list(APPEND Tests_SOURCES ../Gui/Shaders.cpp)
# the texts of the About window (Qt Core only, no Gui dependency): AboutInfo_Test.cpp
list(APPEND Tests_SOURCES ../Gui/AboutInfo.cpp)
if(WIN32)
    # the application manifest: long paths (#2039)
    list(APPEND Tests_SOURCES ../NatronManifest.rc)
endif()
add_executable(Tests ${Tests_HEADERS} ${Tests_SOURCES})
natron_set_main_thread_stack_size(Tests)
natron_add_cpu_check(Tests)
# NaNGuards_FastMath.cpp checks that MathUtils::isFinite()/isNaN() still work in code
# compiled with -ffast-math, which assumes that NaN and infinity never happen.
if(MSVC) # MSVC and clang-cl
    set_source_files_properties(NaNGuards_FastMath.cpp PROPERTIES COMPILE_OPTIONS "/fp:fast")
elseif(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    set_source_files_properties(NaNGuards_FastMath.cpp PROPERTIES
        COMPILE_OPTIONS "-ffast-math"
        COMPILE_DEFINITIONS NATRON_TESTS_FAST_MATH_TU)
endif()
# mv first, for the order of the SYSTEM include directories (see Engine/CMakeLists.txt)
target_link_libraries(Tests
    PRIVATE
        mv
        NatronEngine
        NatronGuiRecorder
        qhttpserver
        Qt::Core
        Qt::Network
        Python3::Python
)
target_include_directories(Tests PRIVATE ..)
target_include_directories(Tests
    SYSTEM PRIVATE
        ../libs/SequenceParsing
        ../libs/qhttpserver/src
        ../libs/qhttpserver/http-parser
)
# Google Test: an installed googletest, found with its CMake config (1.14, Ubuntu 24.04's, is the
# oldest version that CI builds with). Only GTest::gtest is linked: no test uses Google Mock, and
# main() is wmain.cpp's (not GTest::gtest_main).
find_package(GTest 1.14 CONFIG QUIET)
if(NOT GTest_FOUND)
    if(GTest_CONSIDERED_VERSIONS)
        set(_natron_gtest_found " (found ${GTest_CONSIDERED_VERSIONS}: older, or for another architecture)")
    endif()
    message(FATAL_ERROR "Tests: Google Test 1.14 or later (googletest, with its CMake config) was not found${_natron_gtest_found}. "
        "Install it (Debian/Ubuntu: libgtest-dev; Fedora, RHEL 10 (EPEL): gtest-devel; macOS: the MacPorts port gtest; "
        "MSYS2: mingw-w64-ucrt-x86_64-gtest, or mingw-w64-clang-aarch64-gtest on CLANGARM64; FreeBSD: googletest), "
        "add its prefix to CMAKE_PREFIX_PATH or set GTest_DIR, or configure with -DNATRON_BUILD_TESTS=OFF.")
endif()
message(STATUS "Tests: Google Test ${GTest_VERSION} (${GTest_DIR})")
target_link_libraries(Tests PRIVATE GTest::gtest)
add_test(NAME Tests COMMAND Tests)
# The same OFX tests with the plug-ins known from the OFX plug-in cache that Tests wrote, instead of a
# scan: the binaries are loaded at the first use of their plug-ins (OfxHost::getPluginContextAndDescribe()).
# Tests sets up the fixture (it scans with --clear-openfx-cache and writes the cache), so
# `ctest -R TestsOfxCache` runs Tests first too.
add_test(NAME TestsOfxCache COMMAND Tests "--gtest_filter=OfxHostProperties.*:OfxTestPlugin*:OfxPluginObsolete.*:OfxBundlePyPlugs.*")
# The caches of both (the same OFX plug-in cache) in the build tree, not in the user's cache directory, which
# every build of this version shares (#1569). NATRON_DISK_CACHE_PATH, if set, takes precedence (see wmain.cpp).
set(NATRON_TESTS_CACHE_DIR "${CMAKE_CURRENT_BINARY_DIR}/tests-cache")
# A hung test fails after 30 minutes (the whole binary takes 1 to 10 minutes on CI), with ctest's "Timeout"
# and the name of the running test in the log, instead of running until the CI job's time limit.
set_tests_properties(Tests PROPERTIES FIXTURES_SETUP OfxPluginCache TIMEOUT 1800
    ENVIRONMENT "NATRON_TESTS_CACHE_DIR=${NATRON_TESTS_CACHE_DIR}")
set_tests_properties(TestsOfxCache PROPERTIES FIXTURES_REQUIRED OfxPluginCache TIMEOUT 600
    ENVIRONMENT "NATRON_TESTS_KEEP_OFX_CACHE=1;NATRON_TESTS_CACHE_DIR=${NATRON_TESTS_CACHE_DIR}")
# A skipped test, or a skipped part of a test (NatronTest::skipPart(), Tests/TestUtils.h), fails the entries that exist to
# run them (a CMake list: any match fails)
set(NATRON_TESTS_SKIP_REGEX "\\[  SKIPPED \\];\\[  PARTIAL  \\]")
# The tests of OpenGL renders (the render locks, #1998; the CPU retry, #1945; the contexts, #1984), of the OpenGL
# drawing of overlays (OfxDrawSuite) and of DeepGraphRender.VeryDeepChainOfDisabledNodesNeedingOpenGL, on Linux, also
# with a software renderer (Mesa's llvmpipe on CI, through GLX under Xvfb or EGL without a display), which Natron
# doesn't use for OpenGL otherwise (NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER, #2083): in the Tests test they are skipped
# there (#2755). The ThreadSanitizer workflow (.github/workflows/tsan.yml) repeats the filters of
# TestsOpenGLSoftware, TestsOpenCLCPU and TestsCUDAFake: .github/workflows/tsan_filters_test.sh checks that they are
# the same.
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_test(NAME TestsOpenGLSoftware COMMAND Tests
        "--gtest_filter=OfxRenderLockGPU.*:GPUChain.*:GPUOnlyInChainRender.*:OpenGLRender.*:OpenGLRenderFailed.*:OfxOpenGLSupport.ContextAttach*:OfxOpenGLSupport.NeededButDisabled*:OpenGLRenderers.*:OfxCPURenderSupport.*:OfxDrawSuite.*:DeepGraphRender.VeryDeepChainOfDisabledNodesNeedingOpenGL")
    # A skipped test fails it: it exists to run them. Its own caches: with a software renderer accepted, the plug-ins
    # are described with OpenGL, in another OFX plug-in cache file (OfxHost.cpp, getCacheFilePath()) than the one of
    # Tests, which TestsOfxCacheCorrupt expects alone (it scans the plug-ins itself). It still runs after Tests
    # (FIXTURES_REQUIRED), not at the same time.
    set_tests_properties(TestsOpenGLSoftware PROPERTIES FIXTURES_REQUIRED OfxPluginCache TIMEOUT 600
        FAIL_REGULAR_EXPRESSION "${NATRON_TESTS_SKIP_REGEX}"
        ENVIRONMENT "NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1;NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-opengl-software")
endif()
# The Metal render tests that also render with OpenGL (MetalRender.MetalFirst, MixedMetalAndOpenGL, and the retry with
# OpenGL of FailedRenderIsRetriedWithoutMetal), on macOS, also with a software renderer, which Natron doesn't use for
# OpenGL otherwise (NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER). In the Tests test they are skipped on GitHub's macOS runners,
# whose only OpenGL renderer is the Apple Software Renderer (#2906); that this renderer runs them is a guess, which the
# macOS CI jobs check. As TestsOpenGLSoftware: a skipped test or part fails it, and it has its own caches.
if(APPLE)
    add_test(NAME TestsMetalOpenGLSoftware COMMAND Tests
        "--gtest_filter=MetalRender.MetalFirst:MetalRender.MixedMetalAndOpenGL:MetalRender.FailedRenderIsRetriedWithoutMetal")
    set_tests_properties(TestsMetalOpenGLSoftware PROPERTIES FIXTURES_REQUIRED OfxPluginCache TIMEOUT 600
        FAIL_REGULAR_EXPRESSION "${NATRON_TESTS_SKIP_REGEX}"
        ENVIRONMENT "NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1;NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-metal-opengl-software")
endif()
# The OpenCL render tests on a CPU OpenCL device (PoCL on the Linux CI), which Natron doesn't use for rendering otherwise
# (NATRON_OPENCL_ALLOW_CPU_DEVICE): in the Tests test they are skipped without an OpenCL GPU. As TestsOpenGLSoftware: a
# skipped test fails it, and it has its own caches (the plug-ins are described with OpenCL there).
option(NATRON_TESTS_OPENCL_CPU "register TestsOpenCLCPU, the OpenCL tests on a CPU OpenCL device such as PoCL (fails if they are skipped)" OFF)
if(NATRON_TESTS_OPENCL_CPU)
    add_test(NAME TestsOpenCLCPU COMMAND Tests "--gtest_filter=OpenCLRender.*:GPURender.*")
    set_tests_properties(TestsOpenCLCPU PROPERTIES FIXTURES_REQUIRED OfxPluginCache TIMEOUT 600
        FAIL_REGULAR_EXPRESSION "${NATRON_TESTS_SKIP_REGEX}"
        ENVIRONMENT "NATRON_OPENCL_ALLOW_CPU_DEVICE=1;NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1;NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-opencl-cpu")
endif()
# The effects deferred to the main thread are destroyed before the plug-ins are unloaded at Python exit (#2133): the
# test unloads the plug-ins, so it runs alone (in Tests, it only prints a note). Its own caches: it clears the OFX plug-in
# cache when it starts (no NATRON_TESTS_KEEP_OFX_CACHE), which would remove the one that TestsOfxCache reads and
# TestsOfxCacheCorrupt copies (or TestsOpenGLSoftware's on Linux) while they run next to it (ctest -j).
add_test(NAME TestsOpenGLAtExit COMMAND Tests "--gtest_filter=OpenGLRenderAtExit.*")
set(_natron_tests_at_exit_env "NATRON_TESTS_UNLOAD_PLUGINS=1;NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-opengl-at-exit")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    list(APPEND _natron_tests_at_exit_env "NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1")
endif()
set_tests_properties(TestsOpenGLAtExit PROPERTIES FIXTURES_REQUIRED OfxPluginCache TIMEOUT 300
    ENVIRONMENT "${_natron_tests_at_exit_env}")
# A copy of that cache, made unreadable: Natron discards it, scans all the plug-ins again and rewrites it
# (see OfxCacheCorrupt.cmake).
add_test(NAME TestsOfxCacheCorrupt COMMAND ${CMAKE_COMMAND}
    "-DTESTS=$<TARGET_FILE:Tests>"
    "-DSRC_CACHE_DIR=${NATRON_TESTS_CACHE_DIR}"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-corrupt"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/OfxCacheCorrupt.cmake")
# not at the same time as TestsOfxCache (ctest -j), which reads the cache that this test copies: a rewrite of the
# cache (OfxHost::writeOFXCache() replaces the file) would make the copy fail
set_tests_properties(TestsOfxCache TestsOfxCacheCorrupt PROPERTIES RESOURCE_LOCK NatronTestsOfxCache)
set_tests_properties(TestsOfxCacheCorrupt PROPERTIES FIXTURES_REQUIRED OfxPluginCache)
# The OFX plug-in cache is written without a temporary folder, and one that can't be written is reported (see
# OfxCacheWrite.cmake). Its own caches: it scans all the plug-ins, twice.
add_test(NAME TestsOfxCacheWrite COMMAND ${CMAKE_COMMAND}
    "-DTESTS=$<TARGET_FILE:Tests>"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-write"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/OfxCacheWrite.cmake")
set_tests_properties(TestsOfxCacheWrite PROPERTIES TIMEOUT 600)
# The OFX plug-in cache is written again before Natron quits when a binary declined the host after the scan (see
# OfxCacheDecline.cmake). Its own caches.
add_test(NAME TestsOfxCacheDecline COMMAND ${CMAKE_COMMAND}
    "-DTESTS=$<TARGET_FILE:Tests>"
    "-DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-decline"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/OfxCacheDecline.cmake")
set_tests_properties(TestsOfxCacheDecline PROPERTIES TIMEOUT 600)

# RotoRenderTest.FullScaleThenDownscaleBgStartsOnOddPixel (#2199) checks that memory is cleared before it is read: with
# the allocator filling new memory with garbage (macOS: MallocScribble; Linux glibc: MALLOC_PERTURB_), it fails without
# the fix, where in Tests the memory may happen to be zero. On Windows it runs as in Tests. Its own caches, as
# TestsOfxBundlePyPlugOverride, so that it doesn't rewrite the OFX plug-in cache that TestsOfxCache reads.
add_test(NAME TestsUninitializedUpscale COMMAND ${CMAKE_COMMAND}
    "-DTESTS=$<TARGET_FILE:Tests>"
    "-DFILTER=RotoRenderTest.FullScaleThenDownscaleBgStartsOnOddPixel"
    "-DREPEAT=1"
    "-DSKIPPED=RotoRenderTest.FullScaleThenDownscaleBgStartsOnOddPixel"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/TestsSkippedOnlyIfPassed.cmake")
# It fails if the filter matches no test (e.g. after a rename), and shows as not run when the test is skipped (no
# openfx-misc plug-ins) and Tests passed (see TestsSkippedOnlyIfPassed.cmake).
set_tests_properties(TestsUninitializedUpscale PROPERTIES TIMEOUT 600
    FAIL_REGULAR_EXPRESSION "Running 0 tests"
    SKIP_REGULAR_EXPRESSION "NATRON_CTEST_SKIPPED"
    ENVIRONMENT "MallocScribble=1;MALLOC_PERTURB_=165;NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-uninitialized-upscale")

# ProjectFileFormat.LargeProject loads a real project, whose state must not leak into the tests that run after it in
# the same process: its timeline frame made MissingPlugins.PlaceholderKeepsParametersLinksAndExpressions fail. Which
# runs first in Tests depends on the link order, so this runs both twice in one process (--gtest_repeat=2): X Y X Y,
# so MissingPlugins runs after LargeProject whatever the order.
# Like LargeProject, it runs only if NATRON_TEST_LARGE_PROJECT is set (the weekly and manual CI runs), and shows as not
# run otherwise, if the MissingPlugins tests passed: they run in either case, and a failure of theirs fails it (see
# TestsSkippedOnlyIfPassed.cmake). Its own caches, as TestsUninitializedUpscale.
add_test(NAME TestsLargeProjectIsolation COMMAND ${CMAKE_COMMAND}
    "-DTESTS=$<TARGET_FILE:Tests>"
    "-DFILTER=ProjectFileFormat.LargeProject:MissingPlugins.*"
    "-DREPEAT=2"
    "-DSKIPPED=ProjectFileFormat.LargeProject"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/TestsSkippedOnlyIfPassed.cmake")
set_tests_properties(TestsLargeProjectIsolation PROPERTIES TIMEOUT 600
    FAIL_REGULAR_EXPRESSION "Running 0 tests"
    SKIP_REGULAR_EXPRESSION "NATRON_CTEST_SKIPPED"
    ENVIRONMENT "NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-large-project-isolation")

# ProjectOcioConfig.OcioPluginWithoutOcioParamsReadsTheConfig checks what the first description of OCIOCDLTransform
# records, which happens once per process: in Tests, an earlier test may have described it, so it also runs alone
# here (NATRON_TESTS_OCIO_PLUGIN_RECORD makes it fail instead of skipping that part). It shows as not run without
# openfx-io, if Tests passed (see TestsSkippedOnlyIfPassed.cmake). Its own caches, as TestsUninitializedUpscale.
add_test(NAME TestsOcioPluginRecord COMMAND ${CMAKE_COMMAND}
    "-DTESTS=$<TARGET_FILE:Tests>"
    "-DFILTER=ProjectOcioConfig.OcioPluginWithoutOcioParamsReadsTheConfig"
    "-DREPEAT=1"
    "-DSKIPPED=ProjectOcioConfig.OcioPluginWithoutOcioParamsReadsTheConfig"
    "-DTIMEOUT=270"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/TestsSkippedOnlyIfPassed.cmake")
set_tests_properties(TestsOcioPluginRecord PROPERTIES TIMEOUT 300
    FAIL_REGULAR_EXPRESSION "Running 0 tests"
    SKIP_REGULAR_EXPRESSION "NATRON_CTEST_SKIPPED"
    ENVIRONMENT "NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-ocio-plugin-record;NATRON_TESTS_OCIO_PLUGIN_RECORD=1")

# natron.appendToNatronPath() after startup (NatronPath.*): the directory can't be removed from the session's search
# path, which the tests that run after it in the same process check, so it runs alone, and only here
# (NATRON_TESTS_SESSION_PATH). Its own caches, as TestsUninitializedUpscale.
add_test(NAME TestsNatronPath COMMAND Tests "--gtest_filter=NatronPath.*")
set_tests_properties(TestsNatronPath PROPERTIES TIMEOUT 300
    FAIL_REGULAR_EXPRESSION "Running 0 tests"
    ENVIRONMENT "NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-natron-path;NATRON_TESTS_SESSION_PATH=1")

# The tests of operations that must stay fast (#2215), on graphs of two sizes (NatronTest::growsLinearly() in
# TestUtils.h): most of them count (calls, render args set up, RoD requests, names read), which a slow runner can't
# make fail, and run in Tests (DeepGraphRender.*IsLinear, OperationCost.*, FailedRoDRender.*, ...). The time of the
# parameter reads (OperationCost.ReadingAParameterIsLinear) is a ratio, which a loaded runner could make fail, so it
# runs only here, alone (RUN_SERIAL): it skips itself unless NATRON_TESTS_TIMED is set, which only this entry sets.
# The filter lists the timed tests, and only them (the counted ones run in Tests): a new timed test (one that calls
# requireTimedTests()) must be added to it, else it runs nowhere, and a renamed one renamed here. `ctest -L perf` runs
# the timed tests, not the counted ones. Its own caches, as TestsUninitializedUpscale. It fails if no test matches the
# filter.
add_test(NAME TestsPerf COMMAND Tests "--gtest_filter=OperationCost.ReadingAParameterIsLinear")
set_tests_properties(TestsPerf PROPERTIES TIMEOUT 600 LABELS perf RUN_SERIAL TRUE
    FAIL_REGULAR_EXPRESSION "Running 0 tests"
    ENVIRONMENT "NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-perf;NATRON_TESTS_TIMED=1")

# A minimal OFX plug-in bundle for the tests (OfxTestPlugin/NatronTestPlugin.cpp, read through
# OfxTestPlugin.h). It is assembled in the build tree, found by the Tests binary through
# NATRON_TESTS_OFX_PLUGIN_DIR (added to OFX_PLUGIN_PATH by wmain.cpp), and never installed: the tests
# that need it are skipped when it is not there (e.g. when Tests is run from an installer's tree).
set(NATRON_TESTS_OFX_PLUGIN_DIR "${CMAKE_CURRENT_BINARY_DIR}/OfxPlugins")
set(_natron_test_bundle "${NATRON_TESTS_OFX_PLUGIN_DIR}/NatronTestPlugin.ofx.bundle")
# the bundle architecture folder (OFX packaging spec), as HostSupport looks for it
if(APPLE)
    set(_natron_test_archdir "MacOS")
elseif(WIN32)
    # native Windows on ARM64 (MSYS2 CLANGARM64, #1494): HostSupport looks in Win-arm64, then
    # Win-arm64x (ofxhArchDirs.h), never in Win64.
    # Use the compiler's target, as libs/OpenFX/cmake/OpenFX.cmake does, not CMAKE_SYSTEM_PROCESSOR:
    # that is the build machine's processor (AMD64 under an x64-emulated shell on an ARM64 host, ARM64
    # for a UCRT64 build on an ARM64 host). CMAKE_CXX_COMPILER_ARCHITECTURE_ID is only set for MinGW
    # from CMake 4.1 on ("aarch64"); before that, ask the compiler (`-dumpmachine`).
    set(_natron_test_target "${CMAKE_CXX_COMPILER_ARCHITECTURE_ID}")
    if(NOT _natron_test_target)
        set(_natron_test_target "${CMAKE_CXX_COMPILER_TARGET}")
    endif()
    if(NOT _natron_test_target)
        separate_arguments(_natron_test_cxx_args UNIX_COMMAND "${CMAKE_CXX_COMPILER_ARG1}")
        execute_process(COMMAND ${CMAKE_CXX_COMPILER} ${_natron_test_cxx_args} -dumpmachine
                        OUTPUT_VARIABLE _natron_test_target OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    endif()
    string(TOLOWER "${_natron_test_target}" _natron_test_target)
    if(_natron_test_target MATCHES "^(aarch64|arm64)" AND NOT _natron_test_target MATCHES "^arm64ec")
        set(_natron_test_archdir "Win-arm64")
    elseif(CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(_natron_test_archdir "Win64")
    else()
        set(_natron_test_archdir "Win32")
    endif()
else()
    if(CMAKE_SYSTEM_NAME STREQUAL "FreeBSD")
        set(_natron_test_os "FreeBSD")
    else()
        set(_natron_test_os "Linux")
    endif()
    if(CMAKE_SYSTEM_PROCESSOR MATCHES "^(x86_64|amd64|AMD64)$" AND CMAKE_SIZEOF_VOID_P EQUAL 8)
        set(_natron_test_archdir "${_natron_test_os}-x86-64")
    else()
        set(_natron_test_archdir "${_natron_test_os}-${CMAKE_SYSTEM_PROCESSOR}")
    endif()
endif()
# every source file of OfxTestPlugin/ is part of the bundle (see OfxTestPlugin/NatronTestPluginRegistry.h)
file(GLOB NatronTestPlugin_SOURCES CONFIGURE_DEPENDS OfxTestPlugin/*.cpp OfxTestPlugin/*.h)
if(APPLE)
    # the Metal render of the GPU APIs plug-ins (Objective-C++ with ARC, compiled by the C++ compiler)
    list(APPEND NatronTestPlugin_SOURCES OfxTestPlugin/NatronTestPluginGPUApisMetal.mm)
    set_source_files_properties(OfxTestPlugin/NatronTestPluginGPUApisMetal.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
endif()
add_library(NatronTestPlugin MODULE ${NatronTestPlugin_SOURCES})
if(APPLE)
    target_link_libraries(NatronTestPlugin PRIVATE "-framework Metal" "-framework Foundation")
endif()
# openfx::Api: the OpenFX headers and the OFX_EXTENSIONS_*/OFX_SUPPORTS_* definitions that Natron is
# built with (e.g. the reader and writer contexts of OfxTestPlugin/NatronTestPluginVersions.cpp, only
# defined with OFX_EXTENSIONS_TUTTLE)
target_link_libraries(NatronTestPlugin PRIVATE openfx::Api)
# OfxTestPlugin/NatronTestPluginGLDraw.cpp draws with OpenGL
find_package(OpenGL REQUIRED)
target_link_libraries(NatronTestPlugin PRIVATE OpenGL::GL)
set_target_properties(NatronTestPlugin PROPERTIES
    PREFIX ""
    SUFFIX ".ofx"
    # a single folder for all the configurations of multi-configuration generators
    LIBRARY_OUTPUT_DIRECTORY "${_natron_test_bundle}/Contents/${_natron_test_archdir}/$<0:>"
    AUTOMOC OFF # (CMAKE_AUTOMOC is on for the whole project; the plug-in doesn't use Qt)
    C_VISIBILITY_PRESET hidden
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON)
# Copies of the bundle that the host must skip (OfxPluginScan_Test.cpp, #1380): "Any bundle or
# sub-directory name starting with the character '@' is to be ignored" (ofxPackaging.rst), and a
# directory whose name only contains ".ofx.bundle" is not a bundle.
foreach(_natron_test_skipped
        "@NatronTestPluginDisabled.ofx.bundle/Contents/${_natron_test_archdir}/@NatronTestPluginDisabled.ofx"
        "@Disabled/NatronTestPluginInDisabledDir.ofx.bundle/Contents/${_natron_test_archdir}/NatronTestPluginInDisabledDir.ofx"
        "NatronTestPluginOld.ofx.bundle.old/Contents/${_natron_test_archdir}/NatronTestPluginOld.ofx")
    get_filename_component(_natron_test_skipped_dir "${NATRON_TESTS_OFX_PLUGIN_DIR}/${_natron_test_skipped}" DIRECTORY)
    add_custom_command(TARGET NatronTestPlugin POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E make_directory "${_natron_test_skipped_dir}"
        COMMAND ${CMAKE_COMMAND} -E copy "$<TARGET_FILE:NatronTestPlugin>" "${NATRON_TESTS_OFX_PLUGIN_DIR}/${_natron_test_skipped}"
        VERBATIM)
endforeach()
# A PyPlug that ships in the bundle, with its icon (OfxBundlePyPlugs_Test.cpp)
set(_natron_test_bundle_pyplugs
    "${CMAKE_CURRENT_SOURCE_DIR}/data/ofx-bundle-pyplugs/NatronTestBundlePyPlug.py"
    "${CMAKE_CURRENT_SOURCE_DIR}/data/ofx-bundle-pyplugs/NatronTestBundlePyPlug.png")
add_custom_command(TARGET NatronTestPlugin POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "${_natron_test_bundle}/Contents/Resources/PyPlugs"
    COMMAND ${CMAKE_COMMAND} -E copy ${_natron_test_bundle_pyplugs} "${_natron_test_bundle}/Contents/Resources/PyPlugs/"
    VERBATIM)
add_dependencies(Tests NatronTestPlugin)
# The fake CUDA driver (FakeCUDA/NatronFakeCUDA.h), not on macOS: a library that the Tests binary and the CUDA render of
# the test plug-in (OfxTestPlugin/NatronTestPluginGPUApisCUDA.cpp) load by its path, NATRON_TESTS_FAKE_CUDA_LIBRARY
if(TARGET HostSupportCUDA)
    add_library(NatronFakeCUDA MODULE FakeCUDA/NatronFakeCUDA.cpp FakeCUDA/NatronFakeCUDA.h)
    set_target_properties(NatronFakeCUDA PROPERTIES
        AUTOMOC OFF
        CXX_VISIBILITY_PRESET hidden
        VISIBILITY_INLINES_HIDDEN ON)
    add_dependencies(Tests NatronFakeCUDA)
    target_compile_definitions(Tests PRIVATE NATRON_TESTS_FAKE_CUDA_LIBRARY="$<TARGET_FILE:NatronFakeCUDA>")
    target_include_directories(Tests PRIVATE FakeCUDA)
    # the plug-in's CUDA render loads the CUDA driver, or the fake one, at run time
    target_compile_definitions(NatronTestPlugin PRIVATE NATRON_TEST_PLUGIN_CUDA)
    target_link_libraries(NatronTestPlugin PRIVATE ${CMAKE_DL_LIBS})
    # The CUDA tests on the fake driver, which run on any machine. The driver is installed before the plug-in scan
    # (NATRON_TESTS_FAKE_CUDA_AT_STARTUP, Tests/wmain.cpp), so that the scan offers the test plug-ins that can only
    # render with a GPU API (kOfxImageEffectPropCPURenderSupported "false"), which Tests offers only on a machine with
    # one, and the tests that use them run; OfxCPURenderSupport checks what the scan offers. A skipped test or part
    # fails it. On Linux, Mesa's llvmpipe gives the OpenGL node of the mixed tree a renderer; elsewhere that test, and
    # the OfxCPURenderSupport tests that need an OpenGL renderer, are left out (Tests runs them). Its own caches: the
    # plug-ins are described with CUDA there.
    set(_natron_tests_cuda_fake_filter "CUDARender.*:OfxCPURenderSupport.*")
    set(_natron_tests_cuda_fake_env "NATRON_TESTS_FAKE_CUDA_AT_STARTUP=1;NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-cuda-fake")
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        list(APPEND _natron_tests_cuda_fake_env "NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1")
    else()
        string(APPEND _natron_tests_cuda_fake_filter "-CUDARender.MixedTreeWithOpenGLAndCPU"
            ":OfxCPURenderSupport.NoCPUOnInstanceOpenGLDisabledDoesNotRender"
            ":OfxCPURenderSupport.NoCPUOnInstanceProjectOpenGLDisabledDoesNotRender"
            ":OfxCPURenderSupport.NoCPUOnInstancePluginOpenGLDisabledDoesNotRender"
            ":OfxCPURenderSupport.NoCPUOnInstanceOpenGLBelowTheCPURenders"
            ":OfxCPURenderSupport.NoCPUOnInstanceOpenGLAttachFailedDoesNotRender")
    endif()
    add_test(NAME TestsCUDAFake COMMAND Tests "--gtest_filter=${_natron_tests_cuda_fake_filter}")
    set_tests_properties(TestsCUDAFake PROPERTIES FIXTURES_REQUIRED OfxPluginCache TIMEOUT 600
        FAIL_REGULAR_EXPRESSION "${NATRON_TESTS_SKIP_REGEX}"
        ENVIRONMENT "${_natron_tests_cuda_fake_env}")
endif()
# The same tests with NATRON_PLUGIN_PATH set to a directory with a PyPlug of the same ID and version as the bundle's:
# that one is loaded instead (OfxBundlePyPlugs_Test.cpp)
add_test(NAME TestsOfxBundlePyPlugOverride COMMAND Tests "--gtest_filter=OfxBundlePyPlugs.*")
set_tests_properties(TestsOfxBundlePyPlugOverride PROPERTIES
    ENVIRONMENT "NATRON_PLUGIN_PATH=${CMAKE_CURRENT_SOURCE_DIR}/data/ofx-bundle-pyplugs-override;PYTHONDONTWRITEBYTECODE=1;NATRON_TESTS_CACHE_DIR=${CMAKE_CURRENT_BINARY_DIR}/tests-cache-pyplug-override")
# Windows: a DLL that reports a crash from its DllMain, under the loader lock (CrashReport_Test.cpp)
if(WIN32)
    add_library(NatronTestCrashInDllMain MODULE CrashInDllMain/CrashInDllMain.cpp)
    set_target_properties(NatronTestCrashInDllMain PROPERTIES AUTOMOC OFF)
    add_dependencies(Tests NatronTestCrashInDllMain)
    target_compile_definitions(Tests PRIVATE NATRON_TESTS_CRASH_IN_DLLMAIN="$<TARGET_FILE:NatronTestCrashInDllMain>")
endif()
# Windows: OpenGLStartupCheck, the startup of Natron.exe that chooses its opengl32.dll (Engine/OpenGLStartup.h), with a
# folder of OpenGLStartup_Test.cpp's; and Natron.exe itself, which that test checks imports nothing from opengl32.dll
if(WIN32)
    add_executable(OpenGLStartupCheck
        OpenGLStartupCheck/main.cpp
        ../Engine/OpenGLStartup.cpp
        ../Global/StrUtils.cpp
        ../Global/OpenGL32Imports.cpp)
    set_target_properties(OpenGLStartupCheck PROPERTIES AUTOMOC OFF)
    target_include_directories(OpenGLStartupCheck PRIVATE ..)
    # (the headers of Global/Macros.h and Python.h, and gdi32 for the probe's pixel format)
    target_link_libraries(OpenGLStartupCheck PRIVATE Qt::Core Python3::Python gdi32 user32)
    add_dependencies(Tests OpenGLStartupCheck Natron)
    target_compile_definitions(Tests PRIVATE
        NATRON_TESTS_OPENGL_STARTUP_CHECK="$<TARGET_FILE:OpenGLStartupCheck>"
        NATRON_TESTS_NATRON_EXE="$<TARGET_FILE:Natron>")
endif()
target_compile_definitions(Tests PRIVATE
    NATRON_TESTS_OFX_PLUGIN_DIR="${NATRON_TESTS_OFX_PLUGIN_DIR}"
    NATRON_TESTS_OFX_PLUGIN_BINARY="$<TARGET_FILE:NatronTestPlugin>"
    NATRON_TESTS_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data"
    NATRON_MAIN_THREAD_STACK_SIZE=${NATRON_MAIN_THREAD_STACK_SIZE})

# NatronRenderer -v reports the commit and the branch that it was built from (#2746, see
# RendererVersionCommit.cmake)
add_test(NAME RendererVersionCommit COMMAND ${CMAKE_COMMAND}
    "-DRENDERER=$<TARGET_FILE:NatronRenderer>" "-DSOURCE_DIR=${PROJECT_SOURCE_DIR}"
    "-DNATRON_GIT_COMMIT=${NATRON_GIT_COMMIT}" "-DNATRON_GIT_BRANCH=${NATRON_GIT_BRANCH}"
    "-DGIT_EXECUTABLE=${GIT_EXECUTABLE}"
    -P "${CMAKE_CURRENT_SOURCE_DIR}/RendererVersionCommit.cmake")
set_tests_properties(RendererVersionCommit PROPERTIES SKIP_REGULAR_EXPRESSION "SKIP:" TIMEOUT 180)

# GUI smoke test (see gui/run_gui_smoke_test.py): runs the Natron GUI with --no-dialogs.
# It is skipped (exit status 77) without a display, in CI unless NATRON_GUI_TESTS=1, or
# without the Read and Transform plug-ins (set OFX_PLUGIN_PATH as for the Tests binary).
if(Python3_Interpreter_FOUND)
    add_test(NAME GuiSmokeTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_gui_smoke_test.py $<TARGET_FILE:Natron>)
    # one Natron GUI at a time, as the gui.* tests (ctest -j)
    set_tests_properties(GuiSmokeTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 1260 LABELS gui RESOURCE_LOCK NatronGui)
    # a GUI test run by hand (Natron --test without --cache-dir or NATRON_DISK_CACHE_PATH) has disk caches of its
    # own, removed at exit, never the user's
    add_test(NAME GuiTestCacheDirByHand
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_cache_dir_by_hand_test.py $<TARGET_FILE:Natron>)
    set_tests_properties(GuiTestCacheDirByHand PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 360 LABELS gui RESOURCE_LOCK NatronGui)
    # a saved project stays saved once the auto-save delay is over (there are no auto-saves with Natron --test)
    add_test(NAME GuiSavedProjectTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_saved_project_test.py $<TARGET_FILE:Natron>)
    set_tests_properties(GuiSavedProjectTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 360 LABELS gui RESOURCE_LOCK NatronGui)
    # NatronRenderer exits with status 1 when the render of a Write node failed
    add_test(NAME RenderFailureStatusTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_render_failure_status_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RenderFailureStatusTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 2100)
    # natron.quit() from a render callback stops a NatronRenderer render (headless)
    add_test(NAME RendererQuitTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_quit_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererQuitTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 660)
    # sys.exit() in a NatronRenderer script, or at the -t prompt, unloads the OFX plug-ins once (#1557); a plug-in
    # directory on the path twice (as "<dir>/." or through a symbolic link) loads them once (#2863). Seven runs.
    add_test(NAME RendererExitUnloadTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_exit_unload_test.py
                $<TARGET_FILE:NatronRenderer> "${NATRON_TESTS_OFX_PLUGIN_DIR}")
    set_tests_properties(RendererExitUnloadTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 840)
    # a node deleted during an app.render() of NatronRenderer, whose effect is released on a render thread, is destroyed
    # before the plug-ins are unloaded, and NatronRenderer exits normally (#2240); a deleted Write node's render is
    # aborted, without running its callbacks (#2524); a Group deleted with a render of its Write queued refuses that
    # render and releases its app.render(), and so does a project closed while natron.quit() stops the render (#3064).
    # Five runs of at most 130 s.
    add_test(NAME RendererDeleteDuringRenderTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_delete_during_render_test.py
                $<TARGET_FILE:NatronRenderer> "${NATRON_TESTS_OFX_PLUGIN_DIR}")
    set_tests_properties(RendererDeleteDuringRenderTest PROPERTIES TIMEOUT 660)
    # app.render() and NatronRenderer --render-scale render and write the frames at a render scale (#2413), to the
    # writer's Proxy File (--proxy-file) for its Proxy Scale; a writer that renders only at scale 1, or without a Proxy
    # File, fails such a render, and -o refuses it. 21 runs of at most 70 s.
    add_test(NAME RendererScaleTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_scale_test.py
                $<TARGET_FILE:NatronRenderer> "${NATRON_TESTS_OFX_PLUGIN_DIR}")
    set_tests_properties(RendererScaleTest PROPERTIES TIMEOUT 1500)
    # NatronRenderer --upgrade-nodes upgrades the nodes of a project (its Groups included) to the latest major of their
    # plug-in, prints what changed, and saves the project to another file; without a file name, with -t, or with a
    # render option, it is refused (#3219). Seven runs of at most 130 s.
    add_test(NAME RendererUpgradeNodesTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_upgrade_nodes_test.py
                $<TARGET_FILE:NatronRenderer> "${NATRON_TESTS_OFX_PLUGIN_DIR}")
    set_tests_properties(RendererUpgradeNodesTest PROPERTIES TIMEOUT 960)
    # --cache-dir: the cache version of the folder is in the folder (written, compared, the caches restored or
    # cleared), never in the preferences (#2276)
    add_test(NAME RendererCacheDirTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_cache_dir_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererCacheDirTest PROPERTIES TIMEOUT 960)
    # a -t script presses a Write render button, or calls app.render(), with Python render callbacks (#1568)
    add_test(NAME RendererCallbacksTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_callbacks_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererCallbacksTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 660)
    # a parameter set by a render callback during an app.render() of NatronRenderer doesn't abort the render: the frames
    # that start after the change read the new value, and a change of the Write node itself is set when its render ends
    # (#2480). One run of a few seconds per mode of the script.
    add_test(NAME RendererValueChangeTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_value_change_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererValueChangeTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 420)
    # a Read whose file is missing ("On missing frame: Error") or whose filename is empty fails the render (exit status 1), instead of writing black (#1602, #1131)
    add_test(NAME RendererMissingReadTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_missing_read_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererMissingReadTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 660)
    # NatronRenderer removes the lock file of the project it loaded, also when its script raises or it has nothing to render (#2557),
    # and never writes the project, also when the load uses a newer version of a PyPlug of the project (#2566)
    add_test(NAME RendererLockFileTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_lock_file_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererLockFileTest PROPERTIES TIMEOUT 660)
    # NatronRenderer project.ntp -i Read <sequence> -w Write <file> <range>, on a project whose Read and Write have no file, renders the right frames (#864)
    add_test(NAME RendererCLReadWriteTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_cl_read_write_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererCLReadWriteTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 660)
    # NatronRenderer with multithreading off (--setting noRenderThreads=-1): app.render() returns once the frames are
    # written, a second render of the same Write node and a -w render of the saved project don't crash (#2019)
    add_test(NAME RendererNoThreadsTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_nothreads_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererNoThreadsTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
    # short version of the render soak test (#248): four NatronRenderer runs (several Write nodes, a sequential
    # plug-in, WriteFFmpeg, renders from Python, an abort and a restart) must not stall; longer soaks:
    # .github/workflows/render_soak.yml
    add_test(NAME RenderSoakTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_render_soak_test.py $<TARGET_FILE:NatronRenderer>
                --frames 60 --stall-timeout 120 --configs default,1thread,parallel2,lowram
                --ofx-path "${NATRON_TESTS_OFX_PLUGIN_DIR}")
    set_tests_properties(RenderSoakTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 900)
    # the soak script itself, without NatronRenderer: the backtraces that NatronRenderer prints on an abort (#2189)
    # are shown whole, and its watchdog doesn't take them for a stall
    add_test(NAME RenderSoakScriptTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/check_render_soak_script.py)
    set_tests_properties(RenderSoakScriptTest PROPERTIES TIMEOUT 120)
    # the same with multithreading off (noRenderThreads=-1, in which NatronRenderer crashed after a blocking render:
    # #2019, #2056), in a separate test so that a failure names it: the Python driver (renders from Python, an
    # abort and a restart) on both graphs. Not in --configs above: run N takes configuration N, and there are four
    # runs, so a fifth configuration would never run.
    add_test(NAME RenderSoakNoThreadsTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_render_soak_test.py $<TARGET_FILE:NatronRenderer>
                --frames 60 --stall-timeout 120 --configs nothreads --drivers python
                --ofx-path "${NATRON_TESTS_OFX_PLUGIN_DIR}")
    set_tests_properties(RenderSoakNoThreadsTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 600)
    # --setting options for the caches and threads, which run before the caches exist (#1571)
    add_test(NAME RendererSettingsTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_settings_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererSettingsTest PROPERTIES TIMEOUT 360)
    # a crash on a thread ends NatronRenderer by SIGSEGV after one report, without exit(), whose static destructors
    # crashed the other threads (Linux only: there only Natron has a SIGSEGV handler)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
        add_test(NAME RendererCrashStatusTest
            COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_crash_status_test.py $<TARGET_FILE:NatronRenderer>)
        set_tests_properties(RendererCrashStatusTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 360)
    endif()
    # preferences that select an OpenColorIO configuration that is not installed (blender, saved by Natron 2.5):
    # NatronRenderer prints one warning line at each start, not the full message of the user interface (#3165)
    add_test(NAME RendererOcioWarningTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_renderer_ocio_warning_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(RendererOcioWarningTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 660)
    # two PyPlugs with the same file name in the PyPlug search path: the hidden one is reported, and a project of
    # Natron 2.5 with it doesn't get the other one's script (#3004)
    add_test(NAME PyPlugSameFileNameTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_pyplug_same_file_name_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(PyPlugSameFileNameTest PROPERTIES TIMEOUT 660)
    # App.projectFileHasGuiData() and App.projectLoadedWithErrors() in NatronRenderer
    add_test(NAME ProjectLoadInfoTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_project_load_info_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(ProjectLoadInfoTest PROPERTIES TIMEOUT 360)
    # a project with missing plug-ins: the load fails, deletes the nodes or keeps placeholders, which save unchanged
    # (--missing-plugins, the missingPlugins argument of App.loadProject(), #2134, #2174)
    add_test(NAME MissingPluginsTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_missing_plugins_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(MissingPluginsTest PROPERTIES TIMEOUT 360)
    # NatronRenderer keeps the GUI data (node positions, sizes, colours, Viewers, window layout) of the projects it saves
    add_test(NAME ProjectGuiDataTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_project_gui_data_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(ProjectGuiDataTest PROPERTIES TIMEOUT 360)
    # the natron_convert_project module (tools/): text -> binary -> text and text -> python -> text with NatronRenderer -c, same nodes and values
    add_test(NAME ConvertProjectTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_convert_project_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(ConvertProjectTest PROPERTIES TIMEOUT 600)
    # App.saveProjectAsPython(), and loading its file with app.loadProject() and from the command line (#1669)
    add_test(NAME ProjectPythonTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_project_python_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(ProjectPythonTest PROPERTIES TIMEOUT 400)
    # a project saved as Python keeps everything the .ntp keeps: .ntp -> .py -> .ntp, on the built-in projects (#2001;
    # all of Natron-Tests: .github/workflows/project_python_roundtrip.yml), with the test plug-ins (the view params of
    # Tests/data/ViewParams-2.5.ntp). A step of these projects takes about a second: --timeout 60 stops a hung step,
    # and runs it again alone, well within the TIMEOUT of the whole test.
    add_test(NAME NtpPythonRoundTripTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_ntp_python_roundtrip_test.py $<TARGET_FILE:NatronRenderer>
                --ofx-path "${NATRON_TESTS_OFX_PLUGIN_DIR}" --timeout 60)
    set_tests_properties(NtpPythonRoundTripTest PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 300)
    # the test plug-ins are given to the built-in projects only: a project named on the command line (Natron-Tests')
    # loads without them, which are the newest ReadKrita and ReadPDF and read nothing (TestImageKRA lost the values that
    # ReadKrita reads from its file); Tests/data/ViewParams-2.5.ntp, which needs them, is then skipped (--timeout 60,
    # as above)
    add_test(NAME NtpPythonRoundTripTestPluginsOnlyBuiltin
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_ntp_python_roundtrip_test.py $<TARGET_FILE:NatronRenderer>
                ${CMAKE_SOURCE_DIR}/Tests/data/ViewParams-2.5.ntp --ofx-path "${NATRON_TESTS_OFX_PLUGIN_DIR}" --timeout 60)
    set_tests_properties(NtpPythonRoundTripTestPluginsOnlyBuiltin PROPERTIES PASS_REGULAR_EXPRESSION "SKIP: [^\n]*ViewParams-2\\.5\\.ntp" TIMEOUT 300)
endif()
if(Python3_Interpreter_FOUND)
    # NatronRenderer -t exits at the end of a stdin that is not a console (the null device, a pipe), with status 1
    # when its script raises an exception or doesn't exist
    add_test(NAME InterpreterStdinEofTest
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/gui/run_interpreter_stdin_eof_test.py $<TARGET_FILE:NatronRenderer>)
    set_tests_properties(InterpreterStdinEofTest PROPERTIES TIMEOUT 300)
endif()

# Not part of a normal install. The installer scripts install it separately
# (cmake --install <build> --component Tests) and run it from the bundled tree:
# in Natron.app/Contents/MacOS on macOS PORTABLE, in bin/ elsewhere.
install(TARGETS Tests DESTINATION "${NATRON_INSTALL_TESTSDIR}"
    COMPONENT Tests EXCLUDE_FROM_ALL)

# GUI tests (Tests/gui/test_*.py, see Documentation/source/devel/guitesting.rst): each script is run by
# "Natron --test script.py", which exits with 0 (pass), 77 (skipped, e.g. without OpenGL or without a
# plug-in that the test needs) or another status (fail). They need a display (Xvfb on Linux), and
# have the "gui" label: "ctest -L gui" runs only them, "ctest -LE gui" all the other tests; the
# interactive ones also have the "gui-interactive" label.
# The Natron target is defined later (App/), which generator expressions allow.
# They are skipped (77) without a display on Linux; -DNATRON_BUILD_GUI_TESTS=OFF does not register them (not to be confused with the environment variable NATRON_GUI_TESTS, which enables them in CI).
option(NATRON_BUILD_GUI_TESTS "register the GUI tests (Tests/gui/test_*.py, Natron --test) in ctest" ON)
if(NATRON_BUILD_GUI_TESTS)
    file(GLOB NatronGuiTests_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gui/test_*.py")
else()
    set(NatronGuiTests_SCRIPTS)
endif()
# Linux and BSD: the system's fontconfig configuration with grayscale antialiasing (Tests/gui/fonts-grayscale.conf):
# natroncontrast.py measures text at the core of its glyphs, which subpixel antialiasing tints (Ubuntu turns it on)
if(UNIX AND NOT APPLE)
    set(_natron_gui_test_fonts ";FONTCONFIG_FILE=${CMAKE_CURRENT_SOURCE_DIR}/gui/fonts-grayscale.conf")
else()
    set(_natron_gui_test_fonts "")
endif()
foreach(_natron_gui_test ${NatronGuiTests_SCRIPTS})
    get_filename_component(_natron_gui_test_name "${_natron_gui_test}" NAME_WE)
    string(REGEX REPLACE "^test_" "" _natron_gui_test_name "${_natron_gui_test_name}")
    set(_natron_gui_test_target "gui.${_natron_gui_test_name}")
    # the caches (images, OFX plug-ins) in the build tree, not in the user's cache directory, with their cache
    # version (#2276)
    add_test(NAME ${_natron_gui_test_target} COMMAND Natron --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/gui-tests-cache"
        --test "${_natron_gui_test}")
    # A test that needs the real focus or mouse calls NatronGuiTest.requireInteractive() (it is skipped
    # unless NATRON_TEST_INTERACTIVE=1) and has the line "# NatronGuiTest: interactive": label gui-interactive.
    # It runs with the real focus (NATRON_TEST_NO_FOCUS=0): NATRON_TEST_INTERACTIVE=1 already lets it take the
    # keyboard and mouse, and the synthetic focus of the other tests never activates a window.
    file(STRINGS "${_natron_gui_test}" _natron_gui_test_interactive REGEX "^# NatronGuiTest: interactive")
    if(_natron_gui_test_interactive)
        set(_natron_gui_test_labels "gui;gui-interactive")
        set(_natron_gui_test_focus ";NATRON_TEST_NO_FOCUS=0")
    else()
        set(_natron_gui_test_labels "gui")
        set(_natron_gui_test_focus "")
    endif()
    # A test that needs longer than the default 180 s has the line "# NatronGuiTest: timeout <seconds>", with the
    # reason next to it: the ctest timeout, and Natron's own (NATRON_TEST_TIMEOUT, 120 s by default) 30 s before it.
    # (reconfigured when the script changes, so that a new timeout line is read)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_natron_gui_test}")
    file(STRINGS "${_natron_gui_test}" _natron_gui_test_timeout REGEX "^# NatronGuiTest: timeout [0-9]+")
    set(_natron_gui_test_own_timeout "")
    if(_natron_gui_test_timeout)
        string(REGEX REPLACE "^# NatronGuiTest: timeout ([0-9]+).*" "\\1" _natron_gui_test_timeout "${_natron_gui_test_timeout}")
        if(_natron_gui_test_timeout LESS 60)
            message(FATAL_ERROR "${_natron_gui_test}: \"# NatronGuiTest: timeout ${_natron_gui_test_timeout}\" is below 60 seconds "
                "(Natron's own timeout is 30 seconds less)")
        endif()
        math(EXPR _natron_gui_test_own_timeout "${_natron_gui_test_timeout} - 30")
        set(_natron_gui_test_own_timeout ";NATRON_TEST_TIMEOUT=${_natron_gui_test_own_timeout}")
    else()
        set(_natron_gui_test_timeout 180)
    endif()
    # A test that needs an environment variable has the line "# NatronGuiTest: env <NAME>=<value>" (one per variable)
    file(STRINGS "${_natron_gui_test}" _natron_gui_test_env_lines REGEX "^# NatronGuiTest: env [A-Za-z_][A-Za-z0-9_]*=")
    set(_natron_gui_test_env "")
    foreach(_natron_gui_test_env_line ${_natron_gui_test_env_lines})
        string(REGEX REPLACE "^# NatronGuiTest: env " "" _natron_gui_test_env_line "${_natron_gui_test_env_line}")
        string(APPEND _natron_gui_test_env ";${_natron_gui_test_env_line}")
    endforeach()
    set_tests_properties(${_natron_gui_test_target} PROPERTIES
        LABELS "${_natron_gui_test_labels}"
        SKIP_RETURN_CODE 77
        TIMEOUT ${_natron_gui_test_timeout}
        # one Natron GUI at a time
        RESOURCE_LOCK NatronGui
        ENVIRONMENT "NATRON_TESTS_OFX_PLUGIN_BINARY=$<TARGET_FILE:NatronTestPlugin>${_natron_gui_test_own_timeout}${_natron_gui_test_focus}${_natron_gui_test_fonts}${_natron_gui_test_env}")
    # A test that measures a time ratio, which the tests running beside it could make fail, has the line
    # "# NatronGuiTest: serial": it runs alone (RUN_SERIAL), with the label perf, as TestsPerf
    file(STRINGS "${_natron_gui_test}" _natron_gui_test_serial REGEX "^# NatronGuiTest: serial")
    if(_natron_gui_test_serial)
        set_property(TEST ${_natron_gui_test_target} PROPERTY RUN_SERIAL TRUE)
        set_property(TEST ${_natron_gui_test_target} APPEND PROPERTY LABELS perf)
    endif()
    # the test plug-ins first, then the user's OFX_PLUGIN_PATH (e.g. openfx-misc for the Transform test)
    if(NOT CMAKE_VERSION VERSION_LESS 3.22)
        set_property(TEST ${_natron_gui_test_target} PROPERTY ENVIRONMENT_MODIFICATION
            "OFX_PLUGIN_PATH=path_list_prepend:${NATRON_TESTS_OFX_PLUGIN_DIR}")
    else()
        # the user's OFX_PLUGIN_PATH at configure time
        if(WIN32)
            set(_natron_gui_test_ofx_path "${NATRON_TESTS_OFX_PLUGIN_DIR}\\;$ENV{OFX_PLUGIN_PATH}")
        else()
            set(_natron_gui_test_ofx_path "${NATRON_TESTS_OFX_PLUGIN_DIR}:$ENV{OFX_PLUGIN_PATH}")
        endif()
        set_property(TEST ${_natron_gui_test_target} APPEND PROPERTY ENVIRONMENT
            "OFX_PLUGIN_PATH=${_natron_gui_test_ofx_path}")
    endif()
endforeach()
# the files of Natron 2.5 that test_callbacks_natron25_copies.py and test_preset_import_major.py load
if(TEST gui.callbacks_natron25_copies)
    set_property(TEST gui.callbacks_natron25_copies gui.preset_import_major APPEND PROPERTY ENVIRONMENT
        "NATRON_TEST_DATA=${CMAKE_CURRENT_SOURCE_DIR}/data")
endif()
# the PyPlug that test_pyplug_export_version.py exports (#1527), the one that test_graph_par_reformat.py
# creates with the Tab dialog, the one that test_paste_pyplug_inner_edits.py copies (#2541), the ones whose Roto
# nodes test_roto_pyplug_base_layer_removed.py empties (#2540), the one that test_paste_pyplug_log_wording.py and
# test_paste_pyplug_inner_expressions.py paste (#3029), the one with a secret page that test_page_secret_tab.py
# opens, the one with OpenColorIO nodes of test_load_report_ocio.py and test_pyplug_ocio_queued_values.py, the one
# whose script sets the values of test_pyplug_preview_script_values.py, and the toolset of test_graph_replace_node.py
if(TEST gui.pyplug_export_version)
    set_property(TEST gui.pyplug_export_version gui.graph_par_reformat gui.paste_pyplug_inner_edits
        gui.roto_pyplug_base_layer_removed gui.paste_pyplug_log_wording gui.paste_pyplug_inner_expressions
        gui.page_secret_tab gui.load_report_ocio gui.pyplug_ocio_queued_values gui.pyplug_preview_script_values
        gui.graph_replace_node
        APPEND PROPERTY ENVIRONMENT
        "NATRON_PLUGIN_PATH=${CMAKE_CURRENT_SOURCE_DIR}/data/pyplugs;PYTHONDONTWRITEBYTECODE=1")
endif()
# splitting a pane with an OpenGL view in it gives no OpenGL error: an incomplete framebuffer (Qt's warning),
# and in a Debug build glCheckError() and the glad debug callback (#2591)
if(TEST gui.panes_split_close)
    set_property(TEST gui.panes_split_close PROPERTY FAIL_REGULAR_EXPRESSION
        "Framebuffer incomplete" "GL_ERROR" "ERROR [0-9]+(\\([^)]*\\))? in gl")
endif()
# the bug report form whose fields "Report a bug..." of the About window fills in
if(TEST gui.about_window)
    set_property(TEST gui.about_window APPEND PROPERTY ENVIRONMENT
        "NATRON_TEST_BUG_FORM=${PROJECT_SOURCE_DIR}/.github/ISSUE_TEMPLATE/bug.yml")
endif()
# the initGui.py that registers a menu entry twice, for test_menu_command_twice.py
if(TEST gui.menu_command_twice)
    set_property(TEST gui.menu_command_twice APPEND PROPERTY ENVIRONMENT
        "NATRON_PLUGIN_PATH=${CMAKE_CURRENT_SOURCE_DIR}/data/menu_commands;PYTHONDONTWRITEBYTECODE=1")
endif()
# fails on the error that Python printed at each evaluation of a selected shape's parameter before #3141: the shape got
# a copy of the node's expression (0.25), which it ran as a function call
if(TEST gui.roto_selected_shapes_key_undo)
    set_property(TEST gui.roto_selected_shapes_key_undo PROPERTY FAIL_REGULAR_EXPRESSION
        "TypeError: 'float' object is not callable")
endif()

# Headless tests (Tests/gui/headless_*.py, see gui/natronheadless.py): "NatronRenderer -t script.py" runs each
# script, which exits with 0 (pass), 77 (skipped, e.g. without a plug-in that the test needs) or 1 (fail). The
# docstring of each script says what it checks. ctest test headless.<name> (label "headless") runs
# headless_<name>.py, with the caches (images, OFX plug-ins) in the build tree, not in the user's cache
# directory (#1569), given with --cache-dir so that their cache version is kept there, not in the user's preferences
# (#2276). --no-settings: the Natron settings are neither restored from the user's preferences nor saved in them (a
# test that adds a PyPlug path, run by an old Natron, saved it, #1271).
file(GLOB NatronHeadlessTests_SCRIPTS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/gui/headless_*.py")
foreach(_natron_headless_test ${NatronHeadlessTests_SCRIPTS})
    get_filename_component(_natron_headless_test_name "${_natron_headless_test}" NAME_WE)
    string(REGEX REPLACE "^headless_" "" _natron_headless_test_name "${_natron_headless_test_name}")
    set(_natron_headless_test_target "headless.${_natron_headless_test_name}")
    set(_natron_headless_test_args)
    set(_natron_headless_test_env)
    if(_natron_headless_test_name STREQUAL "roto_without_misc")
        # no OpenFX plug-in at all, so that it runs where openfx-misc is installed (NATRON_TEST_EXPECT_NO_OFX: an
        # openfx-misc plug-in found anyway fails the test instead of skipping it)
        set(_natron_headless_test_args --setting useStdOFXPluginsLocation=False --setting useBundledPlugins=False)
        set(_natron_headless_test_env "OFX_PLUGIN_PATH=" "NATRON_TEST_EXPECT_NO_OFX=1")
    endif()
    add_test(NAME ${_natron_headless_test_target} COMMAND NatronRenderer --no-settings ${_natron_headless_test_args}
        --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/headless-tests-cache/${_natron_headless_test_name}"
        -t "${_natron_headless_test}")
    set_tests_properties(${_natron_headless_test_target} PROPERTIES
        LABELS headless
        SKIP_RETURN_CODE 77
        TIMEOUT 120)
    if(_natron_headless_test_env)
        set_property(TEST ${_natron_headless_test_target} APPEND PROPERTY ENVIRONMENT ${_natron_headless_test_env})
    endif()
endforeach()
# thousands of nodes; several renders
set_tests_properties(headless.node_naming headless.layer_passthrough headless.writer_pass_through
    headless.read_special_paths PROPERTIES
    TIMEOUT 300)
# the UTF-8 mode of Python (see the script's docstring): under the C locale, as in a container or on a render farm
# without LANG (LC_ALL wins over LANG and LC_CTYPE), then three copies of the script that set PYTHONUTF8 to 1 (the
# user's locale), 0 and an invalid value (which Natron ignores, so that the mode is on under C).
set_property(TEST headless.python_utf8_c_locale APPEND PROPERTY ENVIRONMENT "LC_ALL=C")
foreach(_natron_utf8_case "forced;PYTHONUTF8=1" "off;LC_ALL=C;PYTHONUTF8=0" "invalid;LC_ALL=C;PYTHONUTF8=yes")
    list(POP_FRONT _natron_utf8_case _natron_utf8_name)
    add_test(NAME headless.python_utf8_${_natron_utf8_name} COMMAND NatronRenderer --no-settings
        --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/headless-tests-cache/python_utf8_${_natron_utf8_name}"
        -t "${CMAKE_CURRENT_SOURCE_DIR}/gui/headless_python_utf8_c_locale.py")
    set_tests_properties(headless.python_utf8_${_natron_utf8_name} PROPERTIES
        LABELS headless
        SKIP_RETURN_CODE 77
        TIMEOUT 120
        ENVIRONMENT "${_natron_utf8_case}")
endforeach()
# timed (the last quarter of the chain against the first one): run alone, as TestsPerf
set_tests_properties(headless.node_creation_linear PROPERTIES RUN_SERIAL TRUE LABELS "headless;perf")
# the PyPlugs of the tests
set_property(TEST headless.pyplug_rebound_app headless.unsaved_project_path headless.roto_pyplug_2_5 headless.pyplug_inner_values
    headless.roto_pyplug_2_5_expression
    headless.pyplug_ocio_config
    headless.connect_par_reformat headless.callbacks_natron25 headless.project_relative_paths
    headless.table_value_malformed
    APPEND PROPERTY ENVIRONMENT
    "NATRON_PLUGIN_PATH=${CMAKE_CURRENT_SOURCE_DIR}/data/pyplugs;PYTHONDONTWRITEBYTECODE=1")
# the test plug-ins (Tests/OfxTestPlugin), which they need instead of openfx-misc: they replace the user's
# OFX_PLUGIN_PATH, since they need nothing else
set_property(TEST headless.callback_names_only headless.gpu_api_order
    APPEND PROPERTY ENVIRONMENT "OFX_PLUGIN_PATH=${NATRON_TESTS_OFX_PLUGIN_DIR}")
# the same, with a built-in OCIO config, which has no folder: the project's own [OCIO] path is saved
add_test(NAME headless.project_relative_paths_builtin_ocio COMMAND NatronRenderer --no-settings
    --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/headless-tests-cache/project_relative_paths_builtin_ocio"
    -t "${CMAKE_CURRENT_SOURCE_DIR}/gui/headless_project_relative_paths.py")
set_tests_properties(headless.project_relative_paths_builtin_ocio PROPERTIES
    LABELS headless
    SKIP_RETURN_CODE 77
    TIMEOUT 120
    ENVIRONMENT "NATRON_PLUGIN_PATH=${CMAKE_CURRENT_SOURCE_DIR}/data/pyplugs;PYTHONDONTWRITEBYTECODE=1;OCIO=ocio://default;NATRON_TEST_OCIO_BUILTIN=1")
# a PyPlug given to NatronRenderer as its script, exported by Natron 2.5 or 2.6 (Tests/data/pyplug-script): the
# callbacks that it and its extension module set follow the rule of its exporter, as for an installed PyPlug (#3102);
# onload_pyplug_script_callbacks.py, run after it (--onload), checks them
foreach(_natron_pyplug_script_version 25 26)
    set(_natron_pyplug_script_test "headless.pyplug_script_callbacks_${_natron_pyplug_script_version}")
    set(_natron_pyplug_script_checker "${CMAKE_CURRENT_SOURCE_DIR}/gui/onload_pyplug_script_callbacks.py")
    set(_natron_pyplug_script "${CMAKE_CURRENT_SOURCE_DIR}/data/pyplug-script/NatronTestScriptCallbacks${_natron_pyplug_script_version}.py")
    add_test(NAME ${_natron_pyplug_script_test} COMMAND NatronRenderer --no-settings
        --cache-dir "${CMAKE_CURRENT_BINARY_DIR}/headless-tests-cache/pyplug_script_callbacks_${_natron_pyplug_script_version}"
        -l "${_natron_pyplug_script_checker}" -t "${_natron_pyplug_script}")
    # NatronRenderer ignores a missing --onload script: the test would check nothing
    set_tests_properties(${_natron_pyplug_script_test} PROPERTIES
        REQUIRED_FILES "${_natron_pyplug_script_checker};${_natron_pyplug_script}"
        LABELS headless
        SKIP_RETURN_CODE 77
        TIMEOUT 120
        ENVIRONMENT "NATRON_TEST_PYPLUG_SCRIPT=${_natron_pyplug_script_version};PYTHONDONTWRITEBYTECODE=1")
endforeach()
# a project saved by Natron 2.5.0 (Tests/data/Callbacks-2.5.ntp)
set_property(TEST headless.callbacks_natron25 headless.track_names_not_code headless.keyword_track_attributes APPEND PROPERTY ENVIRONMENT "NATRON_TEST_DATA=${CMAKE_CURRENT_SOURCE_DIR}/data")
# a project saved by Natron 2.5.0 (Tests/data/OcioRoles-2.5.ntp) under a configuration with the roles of Natron's default
# one: the role names of blender that it saved are replaced by their colorspaces
set_property(TEST headless.ocio_natron25_roles APPEND PROPERTY ENVIRONMENT "NATRON_TEST_DATA=${CMAKE_CURRENT_SOURCE_DIR}/data"
    "OCIO=${CMAKE_CURRENT_SOURCE_DIR}/data/ocio-natron25-roles/natron/config.ocio")
# a PyPlug whose file name is not a module name, in a directory whose name has an apostrophe (#2785), next to a
# __pycache__ directory
set(_natron_test_quoted_pyplugs "${CMAKE_CURRENT_BINARY_DIR}/pyplugs O'Brien")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/data/pyplug-file-name/natron-test-file-name.py"
    "${_natron_test_quoted_pyplugs}/natron-test-file-name.py" COPYONLY)
# a bytecode cache, which is not added to sys.path
file(MAKE_DIRECTORY "${_natron_test_quoted_pyplugs}/__pycache__")
set_property(TEST headless.pyplug_file_name APPEND PROPERTY ENVIRONMENT
    "NATRON_PLUGIN_PATH=${_natron_test_quoted_pyplugs}"
    "NATRON_TEST_QUOTED_PYPLUG_PATH=${_natron_test_quoted_pyplugs}"
    "PYTHONDONTWRITEBYTECODE=1")
# an init.py that adds a directory of PyPlugs with natron.appendToNatronPath() (#1271)
set_property(TEST headless.append_natron_path APPEND PROPERTY ENVIRONMENT
    "NATRON_PLUGIN_PATH=${CMAKE_CURRENT_SOURCE_DIR}/data/append-natron-path/init"
    "NATRON_TEST_APPENDED_PATH=${CMAKE_CURRENT_SOURCE_DIR}/data/append-natron-path/appended"
    "PYTHONDONTWRITEBYTECODE=1")
# The test renders Shadertoy (openfx-misc) with Natron's OpenGL rendering: with a software renderer only (Mesa's
# llvmpipe on the Linux CI runners), Natron offers OpenGL rendering only when allowed, otherwise the test skips (#2526)
set_property(TEST headless.destroy_gl_node_during_render APPEND PROPERTY ENVIRONMENT
    "NATRON_OPENGL_ALLOW_SOFTWARE_RENDERER=1")
# natron-python, which does not run Natron's Python initialization: a PySide call with an argument of
# the wrong type raises TypeError (#2127)
add_test(NAME natron_python.wrong_argument_type
    COMMAND NatronPython "${CMAKE_CURRENT_SOURCE_DIR}/gui/natron_python_wrong_argument_type.py"
        $<IF:$<BOOL:${NATRON_QT6}>,PySide6,PySide2>)
set_tests_properties(natron_python.wrong_argument_type PROPERTIES
    LABELS headless
    TIMEOUT 120)
