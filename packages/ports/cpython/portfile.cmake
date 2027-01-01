# CPython's own configure and make, with the triplet's compiler, and its whole test suite, as `make test` runs it.
set(VCPKG_BUILD_TYPE release)
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO python/cpython
    REF "v${VERSION}"
    SHA512 9f761eb6ccce82802085fe1edb464294288376eaced29c4691eef6cbf373cd813feb95a662432d8310cca887a6000de226d91f85aab571850a8a2197e44d012d
)
# (vcc and v++ with the *-vcc triplets)
vcpkg_cmake_get_vars(vars)
include("${vars}")
set(options "")
if("lto" IN_LIST FEATURES)
    list(APPEND options --with-lto)
    # (configure takes vcc for clang and asks for llvm-ar; vcc's objects have an ordinary symbol table, so any ar does)
    if(TARGET_TRIPLET MATCHES "-vcc$")
        find_program(AR ar REQUIRED)
        list(APPEND options "LLVM_AR=${AR}")
    endif()
endif()
if("tail-calls" IN_LIST FEATURES)
    # (needs preserve_none and musttail: v++ and clang)
    list(APPEND options --with-tail-call-interp)
endif()
if("shared" IN_LIST FEATURES)
    # What makes libpython as fast as the interpreter in one piece, for none of which --enable-shared asks: its files call each
    # other directly (configure has the first with --enable-optimizations), and the thread's state is at a fixed place, not
    # behind a call of __tls_get_addr.  (The program loads libpython when it starts; a dlopen of it takes of the room that
    # glibc keeps for such thread-locals)
    list(APPEND options --enable-shared "CFLAGS_NODIST=-fno-semantic-interposition -ftls-model=initial-exec"
        "LDFLAGS_NODIST=-fno-semantic-interposition -Wl,-Bsymbolic-functions"
        "LDFLAGS=-L${CURRENT_INSTALLED_DIR}/lib ${VCPKG_LINKER_FLAGS} -Wl,-rpath,'$$ORIGIN/../lib'")
elseif(VCPKG_TARGET_IS_LINUX AND TARGET_TRIPLET MATCHES "-(vcc|clang)$")
    # The interpreter in one piece has every variable itself: its files reach each other's directly, as with GCC, whose
    # default that is.  (The extension modules are -fPIC, where the option changes nothing)
    list(APPEND options "CFLAGS_NODIST=-fdirect-access-external-data")
endif()

set(build "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${build}")
file(MAKE_DIRECTORY "${build}")
set(lib "${CURRENT_INSTALLED_DIR}/lib")
# (the libraries are vcpkg's, never the system's: PKG_CONFIG_LIBDIR)
vcpkg_execute_required_process(
    COMMAND ${CMAKE_COMMAND} -E env "PKG_CONFIG_LIBDIR=${lib}/pkgconfig"
        "${SOURCE_PATH}/configure" "CC=${VCPKG_DETECTED_CMAKE_C_COMPILER}" "CXX=${VCPKG_DETECTED_CMAKE_CXX_COMPILER}"
        "CPPFLAGS=-I${CURRENT_INSTALLED_DIR}/include" "LDFLAGS=-L${lib} ${VCPKG_LINKER_FLAGS}"
        --prefix=${CURRENT_PACKAGES_DIR}/tools/${PORT} --without-ensurepip ${options}
    WORKING_DIRECTORY "${build}"
    LOGNAME configure-${TARGET_TRIPLET})
vcpkg_execute_required_process(COMMAND make -j${VCPKG_CONCURRENCY}
    WORKING_DIRECTORY "${build}" LOGNAME build-${TARGET_TRIPLET})
if("tests" IN_LIST FEATURES)
    # (every resource but the network and the like: --fast-ci.  multiprocessing's sockets are in a directory of TMPDIR, and
    # a socket's path has at most 107 bytes)
    vcpkg_execute_required_process(
        COMMAND "${CMAKE_COMMAND}" -E env TMPDIR=/tmp make test "TESTOPTS=-j${VCPKG_CONCURRENCY}"
        WORKING_DIRECTORY "${build}" LOGNAME test-${TARGET_TRIPLET})
endif()
vcpkg_execute_required_process(COMMAND make install
    WORKING_DIRECTORY "${build}" LOGNAME install-${TARGET_TRIPLET})
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
# an installation of its own under tools/, not libraries for other ports
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
set(VCPKG_POLICY_MISMATCHED_NUMBER_OF_BINARIES enabled)
set(VCPKG_POLICY_SKIP_PKGCONFIG_CHECK enabled)
set(VCPKG_POLICY_SKIP_ABSOLUTE_PATHS_CHECK enabled)
