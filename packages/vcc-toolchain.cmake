# vcpkg chain-loads this for the *-vcc triplets: v++ (from the vcc build in
# $VCC_BUILD, default build/linux/src of the checkout) is the C and C++ compiler.
if(DEFINED ENV{VCC_BUILD})
  set(_vcc_bin "$ENV{VCC_BUILD}")
else()
  get_filename_component(_vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../build/linux/src" ABSOLUTE)
endif()
set(CMAKE_C_COMPILER   "${_vcc_bin}/v++")
set(CMAKE_CXX_COMPILER "${_vcc_bin}/v++")
# vcpkg's own linux toolchain (scripts/toolchains/linux.cmake) builds every library with -fPIC, so that static
# libraries link into shared objects (openmpi's plugins, python's modules); this one replaces it
string(APPEND CMAKE_C_FLAGS_INIT " -fPIC ${VCPKG_C_FLAGS} ")
string(APPEND CMAKE_CXX_FLAGS_INIT " -fPIC ${VCPKG_CXX_FLAGS} ")
