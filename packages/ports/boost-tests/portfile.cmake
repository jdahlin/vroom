# Every Boost library's own test suite (libs/NAME/test, and the sub-libraries' libs/NAME/SUB/test),
# built by v++ (the vcc build in VCC_BUILD, default build/linux/src of the checkout) through b2, the
# build system Boost's tests are written for, and run.  b2 itself is built by v++ too.  A test that
# fails fails the install, after all the libraries have run.  Those that clang fails in the same way are left out, or
# corrected where it takes a line, by fail-with-clang-too.patch, which says why at each; one that only v++ fails stays.
# Nothing is installed but a stamp and the per-library counts.
# VCC_BOOST_LIBS (a regular expression on the test directory, as "libs/(core|mp11)/test"; vcpkg's --x-cmake-args=-DVCC_BOOST_LIBS=...) narrows the
# run while bringing a library up; the b2 tree is kept between runs, so a rerun builds what changed.
#
# The source is a commit of Boost's `develop` branch, not a release: the tests are here to find errors of v++, and what
# is an error of Boost's own is fixed there first.  The commit names the one of each library (a submodule), so it is
# pinned as a release is; to go on to a newer one, change REVISION and the date in vcpkg.json.
set(REVISION d2f657731697c42db50de9fc7208d51cb123b011)
vcpkg_find_acquire_program(GIT)
# (kept between installs, as the b2 tree: it is complete when the stamp is there)
# (Boost.Config knows each standard library by name: the first patch tells it of vroom's own, -stdlib=vroom, and changes
# nothing for the others)
set(source_id "${REVISION}")
foreach(patch IN ITEMS vroom-library fail-with-clang-too)
    file(SHA256 "${CMAKE_CURRENT_LIST_DIR}/${patch}.patch" patch_hash)
    string(APPEND source_id "${patch_hash}")
endforeach()
string(SHA256 source_id "${source_id}")
string(SUBSTRING "${source_id}" 0 12 source_id)
set(SOURCE_PATH "${CURRENT_BUILDTREES_DIR}/develop-${source_id}")
if(NOT EXISTS "${SOURCE_PATH}/vroom-complete")
    file(REMOVE_RECURSE "${SOURCE_PATH}")
    file(MAKE_DIRECTORY "${SOURCE_PATH}")
    foreach(step IN ITEMS
            "init -q"
            "fetch -q --depth 1 https://github.com/boostorg/boost.git ${REVISION}"
            "checkout -q FETCH_HEAD"
            # (the submodules' URLs are relative to the remote's)
            "remote add origin https://github.com/boostorg/boost.git"
            "submodule update -q --init --depth 1 --jobs 8"
            "apply --whitespace=nowarn ${CMAKE_CURRENT_LIST_DIR}/vroom-library.patch"
            "apply --whitespace=nowarn ${CMAKE_CURRENT_LIST_DIR}/fail-with-clang-too.patch")
        separate_arguments(step)
        list(GET step 0 name)
        vcpkg_execute_required_process(
            COMMAND "${GIT}" ${step}
            WORKING_DIRECTORY "${SOURCE_PATH}"
            LOGNAME "git-${name}-${TARGET_TRIPLET}")
    endforeach()
    file(TOUCH "${SOURCE_PATH}/vroom-complete")
endif()

if(VCC_BUILD)
    set(vcc_bin "${VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()
set(BOOST_CXX "${vcc_bin}/v++")

set(dir "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(MAKE_DIRECTORY "${dir}")
# (the engine stays with the b2 tree)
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

file(GLOB test_dirs RELATIVE "${SOURCE_PATH}" "${SOURCE_PATH}/libs/*/test" "${SOURCE_PATH}/libs/*/*/test")
list(SORT test_dirs)
set(summary "")
set(all_failures "")
foreach(test_dir IN LISTS test_dirs)
    if(VCC_BOOST_LIBS AND NOT test_dir MATCHES "${VCC_BOOST_LIBS}")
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
    list(APPEND all_failures ${failures})
    # (b2 stopped before it built what it was asked for)
    if(NOT status EQUAL 0 AND NOT failures)
        list(APPEND all_failures "${test_dir} (b2: ${status})")
    endif()
    set(counts "passed ${passed_count}, failed ${failed_count}")
    string(APPEND summary "${test_dir}: ${counts}\n")
    message(STATUS "${test_dir}: ${counts}")
endforeach()
file(WRITE "${CURRENT_BUILDTREES_DIR}/summary-${TARGET_TRIPLET}.txt" "${summary}")
if(all_failures)
    list(JOIN all_failures "\n  " all_failures)
    message(FATAL_ERROR "Boost's tests that fail:\n  ${all_failures}\n(logs: ${CURRENT_BUILDTREES_DIR}/b2-*-${TARGET_TRIPLET}.log)")
endif()
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "${summary}")
file(INSTALL "${SOURCE_PATH}/LICENSE_1_0.txt" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME copyright)
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
