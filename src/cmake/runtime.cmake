# The run-time libraries: libvcc.a and vccrt.lib.
# ---- libvcc.a: what vcc's own link of a host program needs of GCC's libgcc and
# crtbegin.o on x86-64 and arm64 Linux (the helpers, __dso_handle and the destructors of a closed library, the
# unwinder), from src/runtime.  Hidden: each image has its own copy
set(libvcc_dep "")
set(libvcc_sources integer-divide.c integer-shift.c integer-bits.c integer-float-convert.c integer-power.c
  small-float-convert.c complex-arithmetic.c real-math.c float-rounding.c float-encoding.c quad-arithmetic.c
  quad-compare.c quad-convert.c linux/dso-handle.c linux/unwind.c)
set(libvcc_sources_x86_64 cpu-model.c cpuid.S linux/unwind-x86_64.S)
set(libvcc_sources_aarch64 linux/unwind-aarch64.S linux/outline-atomics.c linux/outline-atomics-aarch64.S)
set(libvcc_cpu "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  set(libvcc_cpu x86_64)
elseif(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
  set(libvcc_cpu aarch64)
endif()
if(libvcc_cpu)
  set(sources ${libvcc_sources} ${libvcc_sources_${libvcc_cpu}})
  list(TRANSFORM sources PREPEND runtime/)
  add_library(libvcc STATIC ${sources})
  set_target_properties(libvcc PROPERTIES OUTPUT_NAME vcc ARCHIVE_OUTPUT_DIRECTORY "${OUT}"
    POSITION_INDEPENDENT_CODE ON)
  target_compile_options(libvcc PRIVATE -Wall -Wextra ${vcc_werror_flag} -O2 -ffreestanding -fno-builtin -fno-stack-protector -nostdinc
    -ffp-contract=off -fvisibility=hidden)
  target_include_directories(libvcc PRIVATE runtime)
  if(CMAKE_C_COMPILER_ID STREQUAL "GNU")
    # (priorities up to 100 are the implementation's, which this library is: outline-atomics.c)
    target_compile_options(libvcc PRIVATE -Wno-prio-ctor-dtor)
  endif()
  set(libvcc_dep libvcc)
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin")
  # macOS arm64: libvcc.a beside the tools, the helpers libSystem lacks (___truncsfbf2 ...), linked into every
  # program by vlink's Mach-O linker (members only for the symbols a program leaves undefined)
  add_library(libvcc STATIC runtime/small-float-convert.c runtime/float-rounding.c runtime/float-encoding.c
    runtime/complex-arithmetic.c runtime/real-math.c runtime/libm-apple.c)
  add_dependencies(vlink libvcc) # (it links the archive beside itself)
  set_target_properties(libvcc PROPERTIES OUTPUT_NAME vcc ARCHIVE_OUTPUT_DIRECTORY "${OUT}")
  target_compile_options(libvcc PRIVATE -Wall -Wextra ${vcc_werror_flag} -O2 -ffreestanding -fno-builtin -fno-stack-protector -nostdinc)
  target_include_directories(libvcc PRIVATE runtime)
  set(libvcc_dep libvcc)
endif()
# ---- libv++.a: the compiled part of vroom's own C++ library (runtime/cxx, headers/cxx), made by v++ itself, whose
# headers only it and clang can read
if(libvcc_cpu AND TARGET v++)
  file(GLOB libvxx_sources CONFIGURE_DEPENDS ${SRC}/runtime/cxx/*.cpp)
  file(GLOB_RECURSE libvxx_headers CONFIGURE_DEPENDS ${SRC}/headers/cxx/*)
  set(libvxx_objects "")
  foreach(source ${libvxx_sources})
    get_filename_component(name ${source} NAME_WE)
    set(object ${CMAKE_CURRENT_BINARY_DIR}/libvxx/${name}.o)
    add_custom_command(OUTPUT ${object}
      COMMAND ${CMAKE_COMMAND} -E make_directory ${CMAKE_CURRENT_BINARY_DIR}/libvxx
      COMMAND v++ -stdlib=vroom -std=c++23 -O2 -fPIC -Wall -Wextra -Werror -c ${source} -o ${object}
      DEPENDS v++ ${source} ${libvxx_headers}
      COMMENT "v++ runtime/cxx/${name}.cpp" VERBATIM)
    list(APPEND libvxx_objects ${object})
  endforeach()
  add_custom_command(OUTPUT ${OUT}/libv++.a
    COMMAND ${CMAKE_COMMAND} -E rm -f ${OUT}/libv++.a
    COMMAND ${CMAKE_AR} rcs ${OUT}/libv++.a ${libvxx_objects}
    DEPENDS ${libvxx_objects} VERBATIM)
  add_custom_target(libvxx ALL DEPENDS ${OUT}/libv++.a)
endif()
if(TARGET vtest AND TARGET libvcc)
  add_dependencies(vtest libvcc) # (the images vtest links take libvcc.a)
endif()

# vccrt.lib for x86_64-pc-windows-msvc, vccrt-arm64.lib for aarch64-pc-windows-msvc: the helpers generated code calls,
# compiled by v++, archived by lib.exe, found by vlink beside itself.  Also on Linux and macOS (hosts that build the
# Windows targets' programs), where the archive is ar's.  libvcc-aarch64.a the same way, for arm64 Linux's programs
# on another CPU (flags: the compiles' own).
# -ffreestanding leaves the unwind tables out, as clang's does: they are asked for, since an exception passes frames
# of the library's handler
function(vccrt_library name suffix triple flags out_target)
  set(objects "")
  foreach(helper ${ARGN})
    set(object "${CMAKE_BINARY_DIR}/${name}/${helper}.obj")
    get_filename_component(directory "${object}" DIRECTORY)
    add_custom_command(OUTPUT "${object}"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${directory}"
      COMMAND "${OUT}/vcc${CMAKE_EXECUTABLE_SUFFIX}" --target=${triple} -O2 -ffreestanding -fno-builtin
              -fasynchronous-unwind-tables ${flags} -c "${SRC}/runtime/${helper}" -o "${object}"
      DEPENDS v++ "${SRC}/runtime/${helper}" "${SRC}/runtime/runtime-internal.h" VERBATIM)
    list(APPEND objects "${object}")
  endforeach()
  if(MSVC)
    set(archive "${CMAKE_AR}" /nologo "/OUT:${OUT}/${name}${suffix}")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin") # (its ranlib leaves COFF members out: no index, which vlink makes itself)
    set(archive "${CMAKE_AR}" rcS "${OUT}/${name}${suffix}")
  else()
    set(archive "${CMAKE_AR}" rcs "${OUT}/${name}${suffix}")
  endif()
  add_custom_command(OUTPUT "${OUT}/${name}${suffix}"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${OUT}/${name}${suffix}"
    COMMAND ${archive} ${objects}
    DEPENDS ${objects} VERBATIM)
  add_custom_target(${name}-archive DEPENDS "${OUT}/${name}${suffix}")
  set(${out_target} ${name}-archive PARENT_SCOPE)
endfunction()

set(vccrt_msvc_dep "")
if(NOT CMAKE_CROSSCOMPILING) # (it runs the v++ just built)
  set(helpers integer-divide.c integer-shift.c integer-bits.c integer-float-convert.c integer-power.c small-float-convert.c
    complex-arithmetic.c float-rounding.c float-encoding.c real-math.c libc-missing.c bzero.c cxa-support.c
    cpu-model.c seh-handler.c)
  if(MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    vccrt_library(vccrt .lib x86_64-pc-windows-msvc "" x64_dep ${helpers} quad-arithmetic.c quad-compare.c quad-convert.c
      cpuid.S stack-probe.S seh-pad.S)
    list(APPEND vccrt_msvc_dep ${x64_dep})
  endif()
  # (arm64 has neither __float128 nor a call to a stack probe)
  vccrt_library(vccrt-arm64 .lib aarch64-pc-windows-msvc "" arm64_dep ${helpers} seh-pad-arm64.S)
  list(APPEND vccrt_msvc_dep ${arm64_dep})
  if(libvcc_cpu STREQUAL "x86_64")
    vccrt_library(libvcc-aarch64 .a aarch64-linux-gnu "-fPIC;-fvisibility=hidden;-ffp-contract=off;-nostdinc" linux_dep
      ${libvcc_sources} ${libvcc_sources_aarch64})
    list(APPEND vccrt_msvc_dep ${linux_dep})
  endif()
  if(TARGET vtest)
    add_dependencies(vtest ${vccrt_msvc_dep}) # (the images vtest links take them)
  endif()
endif()
