# The library's own test suite, built by the triplet's compiler (v++ in *-vcc, clang in the stock triplet) and run;
# a failing test fails the install.  Nothing is installed but a stamp.
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO nlohmann/json
    REF v${VERSION}
    SHA512 6cc1e86261f8fac21cc17a33da3b6b3c3cd5c116755651642af3c9e99bb3538fd42c1bd50397a77c8fb6821bc62d90e6b91bcdde77a78f58f2416c62fc53b97d
    HEAD_REF develop
)
vcpkg_from_github(
    OUT_SOURCE_PATH TEST_DATA
    REPO nlohmann/json_test_data
    REF v3.1.0
    SHA512 db6c411b37f2154f5dd1ed90f4e8fa0907f4a736cd0ff79943bcacf9da422285ff142bb6a7dc6022b236090083166ac1ab197be3f480d8dc50b26a91a9477821
)
vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DJSON_BuildTests=ON
        -DJSON_CI=OFF
        -DJSON_TestDataDirectory=${TEST_DATA}
        -DJSON_Install=OFF
        -DCMAKE_CXX_STANDARD=17
    DISABLE_PARALLEL_CONFIGURE
)
vcpkg_cmake_build()
vcpkg_execute_required_process(
    COMMAND ${CMAKE_COMMAND} -E env ctest -j${VCPKG_CONCURRENCY} --output-on-failure -E "cmake_|download_test_data"
    WORKING_DIRECTORY "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel"
    LOGNAME "ctest-${TARGET_TRIPLET}")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "tests of ${PORT} ${VERSION} passed with ${TARGET_TRIPLET}\n")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/copyright" "MIT, see nlohmann/json's LICENSE.MIT\n")
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
