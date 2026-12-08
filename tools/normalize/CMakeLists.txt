# normalize: checks (or fixes, with --modify) that the SIGNAL()/SLOT() strings of Natron's own code
# are normalized. The CI and the pre-commit hook run normalize.py (the Qt 5 rules by default, Qt 6's
# with --qt=6; standard Python); this C++ tool, which calls Qt's own
# QMetaObject::normalizedSignature(), is the reference it is tested against, with the rules of
# the Qt it is built with. Built with the tests and never installed (README.md).
add_executable(normalize main.cpp)
target_link_libraries(normalize PRIVATE Qt${QT_VERSION_MAJOR}::Core)
if(WIN32 AND NOT MSVC)
    # The top-level -municode link option makes MinGW look for wmain or wWinMain; this console
    # tool has a plain main() (QCoreApplication::arguments() reads the command line itself)
    get_target_property(normalize_link_options normalize LINK_OPTIONS)
    if(normalize_link_options)
        list(REMOVE_ITEM normalize_link_options -municode)
        set_target_properties(normalize PROPERTIES LINK_OPTIONS "${normalize_link_options}")
    endif()
endif()

# Both tools on a scratch directory (the files listed, --modify, line endings, exit statuses), then
# normalize.py --qt=QT_VERSION_MAJOR against the C++ tool on a generated corpus and on the source
# tree.
add_test(NAME normalize_tool
    COMMAND ${CMAKE_COMMAND}
        -DNORMALIZE=$<TARGET_FILE:normalize>
        -DQT_MAJOR=${QT_VERSION_MAJOR}
        -DPYTHON=${Python3_EXECUTABLE}
        -DNORMALIZE_PY=${CMAKE_CURRENT_SOURCE_DIR}/normalize.py
        -DINPUT=${CMAKE_CURRENT_SOURCE_DIR}/tests/unnormalized.txt
        -DEXPECTED=${CMAKE_CURRENT_SOURCE_DIR}/tests/normalized.txt
        -DTREE=${PROJECT_SOURCE_DIR}
        -DWORK=${CMAKE_CURRENT_BINARY_DIR}/normalize_tool_test
        -P ${CMAKE_CURRENT_SOURCE_DIR}/tests/normalize_test.cmake)
