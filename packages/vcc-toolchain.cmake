# vcpkg chain-loads this for the *-vcc triplets: v++ (from the vcc build in
# $VCC_BUILD, default build/linux/src of the checkout) is the C and C++ compiler.
if(DEFINED ENV{VCC_BUILD})
  set(_vcc_bin "$ENV{VCC_BUILD}")
else()
  get_filename_component(_vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../build/linux/src" ABSOLUTE)
endif()
set(CMAKE_C_COMPILER   "${_vcc_bin}/v++")
set(CMAKE_CXX_COMPILER "${_vcc_bin}/v++")
