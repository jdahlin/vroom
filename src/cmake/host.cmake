# The host: its CPU and OS, the compiler's resource directory, the CPU flags.
# ---- host ----
set(host_arch "${CMAKE_SYSTEM_PROCESSOR}") # (the target: the host's own unless cross-compiling)
if(host_arch STREQUAL "arm64")
  set(host_arch aarch64)
elseif(host_arch STREQUAL "AMD64")
  set(host_arch x86_64)
endif()
if(CMAKE_HOST_WIN32)
  set(host_defs "")
  set(host_libs kernel32 user32 psapi ws2_32)
  set(host_cpu_default "")
elseif(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
  # no clang's headers: vroom's own, laid out as an installed vroom has them (bin/v++/process-line.cpp)
  file(MAKE_DIRECTORY "${CMAKE_BINARY_DIR}/resource")
  file(CREATE_LINK "${SRC}/headers" "${CMAKE_BINARY_DIR}/resource/headers" SYMBOLIC)
  set(host_defs -D_DARWIN_C_SOURCE "-DVCC_RESDIR=\"${CMAKE_BINARY_DIR}/resource/include\"")
  set(host_libs "")
  set(host_cpu_default -mcpu=apple-m1)
  set(llvm_root /opt/homebrew/opt/llvm)
else()
  if(vcc_clang)
    execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-resource-dir
      OUTPUT_VARIABLE resource_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
    set(resource_inc "${resource_dir}/include")
  else()
    # gcc has no resource directory, and its intrinsic headers use extensions
    # vcc does not parse: the headers vcc compiles against are clang's, when
    # clang is installed (build time only); else gcc's private include directory
    find_program(vcc_resource_clang NAMES clang clang-23 clang-22 clang-21 clang-20)
    set(resource_dir "")
    if(vcc_resource_clang)
      execute_process(COMMAND "${vcc_resource_clang}" -print-resource-dir
        OUTPUT_VARIABLE resource_dir OUTPUT_STRIP_TRAILING_WHITESPACE)
      set(resource_inc "${resource_dir}/include")
    endif()
    if(NOT resource_dir)
      execute_process(COMMAND "${CMAKE_C_COMPILER}" -print-file-name=include
        OUTPUT_VARIABLE resource_inc OUTPUT_STRIP_TRAILING_WHITESPACE)
      set(resource_dir "${resource_inc}")
    endif()
  endif()
  if(NOT resource_dir)
    message(FATAL_ERROR "${CMAKE_C_COMPILER} printed no resource directory: vcc needs the compiler's headers (stddef.h)")
  endif()
  get_filename_component(compiler_real "${CMAKE_C_COMPILER}" REALPATH)
  get_filename_component(llvm_bin "${compiler_real}" DIRECTORY)
  get_filename_component(llvm_root "${llvm_bin}" DIRECTORY)
  # laid out as an installed vroom has them (bin/v++/process-line.cpp): that compiler's headers in include/, vroom's
  # own in headers/, which arm64 searches first.  Beside the tools: a CI job that takes them from another job's artifact
  # has the headers with them
  file(MAKE_DIRECTORY "${OUT}/resource")
  file(CREATE_LINK "${SRC}/headers" "${OUT}/resource/headers" SYMBOLIC)
  file(CREATE_LINK "${resource_inc}" "${OUT}/resource/include" SYMBOLIC)
  if(EXISTS "${resource_dir}/lib") # (its libraries, by target)
    file(CREATE_LINK "${resource_dir}/lib" "${OUT}/resource/lib" SYMBOLIC)
  endif()
  set(host_defs -D_GNU_SOURCE "-DVCC_RESDIR=\"${OUT}/resource/include\""
    "-DVROOM_LLVM_BIN=\"${llvm_root}/bin\"")
  set(host_libs m)
  if(host_arch STREQUAL "x86_64")
    # CRC32C and AVX lexer paths dispatch at run time
    set(host_cpu_default -march=x86-64 -mtune=generic)
  else()
    # Apple cores (implementer 0x61: a VM on a Mac, Asahi) report no CPU part,
    # so -mcpu=native falls back to generic; name the core instead
    file(STRINGS /proc/cpuinfo apple_core REGEX "implementer.*0x61" LIMIT_COUNT 1)
    if(apple_core)
      set(host_cpu_default -mcpu=apple-m1)
    else()
      set(host_cpu_default -mcpu=native)
    endif()
  endif()
endif()
if(VCC_HOST_CPU)
  separate_arguments(host_cpu UNIX_COMMAND "${VCC_HOST_CPU}")
else()
  set(host_cpu ${host_cpu_default})
endif()
