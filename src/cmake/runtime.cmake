# The run-time libraries: libvcc.a and vccrt.lib.
# ---- libvcc.a: what vcc's own link of a host program needs of GCC's libgcc and
# crtbegin.o on x86-64 Linux (128-bit division and float conversions, __dso_handle, the unwinder), from src/runtime
# (the sources of libvccrt.a)
set(libvcc_dep "")
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  add_library(libvcc STATIC runtime/integer-divide.c runtime/integer-float-convert.c
    runtime/float-rounding.c runtime/float-encoding.c runtime/linux/dso-handle.c
    runtime/linux/unwind.c runtime/linux/unwind-x86_64.S)
  set_target_properties(libvcc PROPERTIES OUTPUT_NAME vcc ARCHIVE_OUTPUT_DIRECTORY "${OUT}")
  target_compile_options(libvcc PRIVATE -Wall -Wextra ${vcc_werror_flag} -O2 -ffreestanding -fno-builtin -fno-stack-protector -nostdinc)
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

# vccrt.lib for x86_64-pc-windows-msvc: the helpers generated code calls, compiled by v++, archived by lib.exe,
# found by vlink beside itself.  Also on Linux (a host that builds the Windows target's programs for Wine),
# where the archive is ar's
set(vccrt_msvc_dep "")
if((MSVC OR CMAKE_SYSTEM_NAME STREQUAL "Linux") AND NOT CMAKE_CROSSCOMPILING) # (it runs the v++ just built)
  set(vccrt_objects "")
  foreach(helper integer-divide.c integer-shift.c integer-float-convert.c integer-power.c small-float-convert.c
      complex-arithmetic.c float-rounding.c float-encoding.c quad-arithmetic.c quad-compare.c quad-convert.c
      real-math.c libc-missing.c bzero.c cxa-support.c cpu-model.c cpuid.S stack-probe.S seh-handler.c seh-pad.S)
    set(object "${CMAKE_BINARY_DIR}/vccrt/${helper}.obj")
    add_custom_command(OUTPUT "${object}"
      COMMAND ${CMAKE_COMMAND} -E make_directory "${CMAKE_BINARY_DIR}/vccrt"
      COMMAND "${OUT}/v++${CMAKE_EXECUTABLE_SUFFIX}" --target=x86_64-pc-windows-msvc -O2 -ffreestanding -fno-builtin -c
              "${SRC}/runtime/${helper}" -o "${object}"
      DEPENDS v++ "${SRC}/runtime/${helper}" "${SRC}/runtime/runtime-internal.h" VERBATIM)
    list(APPEND vccrt_objects "${object}")
  endforeach()
  if(MSVC)
    set(vccrt_archive "${CMAKE_AR}" /nologo "/OUT:${OUT}/vccrt.lib")
  else()
    set(vccrt_archive "${CMAKE_AR}" rcs "${OUT}/vccrt.lib")
  endif()
  add_custom_command(OUTPUT "${OUT}/vccrt.lib"
    COMMAND ${CMAKE_COMMAND} -E remove -f "${OUT}/vccrt.lib"
    COMMAND ${vccrt_archive} ${vccrt_objects}
    DEPENDS ${vccrt_objects} VERBATIM)
  add_custom_target(vccrt-msvc DEPENDS "${OUT}/vccrt.lib")
  set(vccrt_msvc_dep vccrt-msvc)
  if(TARGET vtest)
    add_dependencies(vtest vccrt-msvc) # (the images vtest links take vccrt.lib)
  endif()
endif()
