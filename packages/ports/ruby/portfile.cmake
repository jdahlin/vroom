# Ruby as a host tool for ports whose build runs Ruby programs: no gems, no documentation, and of the
# extensions that need a library only psych (YAML).  Its own configure and make, with the host triplet's compiler.
set(VCPKG_BUILD_TYPE release)
vcpkg_download_distfile(ARCHIVE
    URLS "https://cache.ruby-lang.org/pub/ruby/4.0/ruby-${VERSION}.tar.xz"
    FILENAME "ruby-${VERSION}.tar.xz"
    SHA512 7160b1c6fb61b0e369cddccb29eadae85390d86777c875efc18a56de390b1fe1ff47d6e37ccaf39d2ed477c9811f1224cbb3d2f54a0cbd5d5daf418b1cf2557e)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}")

set(build "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${build}")
file(MAKE_DIRECTORY "${build}")
vcpkg_execute_required_process(
    COMMAND "${SOURCE_PATH}/configure" "--prefix=${CURRENT_PACKAGES_DIR}/tools/ruby" --enable-load-relative
        --disable-install-doc --disable-yjit --disable-zjit --without-gmp
        "--with-libyaml-dir=${CURRENT_INSTALLED_DIR}" --with-out-ext=openssl,readline,zlib,fiddle,dbm,gdbm
    WORKING_DIRECTORY "${build}"
    LOGNAME "configure-${TARGET_TRIPLET}")
vcpkg_execute_required_process(COMMAND make "-j${VCPKG_CONCURRENCY}" WORKING_DIRECTORY "${build}" LOGNAME "build-${TARGET_TRIPLET}")
vcpkg_execute_required_process(COMMAND make install-nodoc WORKING_DIRECTORY "${build}" LOGNAME "install-${TARGET_TRIPLET}")
file(INSTALL "${SOURCE_PATH}/COPYING" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME copyright)
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
