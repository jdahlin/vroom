# vcc_objects() and vcc_tool().  After flags.cmake.
# The library headers most files include: precompiled with clang for each group of eight files or more, 18 % of the
# instructions of a build from scratch.  Headers of vcc's own are in module files.  Not with v++, which reads the header
# again at each use (doc/PLAN-pch.md): building itself so took 7 % more instructions.  A file still includes what it
# uses: v++, GCC and cl compile it without these.
# Not with libc++ (macOS) either: with them and a module, clang 23 finds no operator== for std::string_view in
# arch/wasm/vir/function.cpp.
include(CheckCXXSymbolExists)
check_cxx_symbol_exists(_LIBCPP_VERSION "version" vcc_libcxx)
set(standard_headers "<algorithm$<ANGLE-R>" "<array$<ANGLE-R>" "<atomic$<ANGLE-R>" "<optional$<ANGLE-R>"
  "<string_view$<ANGLE-R>" "<stdio.h$<ANGLE-R>" "<stdlib.h$<ANGLE-R>" "<string.h$<ANGLE-R>")
# What ccache has to be told to take a file with a precompiled header: vcc_precompile_header()
set(ccache_sloppiness "CCACHE_SLOPPINESS=pch_defines,time_macros")

# One group of objects with vcc's flags; FLAGS is the Makefile's XFLAGS
function(vcc_objects name)
  cmake_parse_arguments(PARSE_ARGV 1 A "NO_FAST;UNITY" "" "SOURCES;FLAGS")
  add_library(${name} OBJECT ${A_SOURCES})
  target_include_directories(${name} PRIVATE ${vcc_includes})
  if(A_NO_FAST)
    set(flags ${vcc_cflags})
  else()
    set(flags ${vcc_fast} ${lto})
  endif()
  if(NOT A_UNITY)
    list(APPEND flags ${file_maps})
  endif()
  target_compile_options(${name} PRIVATE
    $<$<COMPILE_LANGUAGE:CXX>:${cxx_dialect} ${flags} ${A_FLAGS}>)
  # (for ccache, see vcc_precompile_header(); in every group, as CMake compiles a module again for an importer whose
  # options are not the module's)
  if(vcc_clang AND CMAKE_CXX_COMPILER_LAUNCHER)
    target_compile_options(${name} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:SHELL:-Xclang -fno-pch-timestamp>")
  endif()
  add_dependencies(${name} builtin-registrations)
  list(LENGTH A_SOURCES count)
  if(vcc_clang AND NOT vcc_self_hosted AND NOT vcc_libcxx AND count GREATER_EQUAL 8)
    foreach(header IN LISTS standard_headers)
      vcc_precompile_header(${name} "${header}")
    endforeach()
  endif()
endfunction()

# HEADER is precompiled for the C++ files of the object group `group`.  ccache takes a compile with a precompiled header
# only when told that what it cannot see in one, macros and __DATE__, does not matter (the header's own file is hashed);
# clang's has the time of each file it read, unless -fno-pch-timestamp leaves it out: two builds then make the same one.
function(vcc_precompile_header group header)
  target_precompile_headers(${group} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:${header}>")
  if(vcc_clang AND CMAKE_CXX_COMPILER_LAUNCHER)
    set_target_properties(${group} PROPERTIES CXX_COMPILER_LAUNCHER
      "${CMAKE_COMMAND};-E;env;${ccache_sloppiness};${CMAKE_CXX_COMPILER_LAUNCHER}")
  endif()
endfunction()

# GCC 15 fails internally on glibc's inline functions of _FORTIFY_SOURCE, a default of some distributions, when a
# module gives them, and on some of its own modules unless it reads them whole ("Bad file data").  It also warns of the
# [[nodiscard]] of a class template whose specialization two partitions made.
function(vcc_cxx_module_flags group)
  if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
    target_compile_options(${group} PRIVATE -U_FORTIFY_SOURCE -fno-module-lazy -Wno-attributes)
  endif()
endfunction()

# FILES, the interface unit of a C++ module and its partitions, are compiled in the target `group`
function(vcc_cxx_module_files group)
  list(TRANSFORM ARGN PREPEND "${SRC}/" OUTPUT_VARIABLE files)
  target_sources(${group} PUBLIC FILE_SET CXX_MODULES BASE_DIRS "${SRC}" FILES ${files})
  # (an #include <...> after the module-declaration, in a header, was read before it already)
  if(vcc_clang)
    target_compile_options(${group} PRIVATE -Wno-include-angled-in-module-purview)
  elseif(MSVC)
    target_compile_options(${group} PRIVATE /wd5244)
  endif()
  vcc_cxx_module_flags(${group})
  # (no ccache: a hit would not write the module file)
  set_target_properties(${group} PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES ON CXX_COMPILER_LAUNCHER "")
endfunction()

# A C++ module (doc/PLAN-modules.md, MO7): NAME_interface, the objects of NAME_interface_SRC: DIR/NAME.cppm, the
# interface unit, and DIR/PARTITION.cppm.  The object groups USERS import it; a tool with one of those has
# NAME_interface among its OBJECTS.
function(vcc_cxx_module name)
  cmake_parse_arguments(PARSE_ARGV 1 A "" "" "USERS")
  vcc_objects(${name}_interface)
  vcc_cxx_module_files(${name}_interface ${${name}_interface_SRC})
  vcc_cxx_module_users(${name} ${A_USERS})
endfunction()

# The object groups ARGN import the module NAME.  Only such groups are scanned.  ccache does not hash module files by
# itself, a changed interface would be a hit: ccache-importer.cmake tells it of clang's, and other compilers' importers go
# without it.
function(vcc_cxx_module_users name)
  foreach(user IN LISTS ARGN)
    target_link_libraries(${user} PRIVATE ${name}_interface)
    vcc_cxx_module_flags(${user})
    set_target_properties(${user} PROPERTIES CXX_STANDARD 23 CXX_SCAN_FOR_MODULES ON)
    if(vcc_clang AND CMAKE_CXX_COMPILER_LAUNCHER)
      set_target_properties(${user} PROPERTIES CXX_COMPILER_LAUNCHER
        "${CMAKE_COMMAND};-E;env;${ccache_sloppiness};${CMAKE_COMMAND};-P;${SRC}/cmake/ccache-importer.cmake;--;${CMAKE_CXX_COMPILER_LAUNCHER}")
    else()
      set_target_properties(${user} PROPERTIES CXX_COMPILER_LAUNCHER "")
    endif()
  endforeach()
endfunction()

# A tool linked with the C driver (vcc links no C++ library)
function(vcc_tool name)
  cmake_parse_arguments(PARSE_ARGV 1 A "HOST_LIBS" "OUTPUT_NAME" "OBJECTS;LINK_FLAGS")
  add_executable(${name})
  foreach(lib IN LISTS A_OBJECTS)
    target_sources(${name} PRIVATE $<TARGET_OBJECTS:${lib}>)
  endforeach()
  if(NOT MSVC)
    set_target_properties(${name} PROPERTIES LINKER_LANGUAGE C)
  endif()
  if(A_OUTPUT_NAME)
    set_target_properties(${name} PROPERTIES OUTPUT_NAME ${A_OUTPUT_NAME})
  endif()
  if(A_LINK_FLAGS)
    target_link_options(${name} PRIVATE ${A_LINK_FLAGS})
  else()
    target_link_options(${name} PRIVATE ${vcc_ldflags} ${pthread_flag})
  endif()
  # at the sanitizers' -O1, string_view::substr keeps its check of the range, whose throw is in the C++ library
  if(VCC_SANITIZE)
    target_link_libraries(${name} PRIVATE $<IF:$<PLATFORM_ID:Darwin>,c++,stdc++>)
  endif()
  if(A_HOST_LIBS)
    target_link_libraries(${name} PRIVATE ${host_libs})
  endif()
endfunction()
