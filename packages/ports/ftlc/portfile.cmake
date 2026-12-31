# FTLC, a C and C++ compiler that we measure against.  v++ builds its first compiler, that one builds the
# next as docs/build.md says, and the last is the published binary to the byte: a wrong instruction in
# v++'s build, wherever it matters, gives another checksum
vcpkg_from_github(OUT_SOURCE_PATH SOURCE_PATH
    REPO rysana-os/ftlc REF ${VERSION}
    SHA512 ac29bc046eabf09b56cb0ead4046bdfd448f7358c04f732d672e7b5d37a1fa4c07ce9b818f5fc104491a3c0cf88544ba04a9e826ce4b59c93a084a355e23d924)
if(DEFINED ENV{VCC_BUILD})
    set(cxx "$ENV{VCC_BUILD}/v++")
else()
    get_filename_component(cxx "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src/v++" ABSOLUTE)
endif()
set(dir "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${dir}")
file(COPY "${SOURCE_PATH}/" DESTINATION "${dir}")
file(MAKE_DIRECTORY "${dir}/build/gen" "${dir}/build/rtmemo")

function(step name)
    vcpkg_execute_required_process(COMMAND ${ARGN} WORKING_DIRECTORY "${dir}" LOGNAME "${name}-${TARGET_TRIPLET}")
endfunction()
set(first "${cxx}" -std=c++23 -O2 -w -Isrc -Ibuild/gen)
step(mkembed ${first} src/tools/mkembed.cpp -o build/mkembed)
step(embed build/mkembed src build/gen)
step(mkimage ${first} src/tools/mkimage.cpp -o build/mkimage)
step(image build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp)
step(stage0 ${first} src/unity.cpp -static -o build/stage0)

set(flags -std=c++23 -O3 -Wall -Wextra -Wno-unused-parameter -Isrc -Ibuild/gen src/unity.cpp -static)
step(stage1 build/stage0 ${flags} -o build/stage1)
# the cache of compiled runtime functions, recorded from FTLC's own programs
file(GLOB c_programs "${dir}/src/tools/train/*.c")
file(GLOB cxx_programs "${dir}/src/tools/train/*.cpp")
set(n 0)
foreach(program IN LISTS c_programs cxx_programs)
    foreach(level -O0 -O3)
        math(EXPR n "${n} + 1")
        file(MAKE_DIRECTORY "${dir}/build/rtmemo/${n}")
        step(train-${n} "${CMAKE_COMMAND}" -E env FTLC_NOCACHE=1 "FTLC_RTMEMO_RECORD=${dir}/build/rtmemo/${n}"
            build/stage1 ${level} "${program}" -o /dev/null)
    endforeach()
endforeach()
step(memo build/mkembed --rtmemo build/rtmemo build/gen)
file(SHA256 "${dir}/build/gen/rtmemo.inc" memo)
step(stage2 build/stage1 ${flags} -DFTLC_RTMEMO_IMAGE=${memo} -o build/stage2)

file(SHA256 "${dir}/build/stage2" made)
file(STRINGS "${SOURCE_PATH}/checksums.txt" published REGEX " ftlc-x64-linux$")
if(NOT published STREQUAL "${made}  ftlc-x64-linux")
    message(FATAL_ERROR "the compiler built is not the published one: ${made}, not ${published}")
endif()
file(INSTALL "${dir}/build/stage2" DESTINATION "${CURRENT_PACKAGES_DIR}/tools/ftlc" RENAME ftlc
    USE_SOURCE_PERMISSIONS)
if("symbols" IN_LIST FEATURES)
    step(symbols build/stage1 ${flags} -g -DFTLC_RTMEMO_IMAGE=${memo} -o build/symbols)
    file(INSTALL "${dir}/build/symbols" DESTINATION "${CURRENT_PACKAGES_DIR}/tools/ftlc" RENAME ftlc-symbols
        USE_SOURCE_PERMISSIONS)
endif()
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
