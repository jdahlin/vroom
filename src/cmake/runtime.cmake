# The run-time libraries: libvcc.a and vccrt.lib.
# ---- libvcc.a: what vcc's own link of a host program needs of GCC's libgcc and
# crtbegin.o on x86-64 Linux (the helpers, __dso_handle and the destructors of a closed library, the
# unwinder), from src/runtime.  Hidden but for the unwinder: each image has its own copy
set(libvcc_dep "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  add_library(libvcc STATIC runtime/integer-divide.c runtime/integer-shift.c runtime/integer-bits.c
    runtime/integer-float-convert.c runtime/integer-power.c runtime/small-float-convert.c
    runtime/complex-arithmetic.c runtime/real-math.c runtime/float-rounding.c runtime/float-encoding.c
    runtime/quad-arithmetic.c runtime/quad-compare.c runtime/quad-convert.c runtime/cpu-model.c runtime/cpuid.S
    runtime/linux/dso-handle.c runtime/linux/unwind.c runtime/linux/unwind-x86_64.S)
  set_target_properties(libvcc PROPERTIES OUTPUT_NAME vcc ARCHIVE_OUTPUT_DIRECTORY "${OUT}"
    POSITION_INDEPENDENT_CODE ON)
  target_compile_options(libvcc PRIVATE -Wall -Wextra ${vcc_werror_flag} -O2 -ffreestanding -fno-builtin -fno-stack-protector -nostdinc
    -ffp-contract=off -fvisibility=hidden)
  set_source_files_properties(runtime/linux/unwind.c PROPERTIES COMPILE_OPTIONS -fvisibility=default)
  target_include_directories(libvcc PRIVATE runtime)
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
if(TARGET vtest AND TARGET libvcc)
  add_dependencies(vtest libvcc) # (the images vtest links take libvcc.a)
endif()

# vccrt.lib for x86_64-pc-windows-msvc, vccrt-arm64.lib for aarch64-pc-windows-msvc: the helpers generated code calls,
# compiled by v++, archived by lib.exe, found by vlink beside itself.  Also on Linux and macOS (hosts that build the
# Windows targets' programs), where the archive is ar's.
# -ffreestanding leaves the unwind tables out, as clang's does: they are asked for, since an exception passes frames
# of the library's handler
function(vccrt_library name triple out_target)
  set(objects "")
  foreach(helper ${ARGN})
    set(object "${CMAKE_BINARY_DIR}/${name}/${helper}.obj")
    add_custom_command(OUTPUT "${object}"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/${name}"
      COMMAND "${OUT}/vcc${CMAKE_EXECUTABLE_SUFFIX}" --target=${triple} -O2 -ffreestanding -fno-builtin
              -fasynchronous-unwind-tables -c "${SRC}/runtime/${helper}" -o "${object}"
      DEPENDS v++ "${SRC}/runtime/${helper}" "${SRC}/runtime/runtime-internal.h" VERBATIM)
    list(APPEND objects "${object}")
  endforeach()
  if(MSVC)
    set(archive "${CMAKE_AR}" /nologo "/OUT:${OUT}/${name}.lib")
  elseif(CMAKE_SYSTEM_NAME STREQUAL "Darwin") # (its ranlib leaves COFF members out: no index, which vlink makes itself)
    set(archive "${CMAKE_AR}" rcS "${OUT}/${name}.lib")
  else()
    set(archive "${CMAKE_AR}" rcs "${OUT}/${name}.lib")
  endif()
  add_custom_command(OUTPUT "${OUT}/${name}.lib"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${OUT}/${name}.lib"
    COMMAND ${archive} ${objects}
    DEPENDS ${objects} VERBATIM)
  add_custom_target(${name}-msvc DEPENDS "${OUT}/${name}.lib")
  set(${out_target} ${name}-msvc PARENT_SCOPE)
endfunction()

set(vccrt_msvc_dep "")
if(NOT CMAKE_CROSSCOMPILING) # (it runs the v++ just built)
  set(helpers integer-divide.c integer-shift.c integer-bits.c integer-float-convert.c integer-power.c small-float-convert.c
    complex-arithmetic.c float-rounding.c float-encoding.c real-math.c libc-missing.c bzero.c cxa-support.c
    cpu-model.c seh-handler.c)
  if(MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Linux")
    vccrt_library(vccrt x86_64-pc-windows-msvc x64_dep ${helpers} quad-arithmetic.c quad-compare.c quad-convert.c
      cpuid.S stack-probe.S seh-pad.S)
    list(APPEND vccrt_msvc_dep ${x64_dep})
  endif()
  # (arm64 has neither __float128 nor a call to a stack probe)
  vccrt_library(vccrt-arm64 aarch64-pc-windows-msvc arm64_dep ${helpers} seh-pad-arm64.S)
  list(APPEND vccrt_msvc_dep ${arm64_dep})
  if(TARGET vtest)
    add_dependencies(vtest ${vccrt_msvc_dep}) # (the images vtest links take them)
  endif()
endif()
