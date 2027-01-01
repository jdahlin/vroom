# Every Boost library's own test suite (libs/NAME/test, and the sub-libraries' libs/NAME/SUB/test),
# built by v++ (the vcc build in $VCC_BUILD, default build/linux/src of the checkout) through b2, the
# build system Boost's tests are written for, and run.  b2 itself is built by v++ too.  A test that
# fails and is not in known-failures.txt fails the install, and so does one listed there that passes;
# nothing is installed but a stamp and the per-library counts.
# $VCC_BOOST_LIBS (a regular expression on the test directory, as "libs/(core|mp11)/test") narrows the
# run while bringing a library up; the b2 tree is kept between runs, so a rerun builds what changed.
#
# (the archive for cmake is the whole tree: the ones for b2 have neither the libraries' include
# directories nor the examples in their documentation, which some of the tests read)
vcpkg_download_distfile(ARCHIVE
    URLS "https://github.com/boostorg/boost/releases/download/boost-${VERSION}/boost-${VERSION}-cmake.tar.xz"
    FILENAME "boost-${VERSION}-cmake.tar.xz"
    SHA512 0e292ac237b5ae52cff6755c67faaae38c76084d771aeda8f1e858c3f8a0f956b0296201a515277c9efa923271646d6ca9037395d1887085f375f8829e3df076)
# (Boost.Config knows each standard library by name: the patch tells it of vroom's own, -stdlib=vroom, and changes nothing
# for the others)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}" PATCHES vroom-library.patch)

