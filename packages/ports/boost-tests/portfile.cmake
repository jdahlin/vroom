# Every Boost library's own test suite (libs/NAME/test, and the sub-libraries' libs/NAME/SUB/test),
# built by v++ (the vcc build in $VCC_BUILD, default build/linux/src of the checkout) through b2, the
# build system Boost's tests are written for, and run.  b2 itself is built by v++ too.  A library
# with a failing test fails the install; nothing is installed but a stamp and the per-library counts.
# $VCC_BOOST_LIBS (a regular expression on the test directory, as "libs/(core|mp11)/test") narrows the
# run while bringing a library up; the b2 tree is kept between runs, so a rerun builds what changed.
vcpkg_download_distfile(ARCHIVE
    URLS "https://github.com/boostorg/boost/releases/download/boost-${VERSION}/boost-${VERSION}-b2-nodocs.tar.xz"
    FILENAME "boost-${VERSION}-b2-nodocs.tar.xz"
    SHA512 79e0a115d8ea4886a47b5a45e313828954cdd8c412976dea95e888b7695aa8aac6bd61fde0e6c56e981e69a6dd31bea0fafec6615bebe2a8d5752fae785d2480)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}")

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

file(GLOB test_dirs RELATIVE "${SOURCE_PATH}" "${SOURCE_PATH}/libs/*/test" "${SOURCE_PATH}/libs/*/*/test")
list(SORT test_dirs)
set(summary "")
set(failed "")
foreach(test_dir IN LISTS test_dirs)
    if(DEFINED ENV{VCC_BOOST_LIBS} AND NOT test_dir MATCHES "$ENV{VCC_BOOST_LIBS}")
        continue()
    endif()
    file(GLOB jamfile "${SOURCE_PATH}/${test_dir}/Jamfile*" "${SOURCE_PATH}/${test_dir}/build.jam")
    if(NOT jamfile)
        continue()
    endif()
    string(REPLACE "/" "-" log_name "${test_dir}")
    set(log "${CURRENT_BUILDTREES_DIR}/b2-${log_name}-${TARGET_TRIPLET}.log")
    execute_process(
        COMMAND "${dir}/b2" -j${VCPKG_CONCURRENCY} -k -l300 --hash "--user-config=${dir}/user-config.jam"
            "--build-dir=${dir}" toolset=clang-vcc cxxstd=20 variant=release link=static "${test_dir}"
        WORKING_DIRECTORY "${SOURCE_PATH}"
        OUTPUT_FILE "${log}" ERROR_FILE "${log}"
        RESULT_VARIABLE status)
    file(STRINGS "${log}" passed_lines REGEX "^\\*\\*passed\\*\\*")
    file(STRINGS "${log}" failed_lines REGEX "^\\.\\.\\.failed ")
    list(LENGTH passed_lines passed_count)
    list(LENGTH failed_lines failed_count)
    string(APPEND summary "${test_dir}\tpassed ${passed_count}\tfailed ${failed_count}\tb2 ${status}\n")
    message(STATUS "${test_dir}: passed ${passed_count}, failed ${failed_count}, b2 ${status}")
    if(NOT status EQUAL 0)
        list(APPEND failed "${test_dir}")
    endif()
endforeach()
file(WRITE "${CURRENT_BUILDTREES_DIR}/summary-${TARGET_TRIPLET}.tsv" "${summary}")
if(failed)
    list(JOIN failed " " failed)
    message(FATAL_ERROR "Boost tests failed in: ${failed}\n(logs: ${CURRENT_BUILDTREES_DIR}/b2-*-${TARGET_TRIPLET}.log)")
endif()
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "${summary}")
file(INSTALL "${SOURCE_PATH}/LICENSE_1_0.txt" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME copyright)
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
