# The compiler launcher of the files that import C++ modules with clang (vcc_cxx_module_users):
#
#     cmake -P ccache-importer.cmake -- CCACHE COMPILER ARGUMENT...
#
# ccache does not hash the module files a compile reads: a changed interface would be a hit.  It is told of them in
# CCACHE_EXTRAFILES, those this file imports, directly or not: -fmodule-file= in the @OBJECT.modmap CMake writes before the
# compile.  Not all of the module's: ninja may not have built the others yet, and ccache caches nothing when one is missing.
set(command "")
set(read "")
set(at 0)
while(NOT CMAKE_ARGV${at} STREQUAL "--")
  math(EXPR at "${at} + 1")
endwhile()
math(EXPR at "${at} + 1")
while(at LESS CMAKE_ARGC)
  set(argument "${CMAKE_ARGV${at}}")
  if(argument MATCHES "^@(.*\\.modmap)$")
    file(STRINGS "${CMAKE_MATCH_1}" lines REGEX "^-fmodule-file=")
    foreach(line IN LISTS lines)
      if(NOT line MATCHES "^-fmodule-file=\"?[^=]+=([^\"]+)\"?$")
        message(FATAL_ERROR "${CMAKE_MATCH_1}: no module file in '${line}'")
      endif()
      list(APPEND read "${CMAKE_MATCH_1}")
    endforeach()
  endif()
  string(REPLACE ";" "\\;" argument "${argument}")
  list(APPEND command "${argument}")
  math(EXPR at "${at} + 1")
endwhile()

if(NOT CMAKE_HOST_WIN32)
  list(JOIN read ":" read)
endif()
set(ENV{CCACHE_EXTRAFILES} "${read}")
execute_process(COMMAND ${command} RESULT_VARIABLE result)
if(NOT result EQUAL 0)
  # (the compiler has said why)
  if(result MATCHES "^[0-9]+$" AND CMAKE_VERSION VERSION_GREATER_EQUAL 3.29)
    cmake_language(EXIT ${result})
  endif()
  message(FATAL_ERROR "the compiler failed: ${result}")
endif()
