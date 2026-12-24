# TestsOfxCacheDecline (Tests/CMakeLists.txt): a plug-in binary that the OFX plug-in cache lists with its plug-ins,
# and that declines the host (OfxSetHost returns kOfxStatFailed) when one of them is first used, makes the cache
# dirty after the scan (PluginCache::dirty()): Natron writes it again before it quits, with the binary listed with no
# plug-ins, so that the next scan doesn't load it. It checked dirty() only after the scan.
# 1. The Tests binary (TESTS) scans the plug-ins and writes the cache in WORK_DIR: the test binary
#    NatronTestPlugin.ofx.bundle is listed with its plug-ins.
# 2. With that cache (NATRON_TESTS_KEEP_OFX_CACHE) and NATRON_TEST_PLUGIN_DECLINE_HOST set, the tests of the test
#    plug-ins load the binary, which declines the host: they fail (not checked), and the cache must list the binary
#    with no plug-ins.
foreach(v TESTS WORK_DIR)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "OfxCacheDecline.cmake: ${v} is not set")
    endif()
endforeach()

file(REMOVE_RECURSE "${WORK_DIR}")
set(ENV{NATRON_DISK_CACHE_PATH} "")
set(ENV{NATRON_TESTS_CACHE_DIR} "${WORK_DIR}")
set(ENV{NATRON_TESTS_KEEP_OFX_CACHE} "")
set(ENV{NATRON_TEST_PLUGIN_DECLINE_HOST} "")

# the bundle of the test binary, with or without its plug-ins (one per line in the cache: see writePluginCache())
set(bundle_re "<binary [^\n]*NatronTestPlugin\\.ofx\\.bundle\"[^\n]*/>\n")

execute_process(COMMAND "${TESTS}" "--gtest_filter=ProcessHandler.RenderUsesTheCacheFolder"
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Tests failed (${rc}):\n${out}")
endif()
file(GLOB caches "${WORK_DIR}/OFXLoadCache/OFXCache_*.xml")
list(LENGTH caches ncaches)
if(NOT ncaches EQUAL 1)
    message(FATAL_ERROR "expected one OFX plug-in cache in ${WORK_DIR}/OFXLoadCache, found ${ncaches}")
endif()
file(READ "${caches}" cache)
if(NOT cache MATCHES "${bundle_re}  <plugin ")
    message(FATAL_ERROR "${caches} doesn't list NatronTestPlugin.ofx.bundle with its plug-ins")
endif()

set(ENV{NATRON_TESTS_KEEP_OFX_CACHE} "1")
set(ENV{NATRON_TEST_PLUGIN_DECLINE_HOST} "1")
execute_process(COMMAND "${TESTS}" "--gtest_filter=OfxTestPlugin*"
    RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
if(NOT rc MATCHES "^[0-9]+$")
    message(FATAL_ERROR "Tests crashed when the test binary declined the host (${rc}):\n${out}")
endif()
file(READ "${caches}" cache)
if(NOT cache MATCHES "${bundle_re}</bundle>")
    message(FATAL_ERROR "the binary that declined the host is still listed with its plug-ins in ${caches}: the cache was not written again before Natron quit")
endif()
message(STATUS "the OFX plug-in cache was written again, with the binary that declined the host listed with no plug-ins")
