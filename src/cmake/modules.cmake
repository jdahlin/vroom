# The modules and the object groups the tools share.  After sources.cmake.
# ---- modules: their files, each compiled alone ----
# A module's internal header is parsed once (precompiled): the headers are ~30 %
# of a file's compile time.
set(vir_PCH vir/vir-internal.h)
# NAME_importers_SRC, of NAME_SRC: the files that import C++ modules, as the group mod_NAME_importers
function(vcc_module name)
  cmake_parse_arguments(PARSE_ARGV 1 A "" "" "FLAGS")
  set(files ${${name}_SRC})
  set(groups mod_${name})
  if(${name}_importers_SRC)
    list(REMOVE_ITEM files ${${name}_importers_SRC})
    vcc_objects(mod_${name}_importers SOURCES ${${name}_importers_SRC} FLAGS ${A_FLAGS})
    list(APPEND groups mod_${name}_importers)
  endif()
  vcc_objects(mod_${name} SOURCES ${files} FLAGS ${A_FLAGS})
  if(${name}_PCH)
    foreach(group IN LISTS groups)
      target_precompile_headers(${group} PRIVATE "${SRC}/${${name}_PCH}")
    endforeach()
  endif()
endfunction()
foreach(m cc diag pp codegen as obj vir)
  vcc_module(${m})
endforeach()
vcc_module(cplusplus FLAGS ${CPLUSPLUS_FLAGS})
vcc_module(rust FLAGS ${CPLUSPLUS_FLAGS})
# the library and its front ends (src/vroom/README.md)
vcc_module(vroom)
vcc_module(command)

# ---- object groups shared by the tools ----
vcc_objects(lib SOURCES ${LIB_SRC})
vcc_objects(lex SOURCES ${LEX_SRC})
set(LEX_OBJECT "")
if(LEX_ASM)
  vcc_objects(lex_asm SOURCES ${LEX_ASM})
  set(LEX_OBJECT lex_asm)
  # (compile_commands.json lists C and C++ only, as `make compile-commands` did)
  set_target_properties(lex_asm PROPERTIES EXPORT_COMPILE_COMMANDS OFF)
endif()
vcc_objects(as_files SOURCES ${AS_FILES})
vcc_objects(pp_files SOURCES ${PP_SRC})
vcc_objects(vira SOURCES ${VIRA_SRC})
vcc_objects(mod_gen SOURCES ${gen_SRC})

vcc_objects(ld_files SOURCES ${LD_SRC})
set(AS_OBJ as_files mod_as mod_obj obj_interface as_interface)
set(PP_OBJ pp_files mod_cc cc_interface mod_diag diag_interface mod_pp pp_interface mod_codegen codegen_interface mod_codegen_importers mod_vir vir_interface
  mod_gen vira mod_cplusplus cplusplus_interface mod_rust rust_interface)
# the ELF linker with main() for vlink, and without it (ld_main) for vtest
vcc_objects(ld_parts SOURCES ${LD_PARTS})
vcc_objects(ld_main SOURCES ld/vlink-main.cpp FLAGS -DVLD_MAIN)
set(VLINK_LD ld_parts ld_main ld_interface)
set(LD_LIB ld_parts ld_interface)
# all that compiles, links and reads a command line
set(VROOM_OBJ mod_vroom mod_command lex lib ${LEX_OBJECT} ${AS_OBJ} ${PP_OBJ} ${LD_LIB} ld_files)
