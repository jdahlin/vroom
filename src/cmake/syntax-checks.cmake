# cplusplus-check and vcc-cxx-check: each file alone.
if(NOT MSVC) # the syntax checks and the fuzzers use clang's flags
# ---- each file alone: cplusplus-check, vcc-cxx-check ----
function(vcc_syntax_check target)
  cmake_parse_arguments(PARSE_ARGV 1 A "" "" "SOURCES;FLAGS;TOOLS")
  set(stamps "")
  foreach(f IN LISTS A_SOURCES)
    set(stamp "${CMAKE_BINARY_DIR}/${target}/${f}.ok")
    # the compiler writes the headers it read (a depfile): a header edit rechecks
    # every file that includes it (IMPLICIT_DEPENDS is ignored by Ninja)
    add_custom_command(OUTPUT "${stamp}"
      COMMAND ${A_FLAGS} -MD -MF "${stamp}.d" -MT "${stamp}" "${SRC}/${f}"
      COMMAND ${CMAKE_COMMAND} -E touch "${stamp}"
      DEPENDS "${SRC}/${f}" builtin-registrations ${A_TOOLS}
      DEPFILE "${stamp}.d"
      COMMENT "${target}: ${f}" VERBATIM)
    list(APPEND stamps "${stamp}")
  endforeach()
  add_custom_target(${target} DEPENDS ${stamps})
endfunction()
set(inc_flags "")
foreach(d IN LISTS vcc_includes)
  list(APPEND inc_flags "-I${d}")
endforeach()
# the C++ front end's files are read by vcc's own v++ (no other compiler runs in
# the tests): its warnings are -Wold-style-cast (also in the headers written in
# C's style, which switch it off with #pragma GCC diagnostic), -Wlambda-escape,
# -Wglobal-constructors, -Wexit-time-destructors (the lowering knows what is code, so -c) and -Werror
set(cplusplus_check_flags ${OUT}/v++ -x c++ ${cxx_dialect} ${inc_flags} -fno-rtti -Wold-style-cast ${vcc_werror_flag} -Wlambda-escape -Wglobal-constructors -Wexit-time-destructors -c -o /dev/null)
vcc_syntax_check(cplusplus-check SOURCES ${cplusplus_SRC} ${cxxlower_SRC} TOOLS v++
  FLAGS ${cplusplus_check_flags})
# the same with the v++ already built (CI's test downloads the build and must not rebuild it)
vcc_syntax_check(cplusplus-check-prebuilt SOURCES ${cplusplus_SRC} ${cxxlower_SRC}
  FLAGS ${cplusplus_check_flags})
vcc_glob(bin_SRC bin/*/*.cpp)
set(cxx_check_SRC ${as_SRC} ${AS_FILES} ${obj_SRC} ${LIB_SRC} ${LEX_SRC} ${PP_SRC}
  ${cc_SRC} ${pp_SRC} ${codegen_SRC} ${driver_SRC} ${vir_SRC} ${gen_SRC} ${VIRA_SRC}
  vir/synthetic-target.cpp ${LD_SRC} ${ld_SRC} ${bin_SRC} port/darwin/pmc.cpp)
list(REMOVE_DUPLICATES cxx_check_SRC)
list(SORT cxx_check_SRC)
set(check_flags -Wpedantic -Werror -ferror-limit=0 -fsyntax-only)
vcc_syntax_check(vcc-cxx-check-c SOURCES ${cxx_check_SRC}
  FLAGS ${CMAKE_C_COMPILER} -x c -std=c11 ${vcc_fast} ${inc_flags} -Wc++-compat ${check_flags})
vcc_syntax_check(vcc-cxx-check-cxx SOURCES ${cxx_check_SRC}
  FLAGS ${CMAKE_CXX_COMPILER} -x c++ ${cxx_dialect} ${vcc_fast} ${inc_flags} ${check_flags})
add_custom_target(vcc-cxx-check DEPENDS vcc-cxx-check-c vcc-cxx-check-cxx)
endif()
