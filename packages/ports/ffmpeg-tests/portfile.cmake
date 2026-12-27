# FFmpeg with threads and simd128, its ffmpeg program and FATE's tests that need no samples, which run in node.  Left
# out: the groups of one test per pixel or sample format (pixfmt, filter, swr: 2,000 of the 3,000) and vsynth2, vsynth3
# and seek, which are vsynth1 and lavf again on other pictures.
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO ffmpeg/ffmpeg
    REF "n${VERSION}"
    SHA512 07f011a15b40b3620dddd438be595952858c10868c799a50fda2adc14dbf605a47fe2819db387d9bf6fbf960b7182b6f1648bd933b5bf62f6f6db7153a0fe822
)
find_program(MAKE make REQUIRED)
set(emscripten "$ENV{EMSCRIPTEN_ROOT}")
set(build "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${build}")
file(MAKE_DIRECTORY "${build}")

set(flags "${VCPKG_C_FLAGS} -pthread")
set(link_flags "${flags} -sPTHREAD_POOL_SIZE=16 -sPROXY_TO_PTHREAD -sALLOW_MEMORY_GROWTH -sINITIAL_MEMORY=128MB")
string(APPEND link_flags " -sSTACK_SIZE=5MB -sDEFAULT_PTHREAD_STACK_SIZE=2MB -sNODERAWFS -sEXIT_RUNTIME")
vcpkg_execute_required_process(
    COMMAND "${SOURCE_PATH}/configure"
        --enable-cross-compile --target-os=none "--arch=${VCPKG_TARGET_ARCHITECTURE}"
        "--cc=${emscripten}/emcc" "--cxx=${emscripten}/em++" "--ar=${emscripten}/emar"
        "--ranlib=${emscripten}/emranlib" "--nm=${emscripten}/emnm" --target-exec=node
        --disable-x86asm --disable-inline-asm --disable-stripping --disable-doc --disable-network
        --disable-autodetect --disable-ffplay --disable-debug
        "--extra-cflags=${flags} -msimd128" "--extra-ldflags=${link_flags}"
    WORKING_DIRECTORY "${build}"
    LOGNAME "configure-${TARGET_TRIPLET}")
vcpkg_execute_required_process(
    COMMAND "${MAKE}" -j${VCPKG_CONCURRENCY} ffmpeg ffprobe
    WORKING_DIRECTORY "${build}"
    LOGNAME "build-${TARGET_TRIPLET}")

execute_process(COMMAND "${MAKE}" -s fate-list
    WORKING_DIRECTORY "${build}" OUTPUT_VARIABLE tests COMMAND_ERROR_IS_FATAL ANY)
string(REGEX MATCHALL "fate-[^\n]+" tests "${tests}")
list(FILTER tests EXCLUDE REGEX "^fate-(pixfmt|filter|swr|vsynth2|vsynth3|seek)")
# (the first two do not end when clang 23 compiles them either: one waits for clock() to jump, one is a deadlock of
# threads; the third sets TZ, which Emscripten's local time, the host's, does not read)
list(REMOVE_ITEM tests fate-random_seed fate-sws-unscaled-threaded fate-parseutils)
list(LENGTH tests count)
if(count LESS 400)
    message(FATAL_ERROR "FATE lists ${count} tests")
endif()
vcpkg_execute_required_process(
    COMMAND "${MAKE}" -k -j${VCPKG_CONCURRENCY} ${tests}
    WORKING_DIRECTORY "${build}"
    LOGNAME "fate-${TARGET_TRIPLET}")
file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "${count} tests of FFmpeg ${VERSION} passed with ${TARGET_TRIPLET}\n")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/COPYING.LGPLv2.1")
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
