# V8's d8 shell through GN.  gclient fetches the source and its DEPS into the build tree (it is kept
# between installs); GN's args name a toolchain directory whose clang and clang++ are v++ (the vcc
# build in VCC_BUILD, default build/linux/src of the checkout).  The install runs V8's `mjsunit` with the result.
set(VCPKG_BUILD_TYPE release)
vcpkg_find_acquire_program(GIT)
vcpkg_find_acquire_program(PYTHON3)
get_filename_component(git_dir "${GIT}" DIRECTORY)
get_filename_component(python_dir "${PYTHON3}" DIRECTORY)
vcpkg_add_to_path("${git_dir}")
vcpkg_add_to_path("${python_dir}")

vcpkg_from_git(
    OUT_SOURCE_PATH DEPOT_TOOLS
    URL https://chromium.googlesource.com/chromium/tools/depot_tools.git
    REF b821a287cabf238f306f303b49c976f553202a0d
)

# gclient finds its helpers (luci-auth for the storage downloads, the cipd client) on PATH
vcpkg_add_to_path("${DEPOT_TOOLS}")

set(checkout "${CURRENT_BUILDTREES_DIR}/checkout")
file(MAKE_DIRECTORY "${checkout}")
file(WRITE "${checkout}/.gclient" "solutions = [
  {
    \"name\": \"v8\",
    \"url\": \"https://chromium.googlesource.com/v8/v8.git@${VERSION}\",
    \"deps_file\": \"DEPS\",
    \"managed\": False,
    \"custom_deps\": {
      \"v8/third_party/llvm-build/Release+Asserts\": None,
    },
  },
]
")
set(ENV{DEPOT_TOOLS_UPDATE} 0)
set(ENV{DEPOT_TOOLS_METRICS} 0)
set(ENV{GCLIENT_SUPPRESS_GIT_VERSION_WARNING} 1)
# --nohooks: the hooks download a clang, a sysroot and GN, none of which this build uses
vcpkg_execute_required_process(
    COMMAND "${PYTHON3}" "${DEPOT_TOOLS}/gclient.py" sync --nohooks --no-history --force
    WORKING_DIRECTORY "${checkout}"
    LOGNAME "gclient-${TARGET_TRIPLET}")
set(SOURCE_PATH "${checkout}/v8")

# (metagen's libclang is for x86-64 whatever the host is: LLVM's own in its place, which makes the same headers)
if(HOST_TRIPLET MATCHES "^arm64-linux")
    file(GLOB libclang /usr/lib/llvm-23/lib/libclang-23.so.* /usr/lib/llvm-23/lib/libclang.so.*)
    if(NOT libclang)
        message(FATAL_ERROR "V8's metagen needs LLVM 23's libclang (Debian's libclang-23-dev)")
    endif()
    list(GET libclang 0 libclang)
    file(REMOVE "${SOURCE_PATH}/third_party/llvm-libclang/lib/libclang.so")
    file(CREATE_LINK "${libclang}" "${SOURCE_PATH}/third_party/llvm-libclang/lib/libclang.so" SYMBOLIC)
endif()

# the toolchain directory GN's clang_base_path names: LLVM's bin, with the compiler replaced
set(llvm /usr/lib/llvm-23)
set(toolchain "${CURRENT_BUILDTREES_DIR}/toolchain-${TARGET_TRIPLET}")
file(REMOVE_RECURSE "${toolchain}")
file(MAKE_DIRECTORY "${toolchain}/bin")
file(GLOB llvm_tools "${llvm}/bin/*")
foreach(tool ${llvm_tools})
    get_filename_component(name "${tool}" NAME)
    file(CREATE_LINK "${tool}" "${toolchain}/bin/${name}" SYMBOLIC)
endforeach()
# the resource directory, with the run-time libraries where GN looks for them
# (lib/clang/VERSION/lib/TRIPLE/libclang_rt.builtins.a; LLVM's package has lib/linux/libclang_rt.builtins-ARCH.a)
set(resource "${toolchain}/lib/clang/23")
file(MAKE_DIRECTORY "${resource}/lib/x86_64-unknown-linux-gnu" "${resource}/lib/aarch64-unknown-linux-gnu")
# (V8's metagen reads these headers with a libclang of its own, version 24, which has three functions of LLVM 23's
# arm_vector_types.h built in: "static declaration follows non-static declaration".  A copy without them)
file(COPY "${llvm}/lib/clang/23/include/" DESTINATION "${resource}/include")
set(vector_types "${resource}/include/arm_vector_types.h")
file(READ "${vector_types}" text)
string(REGEX REPLACE "static __inline__ fpm_t [^\n]*\n__arm_set_fpm_(lscale|nscale|lscale2)\\([^}]*}\n" "" text "${text}")
file(WRITE "${vector_types}" "${text}")
file(CREATE_LINK "${llvm}/lib/clang/23/lib/linux/libclang_rt.builtins-x86_64.a"
     "${resource}/lib/x86_64-unknown-linux-gnu/libclang_rt.builtins.a" SYMBOLIC)
if(EXISTS "${llvm}/lib/clang/23/lib/linux/libclang_rt.builtins-aarch64.a")
    file(CREATE_LINK "${llvm}/lib/clang/23/lib/linux/libclang_rt.builtins-aarch64.a"
         "${resource}/lib/aarch64-unknown-linux-gnu/libclang_rt.builtins.a" SYMBOLIC)
endif()
if(VCC_BUILD)
    set(vcc_bin "${VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()
foreach(name clang clang++)
    file(REMOVE "${toolchain}/bin/${name}")
    file(CREATE_LINK "${vcc_bin}/v++" "${toolchain}/bin/${name}" SYMBOLIC)
endforeach()

if(VCPKG_TARGET_ARCHITECTURE STREQUAL "x64")
    set(v8_cpu x64)
else()
    set(v8_cpu arm64)
endif()
vcpkg_configure_gn(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS_RELEASE "is_debug=false is_component_build=false target_cpu=\"${v8_cpu}\" use_custom_libcxx=true use_sysroot=false is_clang=true clang_base_path=\"${toolchain}\" clang_version=\"23\" clang_use_chrome_plugins=false treat_warnings_as_errors=false symbol_level=0 use_siso=false use_remoteexec=false v8_monolithic=true v8_use_external_startup_data=false v8_enable_i18n_support=false v8_enable_temporal_support=false v8_enable_sandbox=true enable_rust=false use_glib=false"
)
vcpkg_install_gn(
    SOURCE_PATH "${SOURCE_PATH}"
    TARGETS :d8 # (`gn desc` is asked for //:d8, the target of the root BUILD.gn)
)
# V8's own tests of the language, the compilers and WebAssembly: about 9,400 (two minutes on six cores).  The runner's exit
# status says whether one failed
vcpkg_execute_required_process(
    COMMAND "${PYTHON3}" -B "${SOURCE_PATH}/tools/run-tests.py" "--outdir=${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel"
            -j "${VCPKG_CONCURRENCY}" --progress=dots --variants=default mjsunit
    WORKING_DIRECTORY "${SOURCE_PATH}"
    LOGNAME "mjsunit-${TARGET_TRIPLET}")
file(INSTALL "${SOURCE_PATH}/LICENSE" DESTINATION "${CURRENT_PACKAGES_DIR}/share/v8" RENAME copyright)
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
set(VCPKG_POLICY_MISMATCHED_NUMBER_OF_BINARIES enabled)
