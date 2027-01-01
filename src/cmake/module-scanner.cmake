# The clang-scan-deps in the directory of the clang++ that compiles.  CMake looks for clang-scan-deps-23 everywhere before
# clang-scan-deps, so LLVM's own build of clang 23 was paired with the distribution's scanner, which looks for the
# headers of its own clang.  Without one beside the compiler, CMake's search decides.
if(NOT DEFINED CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS)
  set(vcc_compiler "${CMAKE_CXX_COMPILER}")
  if(vcc_compiler STREQUAL "")
    set(vcc_compiler "$ENV{CXX}")
  endif()
  find_program(vcc_compiler_path NAMES "${vcc_compiler}" NO_CACHE)
  if(vcc_compiler_path)
    file(REAL_PATH "${vcc_compiler_path}" vcc_compiler_path)
    cmake_path(GET vcc_compiler_path FILENAME vcc_compiler_name)
    cmake_path(GET vcc_compiler_path PARENT_PATH vcc_compiler_directory)
    # (not ccache or another program that stands in for the compiler)
    if(vcc_compiler_name MATCHES "^clang" AND EXISTS "${vcc_compiler_directory}/clang-scan-deps")
      set(CMAKE_CXX_COMPILER_CLANG_SCAN_DEPS "${vcc_compiler_directory}/clang-scan-deps" CACHE FILEPATH
          "The module scanner")
    endif()
  endif()
endif()
