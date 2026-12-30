# Included by the ports of small libraries whose own test suite is what we want of them:
#   library_tests(REPO owner/name REF commit SHA512 hash [SUBDIR dir] [OPTIONS -DX=Y...])
# fetches the pinned commit, builds everything its CMake builds (tests, examples, benchmarks) with the
# triplet's compiler and runs ctest: a program that does not compile or a test that fails, fails the
# install.  Nothing is installed but a stamp.  What a library's CMake downloads for its tests
# (googletest, test data), at the versions it names, is allowed.
function(library_tests)
  cmake_parse_arguments(PARSE_ARGV 0 arg "" "REPO;REF;SHA512;SUBDIR" "OPTIONS")
  vcpkg_from_github(OUT_SOURCE_PATH source REPO ${arg_REPO} REF ${arg_REF} SHA512 ${arg_SHA512})
  if(arg_SUBDIR)
    file(COPY "${CMAKE_CURRENT_LIST_DIR}/${arg_SUBDIR}/" DESTINATION "${source}")
  endif()
  set(VCPKG_BUILD_TYPE release)
  vcpkg_cmake_configure(SOURCE_PATH "${source}" DISABLE_PARALLEL_CONFIGURE
    OPTIONS -DFETCHCONTENT_FULLY_DISCONNECTED=OFF -DBUILD_TESTING=ON ${arg_OPTIONS}
    MAYBE_UNUSED_VARIABLES FETCHCONTENT_FULLY_DISCONNECTED BUILD_TESTING)
  vcpkg_cmake_build()
  # (the ctest of the CMake that configured, not PATH's: what it wrote may need its version)
  get_filename_component(cmake_directory "${CMAKE_COMMAND}" DIRECTORY)
  vcpkg_execute_required_process(
    COMMAND "${cmake_directory}/ctest" -j${VCPKG_CONCURRENCY} --no-tests=error --output-on-failure
    WORKING_DIRECTORY "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel"
    LOGNAME "ctest-${TARGET_TRIPLET}")
  file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "tests of ${arg_REPO} ${arg_REF} passed with ${TARGET_TRIPLET}\n")
  file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/copyright" "see https://github.com/${arg_REPO}\n")
  set(VCPKG_POLICY_EMPTY_PACKAGE enabled PARENT_SCOPE)
endfunction()
