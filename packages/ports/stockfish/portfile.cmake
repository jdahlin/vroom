# Stockfish with its own Makefile.  The compiler is v++ in the *-vcc triplets
# (the vcc build in $VCC_BUILD, default build/linux/src of the checkout) and
# clang++ in the stock triplets, which are the reference.
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO official-stockfish/Stockfish
    REF sf_${VERSION}
    SHA512 530172eec1cbfd44e1a4f424663082050f9caf210a706eba1af133b22318ae49a2c5a2c37e72da7c509888904774da87e2a323e2b335f834b000c3494881e635
    HEAD_REF master
)
# the two networks the engine embeds (names: src/evaluate.h)
vcpkg_download_distfile(NET_BIG
    URLS "https://tests.stockfishchess.org/api/nn/nn-1c0000000000.nnue"
    FILENAME "nn-1c0000000000.nnue"
    SHA512 8f0aca52f6ce9b229eea6ab97c72ad74207d7c74cca8b35fb94ca349773bbe66d729b0d4bf7475a22cce2b5ebec0b605dd7625b98c2b6d0ce24227fddb969d7c)
vcpkg_download_distfile(NET_SMALL
    URLS "https://tests.stockfishchess.org/api/nn/nn-37f18f62d772.nnue"
    FILENAME "nn-37f18f62d772.nnue"
    SHA512 bf4d01f8cbff94dbff484636dd0351cd66f37eeaea7b7dbe16a3bfe231ae78cfabdeed040b789b64049c6063ef0dca21e4a4f332b99e49a52993e8595e372839)
file(COPY "${NET_BIG}" "${NET_SMALL}" DESTINATION "${SOURCE_PATH}/src")

if(VCPKG_TARGET_ARCHITECTURE STREQUAL "x64")
    set(SF_ARCH x86-64-sse41-popcnt)
else()
    set(SF_ARCH armv8)
endif()
if(DEFINED ENV{VCC_BUILD})
    set(vcc_bin "$ENV{VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()
if(VCPKG_CHAINLOAD_TOOLCHAIN_FILE MATCHES "vcc-toolchain")
    set(SF_CXX "${vcc_bin}/v++")
    # libc++: libstdc++'s <iostream> is refused ([temp.dep.candidate]) and four TUs hang, TODO.md T-packages-libstdcxx
    set(SF_STDLIB -stdlib=libc++)
else()
    set(SF_CXX clang++)
    set(SF_STDLIB "")
endif()

set(dir "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${dir}")
file(COPY "${SOURCE_PATH}/src" "${SOURCE_PATH}/scripts" DESTINATION "${dir}")
vcpkg_execute_required_process(
    COMMAND make -j${VCPKG_CONCURRENCY} build ARCH=${SF_ARCH} COMP=clang CXX=${SF_CXX} "EXTRACXXFLAGS=${SF_STDLIB}" "EXTRALDFLAGS=${SF_STDLIB}"
    WORKING_DIRECTORY "${dir}/src"
    LOGNAME "build-${TARGET_TRIPLET}")
file(INSTALL "${dir}/src/stockfish" DESTINATION "${CURRENT_PACKAGES_DIR}/tools/stockfish"
     USE_SOURCE_PERMISSIONS)
file(INSTALL "${SOURCE_PATH}/Copying.txt" DESTINATION "${CURRENT_PACKAGES_DIR}/share/stockfish"
     RENAME copyright)
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
