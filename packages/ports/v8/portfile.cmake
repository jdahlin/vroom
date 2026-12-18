# V8's d8 shell through GN.  gclient fetches the source and its DEPS into the build tree (it is kept
# between installs); GN's args name a toolchain directory whose clang and clang++ are v++ (the vcc
# build in $VCC_BUILD, default build/linux/src of the checkout).  The install runs `d8 -e` on the result.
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

set(checkout "${CURRENT_BUILDTREES_DIR}/checkout")
file(MAKE_DIRECTORY "${checkout}")
file(WRITE "${checkout}/.gclient" "solutions = [
  {
    \"name\": \"v8\",
    \"url\": \"https://chromium.googlesource.com/v8/v8.git@${VERSION}\",
    \"deps_file\": \"DEPS\",
    \"managed\": False,
    \"custom_deps\": {},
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
file(CREATE_LINK "${llvm}/lib" "${toolchain}/lib" SYMBOLIC)
if(DEFINED ENV{VCC_BUILD})
    set(vcc_bin "$ENV{VCC_BUILD}")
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
    OPTIONS_RELEASE "is_debug=false is_component_build=false target_cpu=\"${v8_cpu}\" use_custom_libcxx=true use_sysroot=false is_clang=true clang_base_path=\"${toolchain}\" clang_version=\"23\" clang_use_chrome_plugins=false treat_warnings_as_errors=false symbol_level=0 use_siso=false use_remoteexec=false v8_monolithic=true v8_use_external_startup_data=false v8_enable_i18n_support=false v8_enable_temporal_support=false v8_enable_sandbox=true enable_rust=false"
)
vcpkg_install_gn(
    SOURCE_PATH "${SOURCE_PATH}"
    TARGETS d8
)
vcpkg_execute_required_process(
    COMMAND "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel/d8" -e "print(6 * 7)"
    WORKING_DIRECTORY "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel"
    LOGNAME "run-${TARGET_TRIPLET}")
file(INSTALL "${SOURCE_PATH}/LICENSE" DESTINATION "${CURRENT_PACKAGES_DIR}/share/v8" RENAME copyright)
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
set(VCPKG_POLICY_MISMATCHED_NUMBER_OF_BINARIES enabled)