if(DEFINED ENV{VCC_BUILD})
    set(vcc_bin "$ENV{VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()
set(BOOST_CXX "${vcc_bin}/v++")

set(dir "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(MAKE_DIRECTORY "${dir}")
# (the engine stays with the b2 tree: vcpkg extracts the sources anew for each install)
if(NOT EXISTS "${dir}/b2")
    vcpkg_execute_required_process(
        COMMAND "${SOURCE_PATH}/tools/build/src/engine/build.sh" clang "--cxx=${BOOST_CXX}"
        WORKING_DIRECTORY "${SOURCE_PATH}/tools/build/src/engine"
        LOGNAME "b2-engine-${TARGET_TRIPLET}")
    file(COPY "${SOURCE_PATH}/tools/build/src/engine/b2" DESTINATION "${dir}")
endif()
file(WRITE "${dir}/user-config.jam" "using clang : vcc : \"${BOOST_CXX}\" ;\n")
# boost/: links to the libraries' own headers
vcpkg_execute_required_process(
    COMMAND "${dir}/b2" -d0 "--user-config=${dir}/user-config.jam" "--build-dir=${dir}" headers
    WORKING_DIRECTORY "${SOURCE_PATH}"
    LOGNAME "b2-headers-${TARGET_TRIPLET}")
# (exception, leaf and msm test with it; the other installed ports' headers are not Boost's to find)
file(MAKE_DIRECTORY "${dir}/include")
file(CREATE_LINK "${CURRENT_INSTALLED_DIR}/include/nlohmann" "${dir}/include/nlohmann" SYMBOLIC)

file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/known-failures.txt" known_failures REGEX "^[^# ]")
# (those of one architecture)
if(EXISTS "${CMAKE_CURRENT_LIST_DIR}/known-failures-${VCPKG_TARGET_ARCHITECTURE}.txt")
    file(STRINGS "${CMAKE_CURRENT_LIST_DIR}/known-failures-${VCPKG_TARGET_ARCHITECTURE}.txt" architecture_failures
        REGEX "^[^# ]")
    list(APPEND known_failures ${architecture_failures})
endif()
set(may_pass ${known_failures})
list(FILTER may_pass INCLUDE REGEX "^[?] ")
list(TRANSFORM may_pass REPLACE "^[?] " "")
list(TRANSFORM known_failures REPLACE "^[?] " "")

file(GLOB test_dirs RELATIVE "${SOURCE_PATH}" "${SOURCE_PATH}/libs/*/test" "${SOURCE_PATH}/libs/*/*/test")
list(SORT test_dirs)
set(summary "")
set(unexpected "")
foreach(test_dir IN LISTS test_dirs)
    if(DEFINED ENV{VCC_BOOST_LIBS} AND NOT test_dir MATCHES "$ENV{VCC_BOOST_LIBS}")
        continue()
    endif()
    # (needs an MPI installation, which the triplets have not)
    if(test_dir STREQUAL "libs/graph_parallel/test")
        continue()
    endif()
    file(GLOB jamfile "${SOURCE_PATH}/${test_dir}/Jamfile*" "${SOURCE_PATH}/${test_dir}/build.jam")
    if(NOT jamfile)
        continue()
    endif()
    string(REPLACE "/" "-" log_name "${test_dir}")
    set(log "${CURRENT_BUILDTREES_DIR}/b2-${log_name}-${TARGET_TRIPLET}.log")
    set(from "${SOURCE_PATH}")
    set(target "${test_dir}")
    set(settings link=static)
    if(test_dir STREQUAL "libs/dll/test")
        # (its own tests choose what is static)
        set(settings "")
    elseif(test_dir STREQUAL "libs/graph/test")
        # (one opens its .dot files by names relative to its directory)
        set(from "${SOURCE_PATH}/${test_dir}")
        set(target "")
    elseif(test_dir STREQUAL "libs/statechart/test")
        # (one shares what its templates define with a library of its own: not hidden)
        list(APPEND settings visibility=global)
    endif()
    execute_process(
        COMMAND "${dir}/b2" -j${VCPKG_CONCURRENCY} -k -l300 --hash "--user-config=${dir}/user-config.jam"
            "--build-dir=${dir}" toolset=clang-vcc cxxstd=20 variant=release ${settings}
            "include=${dir}/include" ${target}
        WORKING_DIRECTORY "${from}"
        OUTPUT_FILE "${log}" ERROR_FILE "${log}"
        RESULT_VARIABLE status)
    file(STRINGS "${log}" passed_lines REGEX "^\\*\\*passed\\*\\*")
    file(STRINGS "${log}" failed_lines REGEX "^\\.\\.\\.failed [^ ]+ [^ ]*\\.\\.\\.$")
    list(LENGTH passed_lines passed_count)
    # each failure by its test: libs/NAME/test/PATH/TEST
    set(failures "")
    foreach(line IN LISTS failed_lines)
        string(REGEX REPLACE "^.*/bin\\.v2/(libs/[^ ]*)\\.test/.*$" "\\1" failure "${line}")
        list(APPEND failures "${failure}")
    endforeach()
    list(REMOVE_DUPLICATES failures)
    list(LENGTH failures failed_count)
    set(known_count 0)
    foreach(failure IN LISTS failures)
        if("${failure}" IN_LIST known_failures)
            math(EXPR known_count "${known_count} + 1")
        else()
            list(APPEND unexpected "${failure} (fails)")
        endif()
    endforeach()
    foreach(known IN LISTS known_failures)
        string(FIND "${known}" "${test_dir}/" at)
        if(at EQUAL 0 AND NOT known IN_LIST failures AND NOT known IN_LIST may_pass)
            list(APPEND unexpected "${known} (passes, or is gone: remove it from known-failures.txt)")
        endif()
    endforeach()
    # (b2 stopped before it built what it was asked for)
    if(NOT status EQUAL 0 AND NOT failures)
        list(APPEND unexpected "${test_dir} (b2: ${status})")
    endif()
    set(counts "passed ${passed_count}, failed ${failed_count} (known ${known_count})")
    string(APPEND summary "${test_dir}\t${counts}\n")
    message(STATUS "${test_dir}: ${counts}")
endforeach()
file(WRITE "${CURRENT_BUILDTREES_DIR}/summary-${TARGET_TRIPLET}.tsv" "${summary}")
if(unexpected)
    list(JOIN unexpected "\n  " unexpected)
    message(FATAL_ERROR "Boost's tests:\n  ${unexpected}\n(logs: ${CURRENT_BUILDTREES_DIR}/b2-*-${TARGET_TRIPLET}.log)")
endif()
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "${summary}")
file(INSTALL "${SOURCE_PATH}/LICENSE_1_0.txt" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME copyright)
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
