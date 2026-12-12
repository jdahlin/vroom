# vcc built by MSVC (cl + link, doc/PLAN-msvc-host.md H5), included by
# CMakeLists.txt when the C++ compiler is cl.  The sources are the objects of
# vpp's --no-unity Linux build (msvc-vpp-sources.txt); the generated builtin
# tables come from a Linux build (VCC_GENERATED_INCLUDE, default
# ../build/linux/src/generated/include) because their generator reads clang's
# .td files.  Each file compiles alone (no unity), -O1 by default.
set(VCC_GENERATED_INCLUDE "${CMAKE_CURRENT_SOURCE_DIR}/../build/linux/src/generated/include"
  CACHE PATH "The generated builtin tables (from a Linux build)")
file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/msvc-vpp-sources.txt" msvc_vpp_sources)
list(FILTER msvc_vpp_sources INCLUDE REGEX "\\.cpp$")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS msvc-vpp-sources.txt)

# the flags are all ours: no build type adds /RTC1, /Od or /EHsc
foreach(lang C CXX)
  set(CMAKE_${lang}_FLAGS "" CACHE STRING "" FORCE)
  foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
    set(CMAKE_${lang}_FLAGS_${cfg} "" CACHE STRING "" FORCE)
  endforeach()
endforeach()

add_executable(vpp ${msvc_vpp_sources})
target_include_directories(vpp PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/include/host-windows"
  "${CMAKE_CURRENT_SOURCE_DIR}/include" "${VCC_GENERATED_INCLUDE}"
  "${CMAKE_CURRENT_SOURCE_DIR}")
set(MSVC_OPT "/O1" CACHE STRING "cl optimization flags")
target_compile_options(vpp PRIVATE /nologo /std:c++latest /permissive- /Zc:__cplusplus
  /Zc:preprocessor /utf-8 /EHs-c- /GR- /W1 /w14700 /w14701 /w14703 /FIhost/posix.h ${MSVC_OPT})
target_compile_definitions(vpp PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX
  _CRT_NONSTDC_NO_DEPRECATE WIN32_LEAN_AND_MEAN VLEX_SCALAR=1
  "VCC_INCDIR=\"${CMAKE_CURRENT_SOURCE_DIR}/headers\"")
target_link_options(vpp PRIVATE /STACK:67108864 /INCREMENTAL:NO)
target_link_libraries(vpp PRIVATE kernel32 user32 psapi ws2_32)

# the other tools: sources from the Linux build's targets (--no-unity), properties as vpp's
function(msvc_tool name)
  file(STRINGS "${CMAKE_CURRENT_SOURCE_DIR}/msvc-${name}-sources.txt" sources)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS msvc-${name}-sources.txt)
  add_executable(${name} ${sources})
  foreach(prop INCLUDE_DIRECTORIES COMPILE_OPTIONS COMPILE_DEFINITIONS LINK_OPTIONS LINK_LIBRARIES)
    get_target_property(value vpp ${prop})
    set_target_properties(${name} PROPERTIES ${prop} "${value}")
  endforeach()
endfunction()
msvc_tool(virtest)
msvc_tool(vlink)
msvc_tool(vasm)
set_source_files_properties(ld/vlink-main.cpp PROPERTIES COMPILE_DEFINITIONS VLD_MAIN)
