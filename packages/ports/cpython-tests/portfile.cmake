# CPython as its Platforms/emscripten/__main__.py builds it, but without loadable modules (--enable-wasm-dynamic-linking
# needs vlink -shared), and a selection of its tests, which run in node.  The python that builds it is the same release
# for the host.
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO python/cpython
    REF "v${VERSION}"
    SHA512 9f761eb6ccce82802085fe1edb464294288376eaced29c4691eef6cbf373cd813feb95a662432d8310cca887a6000de226d91f85aab571850a8a2197e44d012d
)
# (what a build with loadable modules has anyway: Python/emscripten_trampoline.c adds functions to the table, and
# Python/emscripten_syscalls.c wraps the loader's symbol lookup)
vcpkg_replace_string("${SOURCE_PATH}/configure" "ENV,HEAPU32,TTY,ERRNO_CODES"
    "ENV,HEAPU32,TTY,ERRNO_CODES,addFunction -sALLOW_TABLE_GROWTH")
vcpkg_replace_string("${SOURCE_PATH}/Python/emscripten_syscalls.c"
    "    const origResolveGlobalSymbol = resolveGlobalSymbol;"
    "    if (typeof resolveGlobalSymbol === \"undefined\") {
        return;
    }
    const origResolveGlobalSymbol = resolveGlobalSymbol;")

find_program(MAKE make REQUIRED)
set(native "${CURRENT_BUILDTREES_DIR}/native")
set(build "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${native}" "${build}")
file(MAKE_DIRECTORY "${native}" "${build}")

vcpkg_execute_required_process(
    COMMAND ${CMAKE_COMMAND} -E env --unset=CC --unset=CXX --unset=CFLAGS --unset=LDFLAGS
        "${SOURCE_PATH}/configure" --disable-test-modules
    WORKING_DIRECTORY "${native}"
    LOGNAME "configure-native-${TARGET_TRIPLET}")
vcpkg_execute_required_process(
    COMMAND "${MAKE}" -j${VCPKG_CONCURRENCY}
    WORKING_DIRECTORY "${native}"
    LOGNAME "build-native-${TARGET_TRIPLET}")

set(emscripten "$ENV{EMSCRIPTEN_ROOT}")
find_program(NODE node REQUIRED)
set(include "-I${CURRENT_INSTALLED_DIR}/include")
set(lib "-L${CURRENT_INSTALLED_DIR}/lib")
vcpkg_execute_required_process(
    COMMAND ${CMAKE_COMMAND} -E env
        "CONFIG_SITE=${SOURCE_PATH}/Platforms/emscripten/config.site-wasm32-emscripten" "HOSTRUNNER=${NODE}"
        "CC=${emscripten}/emcc" "CXX=${emscripten}/em++" "AR=${emscripten}/emar" "RANLIB=${emscripten}/emranlib"
        "${SOURCE_PATH}/configure"
        "CFLAGS=${VCPKG_C_FLAGS} -DPY_CALL_TRAMPOLINE" "LDFLAGS=${VCPKG_C_FLAGS}"
        "ZLIB_CFLAGS=${include}" "ZLIB_LIBS=${lib} -lz"
        "LIBLZMA_CFLAGS=${include}" "LIBLZMA_LIBS=${lib} -llzma"
        "LIBSQLITE3_CFLAGS=${include}" "LIBSQLITE3_LIBS=${lib} -lsqlite3"
        py_cv_module__bz2=n/a py_cv_module__zstd=n/a py_cv_module__ctypes=n/a py_cv_module__uuid=n/a
        --host=wasm32-emscripten --build=x86_64-pc-linux-gnu
        "--with-build-python=${native}/python" --without-pymalloc --disable-shared --disable-ipv6
        --enable-big-digits=30 --disable-test-modules
    WORKING_DIRECTORY "${build}"
    LOGNAME "configure-${TARGET_TRIPLET}")
file(COPY "${SOURCE_PATH}/Platforms/emscripten/node_entry.mjs" "${SOURCE_PATH}/Platforms/emscripten/streams.mjs"
    DESTINATION "${build}")
# (its Makefile runs em-config)
vcpkg_execute_required_process(
    COMMAND ${CMAKE_COMMAND} -E env "PATH=${emscripten}:$ENV{PATH}" "${MAKE}" -j${VCPKG_CONCURRENCY}
    WORKING_DIRECTORY "${build}"
    LOGNAME "build-${TARGET_TRIPLET}")

# (test_call and test_capi want the test modules, which are loadable)
foreach(test IN ITEMS builtin decimal descr dict exceptions float functools generators json list long lzma math re
        sqlite3 struct zlib)
    vcpkg_execute_required_process(
        COMMAND "${NODE}" node_entry.mjs "--this-program=${build}/python.sh" -m test "test_${test}"
        WORKING_DIRECTORY "${build}"
        LOGNAME "test-${test}-${TARGET_TRIPLET}")
endforeach()
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "tests of CPython ${VERSION} passed with ${TARGET_TRIPLET}\n")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
