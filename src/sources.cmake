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
set(AS_FILES arch/a64/as/enc.cpp arch/a64/as/neon.cpp arch/a64/as/sve.cpp platform/darwin/macho.cpp
  arch/wasm/as/as.cpp arch/wasm/as/instructions.cpp arch/wasm/as/dwarf-line.cpp platform/wasm/wasm.cpp)
set(as_SRC as/as.cpp as/symbol.cpp as/expression.cpp as/section.cpp as/data-directives.cpp
  as/macro.cpp as/conditional.cpp as/call-frame-information.cpp as/compact-unwind.cpp as/variable-items.cpp
  as/dwarf-line-table.cpp as/coff-directives.cpp platform/darwin/apple-dialect-translate.cpp
  arch/a64/as/parse.cpp arch/x64/as/asm.cpp arch/x64/as/sys.cpp arch/x64/as/gpr.cpp
  arch/x64/as/x87.cpp arch/x64/as/sse.cpp arch/x64/as/avx.cpp arch/x64/as/intel.cpp
  arch/x64/as/intel-memory-width.cpp arch/x64/as/tile.cpp)
set(common_SRC common/archive-reader.cpp common/big-integer.cpp common/complex-arithmetic.cpp common/constant-arithmetic.cpp
  common/fail.cpp common/message.cpp
  common/digest-xxh3.cpp common/digest-blake3.cpp common/digest-md5.cpp common/digest-sha256.cpp
  common/inflate.cpp common/itanium-demangle.cpp common/regular-expression.cpp)
set(port_SRC port/failure.cpp port/intern.cpp port/response-files.cpp port/reserve.cpp port/page-snapshot.cpp port/crc32c.cpp port/stack-guard.cpp port/fault.cpp port/job-regions.cpp port/task.cpp port/phase-times.cpp port/pure-virtual.cpp port/msvc-toolchain.cpp port/registry.cpp)
if(CMAKE_HOST_WIN32)
  list(APPEND port_SRC port/windows/directory.cpp)
endif()
set(LIB_SRC ${common_SRC} ${port_SRC})
set(LEX_SRC frontend/lex/character-names.cpp frontend/lex/lex.cpp frontend/lex/literal.cpp frontend/lex/keywords.cpp)
set(PP_SRC frontend/pp/dircache.cpp)
# the C++ modules: DIR/NAME.cppm, the interface unit of the module NAME, and its partitions DIR/PARTITION.cppm,
# what is imported before what imports it
set(diag_interface_SRC diag/diag.cppm diag/internal.cppm)
set(vir_interface_SRC vir/vir.cppm)
set(obj_interface_SRC obj/obj.cppm obj/internal.cppm)
set(as_interface_SRC as/as.cppm as/internal.cppm arch/x64/as/x64.cppm)
set(ld_interface_SRC ld/ld.cppm ld/internal.cppm)
set(pp_interface_SRC frontend/pp/pp.cppm frontend/pp/internal.cppm)
set(cc_interface_SRC frontend/cplusplus/c/cc.cppm frontend/cplusplus/c/internal.cppm)
set(codegen_interface_SRC codegen/codegen.cppm codegen/internal.cppm codegen/function-state.cppm codegen/vir/builder.cppm
  arch/x64/codegen/x64.cppm arch/a64/vir/a64_lowering.cppm arch/x64/vir/x64_lowering.cppm
  arch/wasm/vir/wasm_lowering.cppm)
set(rust_interface_SRC frontend/rust/rust.cppm frontend/rust/internal.cppm frontend/rust/check.cppm
  frontend/rust/lower.cppm)
set(cplusplus_interface_SRC frontend/cplusplus/cplusplus.cppm frontend/cplusplus/internal.cppm
  frontend/cplusplus/sema/syntax/syntax.cppm frontend/cplusplus/sema/model.cppm frontend/cplusplus/sema/context/context.cppm
  frontend/cplusplus/sema/rules/basic/rules_basic.cppm
  frontend/cplusplus/sema/rules/declaration/rules_declaration.cppm
  frontend/cplusplus/sema/rules/expression/rules_expression.cppm
  frontend/cplusplus/sema/rules/conversion/rules_conversion.cppm
  frontend/cplusplus/sema/rules/template/rules_template.cppm frontend/cplusplus/sema/rules/class/rules_class.cppm
  frontend/cplusplus/sema/rules/overload/rules_overload.cppm
  frontend/cplusplus/sema/rules/initialization/rules_initialization.cppm
  frontend/cplusplus/sema/rules/module/rules_module.cppm
  frontend/cplusplus/sema/rules/statement/rules_statement.cppm frontend/cplusplus/sema/lower/lower.cppm
  frontend/cplusplus/sema/sema.cppm)
