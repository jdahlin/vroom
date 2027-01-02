# WebKit's WPE port from the release archive that webkit-jsc uses, with the headless platform alone and
# without the features that need libraries vcpkg has no port of.
set(VCPKG_BUILD_TYPE release)
vcpkg_download_distfile(ARCHIVE
    URLS "https://wpewebkit.org/releases/wpewebkit-${VERSION}.tar.xz"
    FILENAME "wpewebkit-${VERSION}.tar.xz"
    SHA512 28435f8061c56c9d4e6f55237dfa768c8ed84290c3690d423acf5f6c4d30d472cf8ff7af466f45e824d0f8f6505925d0c459581429cdce08aa621607d571889c)
# GLib and libsoup have to be shared: a client and the engine use one set of their types
if(NOT EXISTS "${CURRENT_INSTALLED_DIR}/lib/libglib-2.0.so" OR NOT EXISTS "${CURRENT_INSTALLED_DIR}/lib/libsoup-3.0.so")
    message(FATAL_ERROR "${PORT} needs shared glib and libsoup: set VCPKG_LIBRARY_LINKAGE to dynamic for them in the triplet")
endif()
# the patches: a DRM format used without libdrm; where the engine finds its processes, which vcpkg moves after the
# build; a template defined in one source file that another one uses ([temp.pre]/10); what a static libwebp needs; the
# order of generated headers and the precompiled headers that include them
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}" PATCHES
    buffer-format-without-libdrm.patch installed-process-directory.patch instantiate-emit-shuffle.patch
    instantiate-put-direct.patch
    static-libwebp-dependencies.patch generated-headers-before-subtargets.patch)
file(REMOVE "${SOURCE_PATH}/Source/cmake/FindICU.cmake")
vcpkg_find_acquire_program(PYTHON3)
vcpkg_find_acquire_program(PKGCONFIG)
# (the build runs gdbus-codegen and glib-mkenums by their names alone)
vcpkg_add_to_path("${CURRENT_HOST_INSTALLED_DIR}/tools/glib")

# (it configures a project of its own in the build directory, so before this one)
vcpkg_cmake_get_vars(vars)
include("${vars}")

vcpkg_check_features(OUT_FEATURE_OPTIONS features FEATURES
    minibrowser ENABLE_MINIBROWSER
    minibrowser ENABLE_WEBDRIVER)
vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        ${features}
        -DPORT=WPE
        -DDEVELOPER_MODE=OFF
        -DUSE_HEADER_MAPS=OFF
        # (WebKit's check for it compiles as C++17, where vcc does not take all of libstdc++'s <atomic> yet)
        -DATOMICS_REQUIRE_LIBATOMIC=ON
        -DENABLE_API_TESTS=OFF
        -DENABLE_BUBBLEWRAP_SANDBOX=OFF
        -DENABLE_DOCUMENTATION=OFF
        -DENABLE_GAMEPAD=OFF
        -DENABLE_GPU_PROCESS=OFF
        -DENABLE_INTROSPECTION=OFF
        -DENABLE_JOURNALD_LOG=OFF
        -DENABLE_SPEECH_SYNTHESIS=OFF
        -DENABLE_SPELLCHECK=OFF
        -DENABLE_VIDEO=OFF
        -DENABLE_WEB_AUDIO=OFF
        -DENABLE_WEB_CODECS=OFF
        -DENABLE_MEDIA_STREAM=OFF
        -DENABLE_MEDIA_RECORDER=OFF
        -DENABLE_WPE_LEGACY_API=OFF
        -DENABLE_WPE_PLATFORM_DRM=OFF
        -DENABLE_WPE_PLATFORM_WAYLAND=OFF
        -DENABLE_XSLT=OFF
        -DUSE_ATK=OFF
        -DUSE_AVIF=OFF
        -DUSE_GBM=OFF
        -DUSE_GSTREAMER=OFF
        -DUSE_JPEGXL=OFF
        -DUSE_LCMS=OFF
        -DUSE_LIBBACKTRACE=OFF
        -DUSE_LIBDRM=OFF
        -DUSE_LIBHYPHEN=OFF
        -DUSE_SYSTEM_SYSPROF_CAPTURE=OFF
        -DUSE_SYSPROF_CAPTURE=OFF
        -DUSE_SYSTEM_UNIFDEF=OFF
        -DUSE_WOFF2=OFF
        "-DINSTALLED_DIR=${CURRENT_INSTALLED_DIR}"
        "-DLIBEXEC_INSTALL_DIR=${CURRENT_PACKAGES_DIR}/tools/${PORT}"
        "-DGPERF_EXECUTABLE=${CURRENT_HOST_INSTALLED_DIR}/tools/gperf/gperf"
        "-DPKG_CONFIG_EXECUTABLE=${PKGCONFIG}"
        "-DRuby_EXECUTABLE=${CURRENT_HOST_INSTALLED_DIR}/tools/ruby/bin/ruby"
        "-DPython_EXECUTABLE=${PYTHON3}"
)
vcpkg_cmake_install()
if("minibrowser" IN_LIST FEATURES)
    vcpkg_copy_tools(TOOL_NAMES WPEWebDriver AUTO_CLEAN)
endif()
vcpkg_fixup_pkgconfig()

# the test: a program loads a page in a headless view and checks its title and pixels
set(run "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-run")
file(MAKE_DIRECTORY "${run}")
set(ENV{PKG_CONFIG_PATH} "${CURRENT_PACKAGES_DIR}/lib/pkgconfig:${CURRENT_INSTALLED_DIR}/lib/pkgconfig")
execute_process(COMMAND "${PKGCONFIG}" --cflags --libs wpe-webkit-2.0 wpe-platform-headless-2.0
    OUTPUT_VARIABLE flags OUTPUT_STRIP_TRAILING_WHITESPACE COMMAND_ERROR_IS_FATAL ANY)
separate_arguments(flags UNIX_COMMAND "${flags}")
vcpkg_execute_required_process(
    COMMAND "${VCPKG_DETECTED_CMAKE_C_COMPILER}" "${CMAKE_CURRENT_LIST_DIR}/headless-page.c" -o "${run}/headless-page" ${flags}
    WORKING_DIRECTORY "${run}" LOGNAME "build-page-${TARGET_TRIPLET}")
vcpkg_execute_required_process(
    COMMAND "${CMAKE_COMMAND}" -E env "WEBKIT_EXEC_PATH=${CURRENT_PACKAGES_DIR}/tools/${PORT}"
        "LD_LIBRARY_PATH=${CURRENT_PACKAGES_DIR}/lib:${CURRENT_INSTALLED_DIR}/lib" "${run}/headless-page"
    WORKING_DIRECTORY "${run}" LOGNAME "run-page-${TARGET_TRIPLET}")

file(INSTALL "${SOURCE_PATH}/Source/WebCore/LICENSE-LGPL-2.1" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME copyright)
