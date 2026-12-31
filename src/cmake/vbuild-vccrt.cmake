# vbuild and the MinGW vccrt.  vccrt is a target of its own, not part of vcc.
if(NOT MSVC) # vbuild, vccrt: not on Windows yet
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
# ---- vbuild: a drop-in ninja (doc/PLAN-build.md), hosted C++20 ----
# It compiles by v++'s own program (bin/v++/program.cpp), in processes of itself.
add_executable(vbuild bin/vbuild/main.cpp bin/vbuild/manifest.cpp
  bin/vbuild/build.cpp bin/vbuild/server.cpp bin/vbuild/boundary-server.cpp bin/vbuild/unit-watch.cpp bin/vbuild/choose-prefix.cpp
  bin/vbuild/share-imports.cpp
  bin/vbuild/link.cpp)
foreach(lib vxx_in_process vxx_program driver ${VROOM_OBJ})
  target_sources(vbuild PRIVATE $<TARGET_OBJECTS:${lib}>)
endforeach()
target_include_directories(vbuild PRIVATE "${SRC}/include" "${SRC}/include/host-${host_layer}")
target_compile_options(vbuild PRIVATE -std=c++23 -O2 -g -Wall -Wextra ${vcc_werror_flag} -Wno-missing-field-initializers ${san_flags} -pthread)
target_link_options(vbuild PRIVATE ${vcc_ldflags} -pthread)
target_link_libraries(vbuild PRIVATE ${host_libs})
set_target_properties(vbuild PROPERTIES EXPORT_COMPILE_COMMANDS OFF)
add_dependencies(vcc vbuild)
endif()

# ---- vccrt: libvccrt.a for x86_64-w64-mingw32 (runtime/build.sh) ----
# Windows is switched off (VCC_WIN64=OFF) since 2026-12-03: VIR, the only code
# generator, has no Windows long double yet, so the library does not compile.
option(VCC_WIN64 "build the Windows x64 run-time library (vccrt)" OFF)
if(VCC_WIN64)
set(vccrt_env "")
set(vccrt_deps v++)
if(VCCRT_CC)
  list(APPEND vccrt_env "CC=${VCCRT_CC}")
endif()
if(VCCRT_AR)
  list(APPEND vccrt_env "AR=${VCCRT_AR}")
else()
  list(APPEND vccrt_deps v++ vasm)
endif()
add_custom_target(vccrt
  COMMAND ${CMAKE_COMMAND} -E env ${vccrt_env} "VCC_BIN=${OUT}" sh runtime/build.sh "${OUT}/vccrt"
  DEPENDS ${vccrt_deps} WORKING_DIRECTORY "${SRC}" USES_TERMINAL VERBATIM)
else()
add_custom_target(vccrt
  COMMAND ${CMAKE_COMMAND} -E echo "vccrt: Windows is switched off (-DVCC_WIN64=ON to build it)"
  VERBATIM)
endif()

endif()
