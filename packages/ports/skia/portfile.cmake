# Skia through GN, compiled and linked by v++ (the vcc build in $VCC_BUILD, default build/linux/src of the
# checkout).  The image and font libraries are vcpkg's, built by the same triplet; no GPU.
set(VCPKG_BUILD_TYPE release)
vcpkg_from_git(
    OUT_SOURCE_PATH SOURCE_PATH
    URL https://skia.googlesource.com/skia.git
    REF b63ee3ad2c9c77cd4e78c3900919d3dfe72381d2
    # a test calls find() without std::, which only a vector whose iterator is a class of std takes
    PATCHES qualified-find.patch
)
# the revision Skia's DEPS names
vcpkg_from_git(
    OUT_SOURCE_PATH WUFFS
    URL https://skia.googlesource.com/external/github.com/google/wuffs-mirror-release-c.git
    REF e3f919ccfe3ef542cfc983a82146070258fb57f8
)
file(MAKE_DIRECTORY "${SOURCE_PATH}/third_party/externals")
file(REMOVE_RECURSE "${SOURCE_PATH}/third_party/externals/wuffs")
file(COPY "${WUFFS}/" DESTINATION "${SOURCE_PATH}/third_party/externals/wuffs")

if(DEFINED ENV{VCC_BUILD})
    set(vcc_bin "$ENV{VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()
vcpkg_find_acquire_program(PYTHON3)
get_filename_component(python_dir "${PYTHON3}" DIRECTORY)
vcpkg_add_to_path("${python_dir}")

# libc++, as for stockfish; libsharpyuv, and bz2 and brotli: the static libwebp and freetype need them and
# Skia does not name them; GPU_TEST_UTILS: dm's tests name helpers that an official build leaves out.
# dm's tests do need a font: /usr/share/fonts'
if(VCPKG_TARGET_IS_EMSCRIPTEN)
    # Skia's own toolchain for WebAssembly, which wants an activated emsdk: a directory with emcc's files and
    # the cache of EM_CONFIG, and nothing to activate.  dm runs in node, on a thread of its own.
    set(emsdk "${CURRENT_BUILDTREES_DIR}/emsdk")
    file(REMOVE_RECURSE "${emsdk}")
    file(MAKE_DIRECTORY "${emsdk}/upstream/emscripten")
    file(GLOB emscripten_files "$ENV{EMSCRIPTEN_ROOT}/*")
    foreach(file IN LISTS emscripten_files)
        get_filename_component(name "${file}" NAME)
        if(NOT name STREQUAL "cache")
            file(CREATE_LINK "${file}" "${emsdk}/upstream/emscripten/${name}" SYMBOLIC)
        endif()
    endforeach()
    get_filename_component(emscripten_config "$ENV{EM_CONFIG}" DIRECTORY)
    file(CREATE_LINK "${emscripten_config}/cache" "${emsdk}/upstream/emscripten/cache" SYMBOLIC)
    file(WRITE "${SOURCE_PATH}/bin/activate-emsdk" "#!/usr/bin/env python3\n")
    set(toolchain "target_cpu=\"wasm\" skia_emsdk_dir=\"${emsdk}\" skia_wasm_simd=true skia_use_webgl=false")
    set(flags "\"-fwasm-exceptions\",\"-sSUPPORT_LONGJMP=wasm\",\"-Wno-version-check\"")
    set(cxx_flags "")
    set(link_flags "${flags},\"-sNODERAWFS\",\"-sSTACK_SIZE=8MB\",\"-sINITIAL_MEMORY=256MB\",\"-sPTHREAD_POOL_SIZE=8\"")
    string(APPEND link_flags ",\"-sEXPORT_ES6=0\",\"-sMODULARIZE=0\"")
else()
    set(toolchain "cc=\"${vcc_bin}/vcc\" cxx=\"${vcc_bin}/v++\" ar=\"ar\"")
    set(flags "")
    set(cxx_flags "\"-stdlib=libc++\"")
    set(link_flags "\"-stdlib=libc++\"")
endif()
string(JOIN " " options
    "${toolchain}"
    "is_official_build=true is_debug=false skia_enable_tools=true"
    "extra_cflags=[\"-I${CURRENT_INSTALLED_DIR}/include\",${flags}]"
    "extra_cflags_cc=[\"-DGPU_TEST_UTILS=1\",${cxx_flags}]"
    "extra_ldflags=[${link_flags},\"-L${CURRENT_INSTALLED_DIR}/lib\",\"-lsharpyuv\",\"-lbz2\",\"-lbrotlidec\",\"-lbrotlicommon\"]"
    "skia_enable_ganesh=true skia_enable_graphite=false skia_use_gl=false skia_use_vulkan=false"
    "skia_enable_pdf=false skia_enable_skottie=false skia_enable_svg=false skia_use_expat=false"
    "skia_use_icu=false skia_use_harfbuzz=false skia_use_dng_sdk=false skia_use_piex=false"
    "skia_use_fontconfig=false skia_use_freetype=true skia_enable_fontmgr_custom_empty=true"
    "skia_system_freetype2_include_path=\"${CURRENT_INSTALLED_DIR}/include\""
    "skia_use_lua=false skia_use_x11=false skia_use_perfetto=false skia_use_partition_alloc=false")
vcpkg_configure_gn(SOURCE_PATH "${SOURCE_PATH}" OPTIONS_RELEASE "${options}")
vcpkg_build_ninja(TARGETS skia dm)
vcpkg_install_gn(SOURCE_PATH "${SOURCE_PATH}" TARGETS ":skia")

set(dm "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel/dm")
set(run "${dm}")
set(without "")
if(VCPKG_TARGET_IS_EMSCRIPTEN)
    set(run node "${dm}.js")
    set(dm "${dm}.js" "${dm}.wasm")
    # (needs an italic one, which few Linux images have)
    set(without --match ~LegacyMakeTypeface)
endif()
vcpkg_execute_required_process(
    COMMAND ${run} --src tests gm --config 8888 --nogpu --resourcePath "${SOURCE_PATH}/resources" ${without}
    WORKING_DIRECTORY "${SOURCE_PATH}"
    LOGNAME test-${TARGET_TRIPLET})
file(INSTALL ${dm} DESTINATION "${CURRENT_PACKAGES_DIR}/tools/${PORT}" USE_SOURCE_PERMISSIONS)
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
set(VCPKG_POLICY_MISMATCHED_NUMBER_OF_BINARIES enabled)
