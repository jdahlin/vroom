# Chromium's headless_shell through GN, from the release archive without test data.  GN's args name a toolchain
# directory whose clang and clang++ are v++ (the vcc build in $VCC_BUILD, default build/linux/src of the checkout).
set(VCPKG_BUILD_TYPE release)
set(storage https://commondatastorage.googleapis.com)
vcpkg_download_distfile(ARCHIVE
    URLS "${storage}/chromium-browser-official/chromium-${VERSION}-lite.tar.xz"
    FILENAME "chromium-${VERSION}-lite.tar.xz"
    SHA512 60aad030e3acf275f4ebae09ae62d3e70da2e8bfb43e7a52de9cd3be7d4199b42e7fcc2c3b827feebb2440a37aabd35f7ddb4f57dcf39f1ed6f2812a668369b5)
# What the archive leaves out, at the versions its DEPS names: node.js for the JavaScript build steps, the Rust
# compiler, the libclang with which V8 reads its own class layouts, Go for Dawn's source lists, and the Debian root the program is linked against (every system library comes from it)
vcpkg_download_distfile(NODE
    URLS "${storage}/chromium-nodejs/744e6926ffdd4a4fb2080ae2b9ce4575490261e7"
    FILENAME "chromium-node-linux-x64-744e6926.tar.gz"
    SHA512 3f7c9205df67cbcb51853d9235e64597629d80923495d54ddcf7bce2e629d3c33ffc2706c73e6efa443db3c6f6e28ad016f9d68583b1b0ec3f1c77ed3a6af9c1)
set(rust "rust-toolchain-96a18bf5ffa2b24f9cf3d1c731a9eb121c1acad9-4-llvmorg-24-init-17044-gc3223914.tar.xz")
vcpkg_download_distfile(RUST
    URLS "${storage}/chromium-browser-clang/Linux_x64/${rust}"
    FILENAME "chromium-${rust}"
    SHA512 f96c3be8f1862ae7dfc40d5176fc01160ffe27da3f1bf3b0eff252bd271053dbd40575949bb5e41aa043148bc41925c7205981e4ce48713a328c6fa9bebfc01e)
set(libclang "rust-libclang-96a18bf5ffa2b24f9cf3d1c731a9eb121c1acad9-4-llvmorg-24-init-17044-gc3223914.tar.xz")
vcpkg_download_distfile(LIBCLANG
    URLS "${storage}/chromium-browser-clang/Linux_x64/${libclang}"
    FILENAME "chromium-${libclang}"
    SHA512 7059a2b383ce0b3bb08b677aa4c4fcc2277f00dedbc72d361362707f6b1a9f8c3e664f1174937059c39e17a3f2c13ab0c642b38e8adea4b7f6fa6624df839a4c)
vcpkg_download_distfile(SYSROOT
    URLS "${storage}/chrome-linux-sysroot/f851add76bdae472fb6c94b4f920bc4a132d85ac607951391297f636af7e934e"
    FILENAME "chromium-sysroot-bullseye-amd64-f851add7.tar.xz"
    SHA512 74d659e7b69cf99d2dec62dd8dd59dd992483ec955a52a0da22eeddeb37e54ae2dfcbac7b78081a44ae25c31b13620ebe5238c9ed1067d2163e009aa562668fb)
vcpkg_download_distfile(GO
    URLS "https://go.dev/dl/go1.26.6.linux-amd64.tar.gz"
    FILENAME "go1.26.6.linux-amd64.tar.gz"
    SHA512 cf7e45e63e5d2c01169e96b1d9cad57f42e4e6a98cf04daeaa0fcc979f7fdd46b11fee691731b2f9447bd262329609c8e05b3cd2f84a73e7c98e5b7293712964)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}")
