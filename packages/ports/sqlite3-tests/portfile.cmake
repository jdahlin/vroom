# SQLite's fuzzcheck, built as its main.mk says, over the eight databases of its tests: 46,391 SQL scripts and
# database files.  (Its other tests need Tcl.)  The amalgamation is SQLite's own of the same release.
vcpkg_download_distfile(source_archive
  URLS "https://sqlite.org/2026/sqlite-src-3550000.zip"
  FILENAME "sqlite-src-3550000.zip"
  SHA512 baa5202363cce1f38c90f9671487191c173e95e3dd0bcf2dacb5238cf1bc031d1846d9ad6a80f368dddbd06bf61ee7f409e284cd63fdc368d402a27145f50bf9)
vcpkg_download_distfile(amalgamation_archive
  URLS "https://sqlite.org/2026/sqlite-amalgamation-3550000.zip"
  FILENAME "sqlite-amalgamation-3550000.zip"
  SHA512 83846abd03192db2892025c32a94f7c72ebc5faed2047e70fe61d716302c93af105b558891678cca2ca2a9d30a8e295da1a36a27ca328f5fedf613372c63490b)
vcpkg_extract_source_archive(source ARCHIVE "${source_archive}")
vcpkg_extract_source_archive(amalgamation ARCHIVE "${amalgamation_archive}")
file(COPY "${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt" DESTINATION "${source}")
set(VCPKG_BUILD_TYPE release)
vcpkg_cmake_configure(SOURCE_PATH "${source}" OPTIONS "-DAMALGAMATION=${amalgamation}")
vcpkg_cmake_build()
vcpkg_execute_required_process(
  COMMAND ${CMAKE_COMMAND} -E env ctest -j${VCPKG_CONCURRENCY} --no-tests=error --output-on-failure
  WORKING_DIRECTORY "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel"
  LOGNAME "ctest-${TARGET_TRIPLET}")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "fuzzcheck of SQLite ${VERSION} passed with ${TARGET_TRIPLET}\n")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/copyright" "SQLite is in the public domain: https://sqlite.org/copyright.html\n")
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
