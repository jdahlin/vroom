# PostgreSQL's own configure and make, compiled and linked by v++ (the vcc build in $VCC_BUILD, default
# build/linux/src of the checkout).  Assertions are on, so that a miscompile stops the server instead of passing.
# `make check-world` starts servers of its own on Unix sockets; it needs bison, flex and perl, and no root.
set(VCPKG_BUILD_TYPE release)
vcpkg_download_distfile(ARCHIVE
    URLS "https://ftp.postgresql.org/pub/source/v${VERSION}/postgresql-${VERSION}.tar.bz2"
    FILENAME "postgresql-${VERSION}.tar.bz2"
    SHA512 5855d11be61a594e4dcdfa4ab4de1432caa86a8d50e1b1334ea2989439b46139612c53d00ba6330cba4d7d8b78a9e2176e1a2b6c5454814b5fa49dd54de72eb1)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}")
if(DEFINED ENV{VCC_BUILD})
    set(vcc_bin "$ENV{VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()

set(build "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${build}")
file(MAKE_DIRECTORY "${build}")
vcpkg_execute_required_process(
    COMMAND "${SOURCE_PATH}/configure" "CC=${vcc_bin}/vcc" "CXX=${vcc_bin}/v++" "CFLAGS=-O2"
        --prefix=${CURRENT_PACKAGES_DIR}/tools/${PORT} --enable-cassert
        --with-includes=${CURRENT_INSTALLED_DIR}/include --with-libraries=${CURRENT_INSTALLED_DIR}/lib
        --without-icu --without-readline
    WORKING_DIRECTORY "${build}"
    LOGNAME configure-${TARGET_TRIPLET})
vcpkg_execute_required_process(COMMAND make -j${VCPKG_CONCURRENCY} world-bin
    WORKING_DIRECTORY "${build}" LOGNAME build-${TARGET_TRIPLET})
# (the servers' sockets are in a directory of TMPDIR, and a socket's path has at most 107 bytes; pg_regress removes it)
vcpkg_execute_required_process(COMMAND "${CMAKE_COMMAND}" -E env TMPDIR=/tmp make check-world
    WORKING_DIRECTORY "${build}" LOGNAME test-${TARGET_TRIPLET})
vcpkg_execute_required_process(COMMAND make install-world-bin
    WORKING_DIRECTORY "${build}" LOGNAME install-${TARGET_TRIPLET})
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/COPYRIGHT")
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
set(VCPKG_POLICY_MISMATCHED_NUMBER_OF_BINARIES enabled)
# an installation of its own under tools/, not libraries for other ports
set(VCPKG_POLICY_SKIP_PKGCONFIG_CHECK enabled)
set(VCPKG_POLICY_SKIP_ABSOLUTE_PATHS_CHECK enabled)
