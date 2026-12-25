# The source files of every module and tool, for every host: CMakeLists.txt (clang) and msvc.cmake (cl) include this
# one file, so a new file is listed once.  Paths are relative to src/; what depends on the host or the compiler (the
# lexer's assembly, flags, precompiled headers) stays with the includer.
set(SRC "${CMAKE_CURRENT_SOURCE_DIR}")
macro(vcc_glob var)
  set(vcc_glob_patterns "")
  foreach(pattern ${ARGN})
    list(APPEND vcc_glob_patterns "${SRC}/${pattern}")
  endforeach()
  if(CMAKE_SCRIPT_MODE_FILE) # cmake -P (print-sources.cmake): no project to reconfigure
    file(GLOB ${var} RELATIVE "${SRC}" ${vcc_glob_patterns})
  else()
    file(GLOB ${var} RELATIVE "${SRC}" CONFIGURE_DEPENDS ${vcc_glob_patterns})
  endif()
  list(SORT ${var})
endmacro()
set(AS_FILES arch/a64/as/enc.cpp platform/darwin/macho.cpp)
set(as_SRC as/as.cpp as/symbol.cpp as/expression.cpp as/section.cpp as/data-directives.cpp
  as/macro.cpp as/conditional.cpp as/call-frame-information.cpp as/variable-items.cpp
  as/dwarf-line-table.cpp as/coff-directives.cpp platform/darwin/apple-dialect-translate.cpp
  arch/a64/as/parse.cpp arch/x64/as/asm.cpp arch/x64/as/sys.cpp arch/x64/as/gpr.cpp
  arch/x64/as/x87.cpp arch/x64/as/sse.cpp arch/x64/as/avx.cpp arch/x64/as/intel.cpp)
set(common_SRC common/archive-reader.cpp common/constant-arithmetic.cpp
  common/fail.cpp common/response-files.cpp
  common/intern.cpp common/digest-xxh3.cpp common/digest-blake3.cpp common/digest-sha256.cpp
  common/itanium-demangle.cpp)
set(port_SRC port/reserve.cpp port/page-snapshot.cpp port/crc32c.cpp port/stack-guard.cpp port/fault.cpp port/job-regions.cpp port/task.cpp port/pure-virtual.cpp port/msvc-toolchain.cpp)
if(CMAKE_HOST_WIN32)
  list(APPEND port_SRC port/windows/directory.cpp)
endif()
set(LIB_SRC ${common_SRC} ${port_SRC})
set(LEX_SRC frontend/lex/lex.cpp frontend/c/keywords.cpp)
set(PP_SRC frontend/pp/dircache.cpp driver/declaration-cache.cpp)
vcc_glob(vir_pass vir/pass/*.cpp)
set(vir_SRC vir/opcode-table.cpp vir/vir.cpp vir/print.cpp vir/parse.cpp vir/verify.cpp
  vir/slot-colouring.cpp vir/coroutine.cpp vir/facts.cpp vir/layout.cpp vir/loops.cpp vir/compact.cpp vir/dead-values.cpp vir/alias.cpp vir/edit.cpp vir/inline.cpp vir/known-bits.cpp vir/byte-shuffle.cpp vir/interpret.cpp vir/pass-list.cpp ${vir_pass})
set(VIRA_SRC vir/dying-reloads.cpp vir/register-allocation.cpp vir/register-allocation-check.cpp vir/debug-locations.cpp
  vir/register-allocation-print.cpp)
set(obj_SRC obj/obj.cpp arch/a64/obj/fixup.cpp arch/x64/obj/fixup.cpp platform/linux/elf.cpp
  platform/win/coff.cpp platform/win/unwind.cpp)
vcc_glob(cc_SRC frontend/c/*.cpp)
list(REMOVE_ITEM cc_SRC frontend/c/keywords.cpp frontend/c/replay.cpp)
list(APPEND cc_SRC frontend/c/replay.cpp)
vcc_glob(driver_SRC driver/*.cpp)
list(REMOVE_ITEM driver_SRC driver/declaration-cache.cpp)
vcc_glob(pp_files frontend/pp/*.cpp)
list(REMOVE_ITEM pp_files frontend/pp/dircache.cpp)
vcc_glob(diag_files diag/*.cpp)
set(pp_SRC ${pp_files} ${diag_files})
set(codegen_globs codegen/*.cpp codegen/opt/*.cpp codegen/rec/*.cpp codegen/flow/*.cpp
  arch/a64/codegen/*.cpp arch/a64/vir/*.cpp)
list(APPEND codegen_globs codegen/walk/*.cpp arch/x64/codegen/*.cpp arch/x64/vir/*.cpp codegen/vir/*.cpp)
# (the Makefile's $(wildcard) sorts within each pattern, in pattern order)
set(codegen_SRC "")
foreach(g IN LISTS codegen_globs)
  vcc_glob(part ${g})
  list(APPEND codegen_SRC ${part})
endforeach()
vcc_glob(gen_SRC codegen/gen/*.cpp)
# the C emitter (CEmitter: symbols, definitions, vtables, static storage), built apart
set(cxxlower_SRC "")
foreach(f definitions.cpp exceptions.cpp initialization.cpp psabi.cpp statements.cpp static-storage.cpp symbols.cpp typeinfo.cpp values.cpp virtual-bases.cpp vtables.cpp)
  list(APPEND cxxlower_SRC frontend/cplusplus/emit/${f})
endforeach()
set(cplusplus_SRC "")
foreach(g frontend/cplusplus/*/*.cpp frontend/cplusplus/parser/*/*.cpp
          frontend/cplusplus/sema/*/*.cpp
          frontend/cplusplus/sema2/*/*.cpp frontend/cplusplus/sema2/*/*/*.cpp
          frontend/cplusplus/ext/*/*.cpp frontend/cplusplus/sema/ext/*/*.cpp frontend/cplusplus/parser/ext/*/*.cpp
          frontend/cplusplus/abi/*/*.cpp frontend/cplusplus/abi/*/*/*.cpp)
  vcc_glob(part ${g})
  list(APPEND cplusplus_SRC ${part})
endforeach()
list(REMOVE_ITEM cplusplus_SRC ${cxxlower_SRC})
vcc_glob(rust_SRC frontend/rust/*.cpp)
# the ELF linker's parts, in the order ld/ld.cpp includes them
file(STRINGS "${SRC}/ld/ld.cpp" ld_includes REGEX "^#include \"[^\"]*\\.cpp\"$")
set(ld_SRC "")
foreach(line IN LISTS ld_includes)
  string(REGEX REPLACE "^#include \"([^\"]*)\"$" "\\1" f "${line}")
  if(f MATCHES "^\\.\\./(.*)$")
    list(APPEND ld_SRC "${CMAKE_MATCH_1}")
  elseif(f MATCHES "^[a-z][^/]*$")
    list(APPEND ld_SRC "ld/${f}")
  endif()
endforeach()
if(NOT CMAKE_SCRIPT_MODE_FILE)
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ld/ld.cpp)
endif()
set(LD_PARTS ${ld_SRC})
list(REMOVE_ITEM LD_PARTS ld/vlink-main.cpp)
set(LD_SRC ld/objcopy.cpp platform/darwin/macho-linker.cpp platform/win/pe-linker.cpp)