set(interface_SRC ${rust_interface_SRC} ${cplusplus_interface_SRC} ${cc_interface_SRC} ${codegen_interface_SRC} ${diag_interface_SRC} ${pp_interface_SRC} ${obj_interface_SRC} ${as_interface_SRC} ${ld_interface_SRC} ${vir_interface_SRC})
vcc_glob(vir_pass vir/pass/*.cpp vir/pass/slot-promotion/*.cpp vir/pass/slp/*.cpp)
set(vir_SRC vir/opcode-table.cpp vir/vir.cpp vir/print.cpp vir/parse.cpp vir/binary.cpp vir/verify.cpp
  vir/slot-colouring.cpp vir/stack-protector.cpp vir/coroutine.cpp vir/facts.cpp vir/copies.cpp vir/layout.cpp vir/loops.cpp vir/block-frequency.cpp vir/branch-prediction.cpp vir/compact.cpp vir/dead-values.cpp vir/alias.cpp vir/edit.cpp vir/inline.cpp vir/known-bits.cpp vir/proven-value.cpp vir/byte-shuffle.cpp vir/interpret.cpp vir/pass-list.cpp ${vir_pass})
set(VIRA_SRC vir/dying-reloads.cpp vir/register-allocation.cpp
  vir/register-allocation/state.cpp vir/register-allocation/webs.cpp vir/register-allocation/liveness.cpp vir/register-allocation/registers.cpp
  vir/register-allocation/edge-moves.cpp vir/register-allocation/block-entry.cpp vir/register-allocation/loop-entry.cpp
  vir/register-allocation/assignment.cpp vir/register-allocation/save-point.cpp vir/register-allocation/spill-slots.cpp vir/register-allocation/stores.cpp vir/register-allocation/early-moves.cpp
  vir/register-allocation-check.cpp vir/debug-locations.cpp
  vir/register-allocation-print.cpp)
set(obj_SRC obj/obj.cpp arch/a64/obj/fixup.cpp arch/x64/obj/fixup.cpp platform/linux/elf.cpp
  platform/win/coff.cpp platform/win/unwind.cpp platform/win/unwind-arm64.cpp)
vcc_glob(cc_SRC frontend/cplusplus/c/*.cpp)
vcc_glob(vroom_SRC vroom/*.cpp)
vcc_glob(command_SRC command/*.cpp)
vcc_glob(pp_files frontend/pp/*.cpp)
list(REMOVE_ITEM pp_files frontend/pp/dircache.cpp)
set(pp_SRC ${pp_files})
vcc_glob(diag_SRC diag/*.cpp)
set(codegen_globs codegen/*.cpp codegen/rec/*.cpp
  arch/a64/codegen/*.cpp arch/a64/vir/*.cpp
  arch/wasm/codegen/*.cpp arch/wasm/vir/*.cpp)
list(APPEND codegen_globs arch/x64/codegen/*.cpp arch/x64/vir/*.cpp codegen/vir/*.cpp)
# (the Makefile's $(wildcard) sorts within each pattern, in pattern order)
set(codegen_SRC "")
foreach(g IN LISTS codegen_globs)
  vcc_glob(part ${g})
  list(APPEND codegen_SRC ${part})
endforeach()
vcc_glob(gen_SRC codegen/gen/*.cpp)
# (they ask the code generator for the run-time library's names; virtest has gen/ without them)
list(REMOVE_ITEM gen_SRC codegen/gen/atomic-code.cpp codegen/gen/big-integers.cpp codegen/gen/vector-code.cpp
  codegen/gen/wide-values.cpp)
# C's lowering, above the code generator
vcc_glob(c_lower_SRC frontend/cplusplus/c/lower/*.cpp)
# what includes codegen/gen.h, which imports vir: object groups of their own (functions.cmake, vcc_cxx_module)
set(codegen_importers_SRC arch/a64/codegen/lane-operations.cpp arch/wasm/codegen/lane-operations.cpp arch/x64/codegen/builtin-code.cpp
  arch/x64/codegen/lane-operations.cpp
  arch/x64/codegen/lane-shuffles.cpp codegen/gen/atomic-code.cpp codegen/gen/big-integers.cpp codegen/gen/vector-code.cpp
  codegen/gen/wide-values.cpp)
set(cplusplus_SRC "")
foreach(g frontend/cplusplus/*/*.cpp frontend/cplusplus/parser/*/*.cpp
          frontend/cplusplus/sema/*/*.cpp frontend/cplusplus/sema/*/*/*.cpp
          frontend/cplusplus/ext/*/*.cpp frontend/cplusplus/parser/ext/*/*.cpp)
  vcc_glob(part ${g})
  list(APPEND cplusplus_SRC ${part})
endforeach()
# (C's part is the module cc, below the code generator)
list(FILTER cplusplus_SRC EXCLUDE REGEX "frontend/cplusplus/c/")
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
set(LD_SRC ld/objcopy.cpp platform/darwin/macho-linker.cpp platform/darwin/macho-library.cpp platform/darwin/macho-exports.cpp platform/darwin/macho-debug-map.cpp platform/darwin/unwind-info.cpp platform/win/pe-linker.cpp
    platform/wasm/wasm-linker.cpp platform/wasm/wasm-linker-input.cpp
    platform/wasm/wasm-linker-layout.cpp platform/wasm/wasm-linker-write.cpp)

