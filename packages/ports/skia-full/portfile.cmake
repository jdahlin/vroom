# Every default target of Skia's GN build, compiled and linked by v++ with -stdlib=vroom (the vcc build in
# $VCC_BUILD, default build/linux/src of the checkout).  A C++ library has its own binary interface, so nothing here is
# vcpkg's: each library is the one that Skia's DEPS names, and is built with the same flags.
# From the system: the headers and libraries of EGL, OpenGL ES, X11 and fontconfig.
set(VCPKG_BUILD_TYPE release)
vcpkg_from_git(
    OUT_SOURCE_PATH SOURCE_PATH
    URL https://skia.googlesource.com/skia.git
    REF b63ee3ad2c9c77cd4e78c3900919d3dfe72381d2
    # the viewer's windows are GLX's also where the tools draw with EGL (GLX's tools want GLU)
    PATCHES glx-beside-egl.patch
)

set(externals "${SOURCE_PATH}/third_party/externals")
file(REMOVE_RECURSE "${externals}")
file(MAKE_DIRECTORY "${externals}")
foreach(name brotli delaunator-cpp dng_sdk egl-registry expat freetype harfbuzz highway icu imgui libgrapheme
        libjpeg-turbo libjxl libpng libwebp opengl-registry partition_alloc perfetto piex spirv-cross spirv-headers
        spirv-tools unicodetools vulkan-headers vulkan-tools vulkan-utility-libraries vulkanmemoryallocator wuffs zlib)
    file(STRINGS "${SOURCE_PATH}/DEPS" line REGEX "^ *\"third_party/externals/${name}\" *:")
    if(NOT line MATCHES ": *\"([^\"@]+)@([0-9a-f]+)\"")
        message(FATAL_ERROR "Skia's DEPS has no revision of ${name}")
    endif()
    set(url "${CMAKE_MATCH_1}")
    set(revision "${CMAKE_MATCH_2}")
    vcpkg_from_git(OUT_SOURCE_PATH external URL "${url}" REF "${revision}")
    file(RENAME "${external}" "${externals}/${name}")
endforeach()

if(DEFINED ENV{VCC_BUILD})
    set(vcc_bin "$ENV{VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()
vcpkg_find_acquire_program(PYTHON3)
get_filename_component(python_dir "${PYTHON3}" DIRECTORY)
vcpkg_add_to_path("${python_dir}")
# (a step of the build asks GN for the headers)
vcpkg_find_acquire_program(GN)
file(CREATE_LINK "${GN}" "${SOURCE_PATH}/bin/gn" SYMBOLIC)

# lua: DEPS does not name it
string(JOIN " " options
    "cc=\"${vcc_bin}/vcc\" cxx=\"${vcc_bin}/v++\" ar=\"ar\""
    "is_official_build=false is_debug=false"
    "extra_cflags_cc=[\"-stdlib=vroom\"] extra_ldflags=[\"-stdlib=vroom\"]"
    "skia_enable_graphite=true skia_use_vulkan=true skia_use_egl=true"
    "skia_compile_modules=true skia_use_bidi=true skia_use_libgrapheme=true skia_use_libjxl_decode=true"
    "skia_use_lua=false")
vcpkg_configure_gn(SOURCE_PATH "${SOURCE_PATH}" OPTIONS_RELEASE "${options}")
vcpkg_build_ninja(TARGETS all)

set(dm "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel/dm")
vcpkg_execute_required_process(
    COMMAND "${dm}" --src tests gm --config 8888 --nogpu --resourcePath "${SOURCE_PATH}/resources"
    WORKING_DIRECTORY "${SOURCE_PATH}"
    LOGNAME test-${TARGET_TRIPLET})
file(INSTALL "${dm}" DESTINATION "${CURRENT_PACKAGES_DIR}/tools/${PORT}" USE_SOURCE_PERMISSIONS)
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