if("unit-tests" IN_LIST FEATURES)
    # the files the tests read, beside the sources
    vcpkg_download_distfile(TESTDATA
        URLS "${storage}/chromium-browser-official/chromium-${VERSION}-testdata.tar.xz"
        FILENAME "chromium-${VERSION}-testdata.tar.xz"
        SHA512 5d7ec726400e79988672fca420bf1206a982cae885d3706c4eb81d4fd81993a6fbe9a3999e8915059959610ccabcf34580b8a2fe5768e524d62f56e91d071c61)
    vcpkg_execute_required_process(COMMAND tar xf "${TESTDATA}" --strip-components=1
        WORKING_DIRECTORY "${SOURCE_PATH}" LOGNAME "extract-TESTDATA")
endif()
foreach(part "NODE;third_party/node/linux" "RUST;third_party/rust-toolchain" "LIBCLANG;third_party/llvm-libclang"
        "SYSROOT;build/linux/debian_bullseye_amd64-sysroot" "GO;third_party/dawn/tools/golang")
    list(GET part 0 archive)
    list(GET part 1 directory)
    file(MAKE_DIRECTORY "${SOURCE_PATH}/${directory}")
    vcpkg_execute_required_process(COMMAND "${CMAKE_COMMAND}" -E tar xf "${${archive}}"
        WORKING_DIRECTORY "${SOURCE_PATH}/${directory}" LOGNAME "extract-${archive}")
endforeach()
file(RENAME "${SOURCE_PATH}/third_party/dawn/tools/golang/go" "${SOURCE_PATH}/third_party/dawn/tools/golang/linux-amd64")
# the interpreter GN's script_executable names
vcpkg_find_acquire_program(PYTHON3)
file(MAKE_DIRECTORY "${SOURCE_PATH}/third_party/cpython3/host/bin")
file(CREATE_LINK "${PYTHON3}" "${SOURCE_PATH}/third_party/cpython3/host/bin/python3" SYMBOLIC)
# (depot_tools' name of it, which the net tests start their servers with)
file(CREATE_LINK "${PYTHON3}" "${SOURCE_PATH}/third_party/cpython3/host/bin/vpython3" SYMBOLIC)
get_filename_component(python_dir "${PYTHON3}" DIRECTORY)
vcpkg_add_to_path("${python_dir}")

# the toolchain directory GN's clang_base_path names: LLVM's binary tools, with the compiler replaced
set(llvm /usr/lib/llvm-23)
set(toolchain "${CURRENT_BUILDTREES_DIR}/toolchain-${TARGET_TRIPLET}")
file(REMOVE_RECURSE "${toolchain}")
file(MAKE_DIRECTORY "${toolchain}/bin" "${toolchain}/lib/clang/23/lib/x86_64-unknown-linux-gnu")
foreach(tool llvm-ar llvm-nm llvm-objcopy llvm-readelf llvm-strip)
    file(CREATE_LINK "${llvm}/bin/${tool}" "${toolchain}/bin/${tool}" SYMBOLIC)
endforeach()
file(CREATE_LINK "${llvm}/lib/clang/23/include" "${toolchain}/lib/clang/23/include" SYMBOLIC)
file(CREATE_LINK "${llvm}/lib/clang/23/lib/linux/libclang_rt.builtins-x86_64.a"
     "${toolchain}/lib/clang/23/lib/x86_64-unknown-linux-gnu/libclang_rt.builtins.a" SYMBOLIC)
