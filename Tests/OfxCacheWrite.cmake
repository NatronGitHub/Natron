# TestsOfxCacheWrite (Tests/CMakeLists.txt): the OFX plug-in cache is written without a temporary folder, and a cache
# that can't be written is reported. It was written to a temporary file first, whose creation was not checked: without
# a writable TMPDIR, the cache was silently not written, and every launch scanned all the plug-ins again.
# 1. The temporary folder (TMPDIR, TMP and TEMP) is a file, where no one can create files, root included (a missing
#    folder makes QDir::tempPath() empty, and root can create the files at the root of the file system): the Tests
#    binary (TESTS) scans the plug-ins and writes the cache in WORK_DIR/tmpdir/OFXLoadCache.
# 2. The cache file is a folder (WORK_DIR/unwritable/OFXLoadCache/<the name of the cache of 1>/): the Tests binary
#    still passes, and reports that it can't write the cache.
foreach(v TESTS WORK_DIR)
    if(NOT DEFINED ${v})
        message(FATAL_ERROR "OfxCacheWrite.cmake: ${v} is not set")
    endif()
endforeach()

# a cheap test: the scan and the cache write happen at startup
set(filter "--gtest_filter=ProcessHandler.RenderUsesTheCacheFolder")
file(REMOVE_RECURSE "${WORK_DIR}")
file(MAKE_DIRECTORY "${WORK_DIR}")
set(ENV{NATRON_DISK_CACHE_PATH} "")
set(ENV{NATRON_TESTS_KEEP_OFX_CACHE} "")

# the temporary folder: TMPDIR on Unix, TMP and TEMP on Windows (GetTempPath())
file(WRITE "${WORK_DIR}/not-a-folder" "")
foreach(v TMPDIR TMP TEMP)
    set(saved_${v} "$ENV{${v}}")
    set(ENV{${v}} "${WORK_DIR}/not-a-folder")
endforeach()
set(ENV{NATRON_TESTS_CACHE_DIR} "${WORK_DIR}/tmpdir")
execute_process(COMMAND "${TESTS}" "${filter}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
foreach(v TMPDIR TMP TEMP)
    set(ENV{${v}} "${saved_${v}}")
endforeach()
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Tests failed without a temporary folder (${rc}):\n${out}")
endif()
file(GLOB caches "${WORK_DIR}/tmpdir/OFXLoadCache/OFXCache_*.xml")
list(LENGTH caches ncaches)
if(NOT ncaches EQUAL 1)
    message(FATAL_ERROR "without a temporary folder, the OFX plug-in cache was not written: expected one in ${WORK_DIR}/tmpdir/OFXLoadCache, found ${ncaches}:\n${out}")
endif()
file(READ "${caches}" cache)
string(FIND "${cache}" "<plugin " pos)
if(pos EQUAL -1)
    message(FATAL_ERROR "${caches} lists no plug-in")
endif()
get_filename_component(name "${caches}" NAME)

file(MAKE_DIRECTORY "${WORK_DIR}/unwritable/OFXLoadCache/${name}")
set(ENV{NATRON_TESTS_CACHE_DIR} "${WORK_DIR}/unwritable")
# else the Tests binary clears the OFX plug-in cache folder at startup (--clear-openfx-cache), the folder of 2 included
set(ENV{NATRON_TESTS_KEEP_OFX_CACHE} "1")
execute_process(COMMAND "${TESTS}" "${filter}" RESULT_VARIABLE rc OUTPUT_VARIABLE out ERROR_VARIABLE out)
set(ENV{NATRON_TESTS_KEEP_OFX_CACHE} "")
if(NOT rc EQUAL 0)
    message(FATAL_ERROR "Tests failed with an OFX plug-in cache that can't be written (${rc}):\n${out}")
endif()
string(FIND "${out}" "Cannot write the OpenFX plug-ins cache" pos)
if(pos EQUAL -1)
    message(FATAL_ERROR "an OFX plug-in cache that can't be written was not reported:\n${out}")
endif()
message(STATUS "the OFX plug-in cache was written without a temporary folder, and a cache that can't be written was reported")
