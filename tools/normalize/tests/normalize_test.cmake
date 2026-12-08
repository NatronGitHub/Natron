# Run by the normalize_tool test (../CMakeLists.txt):
#   cmake -DNORMALIZE=... -DQT_MAJOR=... -DPYTHON=... -DNORMALIZE_PY=... -DINPUT=... -DEXPECTED=...
#         -DTREE=... -DWORK=... -P normalize_test.cmake
# 1. The C++ tool (NORMALIZE, built with Qt QT_MAJOR) and normalize.py (the Qt 5 rules) each run on a
#    scratch directory as on the source tree (recursion, suffix filter, sorted list); a CRLF line
#    checks that line endings are kept, and the errors give status 2.
# 2. tests/equivalence_test.py compares the two tools on a generated corpus (with a Qt 5 build) and
#    on the directories of Natron's own code in TREE, which .git-hooks/pre-commit defines.

function(run_normalize expected_status)
    execute_process(COMMAND ${TOOL} ${ARGN} RESULT_VARIABLE status OUTPUT_VARIABLE out ERROR_VARIABLE err)
    string(REPLACE "\r\n" "\n" out "${out}")
    if(NOT status EQUAL expected_status)
        message(FATAL_ERROR "${TOOL} ${ARGN}: status ${status} (expected ${expected_status})\n${out}${err}")
    endif()
    set(out "${out}" PARENT_SCOPE)
endfunction()

# The spelling cases that differ between Qt 5 and Qt 6: Qt 6 writes QVector<int> as QList<int>, which
# Qt 5 does not match, and ">>", which Qt 5 never writes. A Qt 6 build refuses both (status 2).
function(check_qt_spelling work qt_major name input qt5_output)
    file(WRITE ${work}/${name} "${input}")
    if(qt_major EQUAL 6)
        run_normalize(2 --modify ${work}/${name})
        set(want "${input}")
    else()
        run_normalize(0 --modify ${work}/${name})
        set(want "${qt5_output}")
    endif()
    file(READ ${work}/${name} got)
    if(NOT got STREQUAL want)
        message(FATAL_ERROR "${TOOL} (Qt ${qt_major}): --modify on ${name} gave '${got}'")
    endif()
endfunction()

# The checks of part 1, for the tool in TOOL, which follows the rules of Qt qt_major.
function(check_tool qt_major work)
    file(REMOVE_RECURSE ${work})
    file(MAKE_DIRECTORY ${work}/sub)
    file(READ ${INPUT} input)
    file(READ ${EXPECTED} expected)
    file(WRITE ${work}/a.cpp "${input}connect(a, SIGNAL( crlf(int) ), b, SLOT(f()));\r\n")
    file(WRITE ${work}/expected_a "${expected}connect(a, SIGNAL(crlf(int)), b, SLOT(f()));\r\n")
    file(WRITE ${work}/sub/b.h "connect(a, SIGNAL( g(const QString &) ), b, SLOT(f()));\n")
    # not a C++ file: left alone
    file(WRITE ${work}/c.txt "connect(a, SIGNAL( g(int) ), b, SLOT(f()));\n")

    run_normalize(1 ${work})
    if(NOT out STREQUAL "${work}/a.cpp\n${work}/sub/b.h\n")
        message(FATAL_ERROR "${TOOL}: check mode on ${work} listed:\n${out}")
    endif()

    run_normalize(0 --modify ${work})
    execute_process(COMMAND ${CMAKE_COMMAND} -E compare_files ${work}/a.cpp ${work}/expected_a RESULT_VARIABLE status)
    if(NOT status EQUAL 0)
        file(READ ${work}/a.cpp got)
        message(FATAL_ERROR "${TOOL}: --modify did not give ${EXPECTED} (plus the CRLF line); got:\n${got}")
    endif()
    file(READ ${work}/sub/b.h got)
    file(READ ${work}/c.txt untouched)
    if(NOT got STREQUAL "connect(a, SIGNAL(g(QString)), b, SLOT(f()));\n" OR
       NOT untouched STREQUAL "connect(a, SIGNAL( g(int) ), b, SLOT(f()));\n")
        message(FATAL_ERROR "${TOOL}: --modify on ${work}: sub/b.h is '${got}', c.txt is '${untouched}'")
    endif()

    run_normalize(0 ${work})
    if(NOT out STREQUAL "")
        message(FATAL_ERROR "${TOOL}: check mode after --modify listed:\n${out}")
    endif()

    run_normalize(2 ${work}/missing)
    check_qt_spelling(${work} ${qt_major} qvector.cpp "connect(a, SIGNAL(g(QVector<int> )), b, SLOT(f()));\n"
                                                      "connect(a, SIGNAL(g(QVector<int>)), b, SLOT(f()));\n")
    check_qt_spelling(${work} ${qt_major} rshift.cpp "connect(a, SIGNAL(h(QList<QList<int>>)), b, SLOT(f()));\n"
                                                     "connect(a, SIGNAL(h(QList<QList<int> >)), b, SLOT(f()));\n")
endfunction()

set(TOOL ${NORMALIZE})
check_tool(${QT_MAJOR} ${WORK}/cpp)
set(TOOL ${PYTHON} ${NORMALIZE_PY})
check_tool(5 ${WORK}/py)

# the directories of Natron's own code: SOURCE_DIRS="..." in the pre-commit hook
file(STRINGS ${TREE}/.git-hooks/pre-commit dirs REGEX "^SOURCE_DIRS=")
string(REGEX REPLACE "^SOURCE_DIRS=\"(.*)\"$" "\\1" dirs "${dirs}")
separate_arguments(dirs UNIX_COMMAND "${dirs}")
execute_process(COMMAND ${PYTHON} ${CMAKE_CURRENT_LIST_DIR}/equivalence_test.py
                    --cpp ${NORMALIZE} --py ${NORMALIZE_PY} --qt-major ${QT_MAJOR}
                    --work ${WORK}/equivalence --tree ${TREE} ${dirs}
                RESULT_VARIABLE status)
if(NOT status EQUAL 0)
    message(FATAL_ERROR "normalize.py and the C++ tool differ (status ${status})")
endif()