if(DEFINED ENV{VCC_BUILD})
    set(vcc_bin "$ENV{VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()
foreach(name clang clang++)
    file(CREATE_LINK "${vcc_bin}/v++" "${toolchain}/bin/${name}" SYMBOLIC)
endforeach()

# build/args/headless.gn is Chromium's own configuration of the embeddable headless library; its commands
# (--dump-dom), which need the resources in files, are the check below.  Clang's plugins, modules, profiles and
# link-time optimization are clang's alone.
string(JOIN " " options
    "import(\"//build/args/headless.gn\")"
    "headless_enable_commands=true headless_use_embedded_resources=false"
    "is_debug=false is_component_build=false dcheck_always_on=false target_cpu=\"x64\""
    "symbol_level=0 blink_symbol_level=0 v8_symbol_level=0"
    "is_clang=true clang_base_path=\"${toolchain}\" clang_version=\"23\""
    "clang_use_chrome_plugins=false use_clang_modules=false chrome_pgo_phase=0 use_thin_lto=false is_cfi=false"
    "treat_warnings_as_errors=false use_siso=false use_remoteexec=false"
    # alloc-token's mode is of a newer clang than 23, which refuses it too
    "use_alloc_token=false"
    # the nocompile tests compare clang's messages word for word through its -verify
    "enable_nocompile_tests=false"
)
set(GN "${SOURCE_PATH}/buildtools/linux64/gn")
vcpkg_configure_gn(SOURCE_PATH "${SOURCE_PATH}" OPTIONS_RELEASE "${options}")
set(unit_tests "")
if("unit-tests" IN_LIST FEATURES)
    set(unit_tests base_unittests crypto_unittests gin_unittests net_unittests skia_unittests sql_unittests
        url_unittests wtf_unittests)
endif()
vcpkg_build_ninja(TARGETS headless_shell ${unit_tests})

set(built "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
set(tools "${CURRENT_PACKAGES_DIR}/tools/${PORT}")
file(GLOB resources "${built}/*.pak" "${built}/*.so" "${built}/libvulkan.so.1" "${built}/vk_swiftshader_icd.json"
     "${built}/v8_context_snapshot.bin" "${built}/snapshot_blob.bin")
file(INSTALL "${built}/headless_shell" ${resources} DESTINATION "${tools}" USE_SOURCE_PERMISSIONS)
file(INSTALL "${built}/hyphen-data" DESTINATION "${tools}")

# the installed program loads a page: scripts, layout, canvas, SVG, Intl and WebAssembly, their results in its DOM
set(profile "${built}/check-profile")
file(REMOVE_RECURSE "${profile}")
execute_process(
    COMMAND "${tools}/headless_shell" --no-sandbox "--user-data-dir=${profile}" --virtual-time-budget=5000 --dump-dom
            "file://${CMAKE_CURRENT_LIST_DIR}/page.html"
    OUTPUT_VARIABLE dom ERROR_VARIABLE messages RESULT_VARIABLE status TIMEOUT 120)
file(READ "${CMAKE_CURRENT_LIST_DIR}/page.txt" expected)
string(FIND "${dom}" "<pre id=\"result\">${expected}</pre>" found)
if(NOT status EQUAL 0 OR found EQUAL -1)
    message(FATAL_ERROR "headless_shell (${status}) did not load the page as expected:\n${dom}\n${messages}")
endif()
# (made by the run, empty)
file(REMOVE_RECURSE "${tools}/locales")

# each test program passes: base's launcher runs its tests in processes of their own and fails if one does
# (a failed test is not run again: one that fails now and then is a failure;
# net's need an IPv6 loopback address, base's a scheduling priority that nothing has lowered)
foreach(program IN LISTS unit_tests)
    vcpkg_execute_required_process(
        COMMAND "${CMAKE_COMMAND}" -E env "CR_SOURCE_ROOT=${SOURCE_PATH}"
                "PATH=${SOURCE_PATH}/third_party/cpython3/host/bin:$ENV{PATH}" "${built}/${program}"
                "--test-launcher-jobs=${VCPKG_CONCURRENCY}" "--test-launcher-retry-limit=0"
                "--test-launcher-summary-output=${built}/${program}.json"
        WORKING_DIRECTORY "${built}" LOGNAME "run-${program}")
endforeach()

file(INSTALL "${SOURCE_PATH}/LICENSE" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME copyright)
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
set(VCPKG_POLICY_MISMATCHED_NUMBER_OF_BINARIES enabled)
