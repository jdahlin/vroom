# JavaScriptCore through WebKit's CMake build, PORT=JSCOnly.  The WPE release archive is the whole
# engine without the test suites (the git repository is several GB).  The install runs the jsc shell.
set(VCPKG_BUILD_TYPE release)
vcpkg_download_distfile(ARCHIVE
    URLS "https://wpewebkit.org/releases/wpewebkit-${VERSION}.tar.xz"
    FILENAME "wpewebkit-${VERSION}.tar.xz"
    SHA512 28435f8061c56c9d4e6f55237dfa768c8ed84290c3690d423acf5f6c4d30d472cf8ff7af466f45e824d0f8f6505925d0c459581429cdce08aa621607d571889c)
# the patch: a template defined in one source file that another one uses ([temp.pre]/10)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}" PATCHES instantiate-emit-shuffle.patch)
# WebKit's FindICU.cmake only calls CMake's (but on Apple); nested, vcpkg's wrapper for ICU loses the library paths
file(REMOVE "${SOURCE_PATH}/Source/cmake/FindICU.cmake")
vcpkg_find_acquire_program(PYTHON3)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DPORT=JSCOnly
        -DDEVELOPER_MODE=OFF
        -DENABLE_STATIC_JSC=ON
        -DENABLE_API_TESTS=OFF
        # clang's header maps: the script that writes them is not in the release archive
        -DUSE_HEADER_MAPS=OFF
        # (WebKit's check for it compiles as C++17, where vcc does not take all of libstdc++'s <atomic> yet)
        -DATOMICS_REQUIRE_LIBATOMIC=ON
        "-DRuby_EXECUTABLE=${CURRENT_HOST_INSTALLED_DIR}/tools/ruby/bin/ruby"
        "-DPython_EXECUTABLE=${PYTHON3}"
)
vcpkg_cmake_build(TARGET jsc)
set(jsc "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel/bin/jsc")
vcpkg_execute_required_process(
    COMMAND "${jsc}" -e "print([1, 2, 3].map(x => x * 14).join())"
    WORKING_DIRECTORY "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel"
    LOGNAME "run-${TARGET_TRIPLET}")
file(INSTALL "${jsc}" DESTINATION "${CURRENT_PACKAGES_DIR}/tools/${PORT}" USE_SOURCE_PERMISSIONS)
file(INSTALL "${SOURCE_PATH}/Source/JavaScriptCore/COPYING.LIB" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME copyright)
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
set(VCPKG_POLICY_MISMATCHED_NUMBER_OF_BINARIES enabled)
