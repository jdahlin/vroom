# The tests: `vtest --tests --preset vcc` (or x86, vtest, vir); the only entry point (src/cmake/test-list.cmake).
# One list, so there is one answer to "what do I run".  A test is one of src/scripts/'s
# harnesses with its arguments; the tools are built first (`cmake --build --preset vcc`).
# Labels: x86 (needs an x86-64 Linux host), vtest (runs its programs through
# vtest: one build process, one run process; AGENTS.md
# "Running tests").  CI's x86 job is `vtest --tests --preset x86`.  New harnesses are added here.
# the driver's Linux link (driver/link-linux.cpp): v++ compiles and links a program on the system's start files and
# libraries, vlink linking, and the program runs
if(NOT MSVC) # (a Linux link: the Windows driver links with vlink's PE mode, tested by the suites)
vcc_add_test(NAME driver-link-linux COMMAND ${OUT}/vcc ${SRC}/test/driver/link-linux.c -lm -o ${OUT}/link-linux)
vcc_add_test(NAME driver-link-linux-run COMMAND ${OUT}/link-linux)
vcc_test_properties(driver-link-linux PROPERTIES LABELS "x86;fast" FIXTURES_SETUP link-linux)
vcc_test_properties(driver-link-linux-run PROPERTIES LABELS "x86;fast" FIXTURES_REQUIRED link-linux)
# ... the same on arm64 macOS (driver/link-darwin.cpp), at every level: the SDK's libc++, .tbd stubs and frameworks
if(APPLE)
  foreach(level 0 1 2 3)
    vcc_add_test(NAME driver-link-darwin-O${level} COMMAND ${OUT}/v++ -std=c++20 -O${level} ${SRC}/test/driver/link-darwin.cpp -o ${OUT}/link-darwin-O${level})
    vcc_add_test(NAME driver-link-darwin-O${level}-run COMMAND ${OUT}/link-darwin-O${level})
    vcc_test_properties(driver-link-darwin-O${level} PROPERTIES LABELS "macos" FIXTURES_SETUP link-darwin-O${level})
    vcc_test_properties(driver-link-darwin-O${level}-run PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-O${level})
  endforeach()
  vcc_add_test(NAME driver-link-darwin-zeros COMMAND ${OUT}/vcc -O2 ${SRC}/test/driver/link-darwin-zeros.c -Wl,-stack_size,1000000 -o ${OUT}/link-darwin-zeros)
  vcc_add_test(NAME driver-link-darwin-zeros-run COMMAND ${OUT}/link-darwin-zeros)
  vcc_test_properties(driver-link-darwin-zeros PROPERTIES LABELS "macos" FIXTURES_SETUP link-darwin-zeros)
  vcc_test_properties(driver-link-darwin-zeros-run PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-zeros)
  vcc_add_test(NAME driver-link-darwin-libraries COMMAND ${OUT}/vcc ${SRC}/test/driver/link-darwin-libraries.c -lz -framework Cocoa -o ${OUT}/link-darwin-libraries)
  vcc_add_test(NAME driver-link-darwin-libraries-run COMMAND ${OUT}/link-darwin-libraries)
  vcc_test_properties(driver-link-darwin-libraries PROPERTIES LABELS "macos" FIXTURES_SETUP link-darwin-libraries)
  vcc_test_properties(driver-link-darwin-libraries-run PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-libraries)
  # ... a dynamic library, a program that uses it, and a bundle of the same source that the program opens
  foreach(level 0 2)
    set(built ${OUT}/link-darwin-shared-O${level})
    set(shared -std=c++20 -O${level} ${SRC}/test/driver/link-darwin-shared.cpp)
    vcc_add_test(NAME driver-link-darwin-dylib-O${level} COMMAND ${OUT}/v++ ${shared} -dynamiclib -install_name @rpath/link-darwin-shared-O${level}.dylib -current_version 1.2.3 -compatibility_version 1 -o ${built}.dylib)
    vcc_add_test(NAME driver-link-darwin-bundle-O${level} COMMAND ${OUT}/v++ ${shared} -bundle -o ${built}.bundle)
    vcc_add_test(NAME driver-link-darwin-shared-O${level} COMMAND ${OUT}/v++ -std=c++20 -O${level} ${SRC}/test/driver/link-darwin-shared-main.cpp ${built}.dylib -Wl,-rpath,@executable_path -o ${built})
    vcc_add_test(NAME driver-link-darwin-shared-O${level}-run COMMAND ${built} ${built}.bundle)
    vcc_test_properties(driver-link-darwin-dylib-O${level} PROPERTIES LABELS "macos" FIXTURES_SETUP link-darwin-dylib-O${level})
    vcc_test_properties(driver-link-darwin-bundle-O${level} PROPERTIES LABELS "macos" FIXTURES_SETUP link-darwin-shared-O${level})
    vcc_test_properties(driver-link-darwin-shared-O${level} PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-dylib-O${level} FIXTURES_SETUP link-darwin-shared-O${level})
    vcc_test_properties(driver-link-darwin-shared-O${level}-run PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-shared-O${level})
  endforeach()
  # ... a bundle that uses its program's symbols
  set(plugin ${OUT}/link-darwin-plugin)
  vcc_add_test(NAME driver-link-darwin-plugin-host COMMAND ${OUT}/vcc ${SRC}/test/driver/link-darwin-plugin-main.c -o ${plugin})
  vcc_test_properties(driver-link-darwin-plugin-host PROPERTIES LABELS "macos" FIXTURES_SETUP link-darwin-plugin-host)
  foreach(row "loader|-bundle_loader|${plugin}" "lookup|-undefined|dynamic_lookup")
    string(REPLACE "|" ";" row "${row}")
    list(POP_FRONT row name)
    vcc_add_test(NAME driver-link-darwin-plugin-${name} COMMAND ${OUT}/vcc ${SRC}/test/driver/link-darwin-plugin.c -bundle ${row} -exported_symbols_list ${SRC}/test/driver/link-darwin-plugin.exports -o ${plugin}-${name}.bundle)
    vcc_add_test(NAME driver-link-darwin-plugin-${name}-run COMMAND ${plugin} ${plugin}-${name}.bundle)
    vcc_test_properties(driver-link-darwin-plugin-${name} PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-plugin-host FIXTURES_SETUP link-darwin-plugin-${name})
    vcc_test_properties(driver-link-darwin-plugin-${name}-run PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-plugin-${name})
  endforeach()
  # ... with -g: OUT.dSYM, which dsymutil makes by vlink's debug map from the object's DWARF
  find_program(VCC_DWARFDUMP NAMES dwarfdump)
  if(VCC_DWARFDUMP)
    foreach(version 4 5)
      set(debugged ${OUT}/link-darwin-debug-${version})
      vcc_add_test(NAME driver-link-darwin-debug-${version} COMMAND ${OUT}/vcc -g -gdwarf-${version} ${SRC}/test/driver/link-darwin-debug.c -o ${debugged})
      vcc_add_test(NAME driver-link-darwin-debug-${version}-verify COMMAND ${VCC_DWARFDUMP} --verify ${debugged}.dSYM)
      vcc_add_test(NAME driver-link-darwin-debug-${version}-function COMMAND ${VCC_DWARFDUMP} --name debugged_area -c ${debugged}.dSYM)
      vcc_test_properties(driver-link-darwin-debug-${version} PROPERTIES LABELS "macos" FIXTURES_SETUP link-darwin-debug-${version})
      vcc_test_properties(driver-link-darwin-debug-${version}-verify PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-debug-${version} PASS_REGULAR_EXPRESSION "No errors")
      vcc_test_properties(driver-link-darwin-debug-${version}-function PROPERTIES LABELS "macos" FIXTURES_REQUIRED link-darwin-debug-${version} PASS_REGULAR_EXPRESSION "DW_AT_low_pc.*\"product\"")
    endforeach()
  endif()
endif()
# ... with a linker script, before and after the source: -T takes a value, which the compile must not look for
vcc_add_test(NAME driver-link-script COMMAND ${OUT}/vcc -T ${SRC}/test/driver/empty.ld -DSTATUS=0 ${SRC}/test/driver/link-script.c -o ${OUT}/link-script)
vcc_add_test(NAME driver-link-script-last COMMAND ${OUT}/vcc -DSTATUS=0 ${SRC}/test/driver/link-script.c -T ${SRC}/test/driver/empty.ld -o ${OUT}/link-script-last)
vcc_add_test(NAME driver-link-script-run COMMAND ${OUT}/link-script)
vcc_test_properties(driver-link-script PROPERTIES LABELS "x86;fast" FIXTURES_SETUP link-script)
vcc_test_properties(driver-link-script-last PROPERTIES LABELS "x86;fast")
vcc_test_properties(driver-link-script-run PROPERTIES LABELS "x86;fast" FIXTURES_REQUIRED link-script)
# ... and an arm64 shared library (which vtest vlink-dyn runs)
vcc_add_test(NAME driver-link-shared-a64 COMMAND ${OUT}/vcc --target=aarch64-linux-gnu -shared -nostdlib -fPIC ${SRC}/test/driver/link-shared.c -o ${OUT}/link-shared-a64)
vcc_test_properties(driver-link-shared-a64 PROPERTIES LABELS "x86;fast")
# C++ from standard input, through the shell for the redirection
foreach(flag -c -S)
  vcc_add_test(NAME driver-preprocess-only${flag} COMMAND ${OUT}/vcc -E -P -xc ${flag} -o - ${SRC}/test/driver/preprocess-only.c)
  vcc_test_properties(driver-preprocess-only${flag} PROPERTIES PASS_REGULAR_EXPRESSION "not c 7" LABELS fast)
endforeach()
# __is_target_arch and its like, answered from the triple
foreach(row
    "x86_64-unknown-linux-gnu|arch 1 1 0 0 0\nos 1 0 0 0 0 0 0 0\nvendor 1 0 0 0 0\nenvironment 1 0 0 0 0\nvariant 0 0"
    "x86_64-linux-gnu|arch 1 1 0 0 0\nos 1 0 0 0 0 0 0 0\nvendor 1 0 0 0 0\nenvironment 1 0 0 0 0\nvariant 0 0"
    "x86_64-pc-linux-musl|arch 1 1 0 0 0\nos 1 0 0 0 0 0 0 0\nvendor 0 1 0 0 0\nenvironment 0 1 0 0 0\nvariant 0 0"
    "aarch64-linux-gnu|arch 0 0 1 1 0\nos 1 0 0 0 0 0 0 0\nvendor 1 0 0 0 0\nenvironment 1 0 0 0 0\nvariant 0 0"
    "x86_64-w64-mingw32|arch 1 1 0 0 0\nos 0 1 1 0 0 0 0 0\nvendor 0 0 1 0 0\nenvironment 1 0 0 0 0\nvariant 0 0"
    "x86_64-pc-windows-msvc|arch 1 1 0 0 0\nos 0 1 1 0 0 0 0 0\nvendor 0 1 0 0 0\nenvironment 0 0 1 0 0\nvariant 0 0"
    "arm64-apple-macos11|arch 0 0 1 1 0\nos 0 0 0 1 1 0 0 0\nvendor 0 0 0 1 0\nenvironment 0 0 0 1 0\nvariant 0 0"
    "arm64-apple-darwin|arch 0 0 1 1 0\nos 0 0 0 1 1 0 0 0\nvendor 0 0 0 1 0\nenvironment 0 0 0 1 0\nvariant 0 0"
    "x86_64-linux|arch 1 1 0 0 0\nos 1 0 0 0 0 0 0 0\nvendor 1 0 0 0 0\nenvironment 0 0 0 1 0\nvariant 0 0")
  string(REPLACE "|" ";" row "${row}")
  list(GET row 0 triple)
  list(GET row 1 answers)
  vcc_add_test(NAME driver-target-queries-${triple} COMMAND ${OUT}/vcc --target=${triple} -xc -E -P ${SRC}/test/driver/target-queries.c)
  vcc_test_properties(driver-target-queries-${triple} PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION "${answers}")
endforeach()
# C++ phases 1 to 4 as clang's (trigraphs, raw strings, separators, alternative tokens)
vcc_add_test(NAME driver-preprocess-cxx COMMAND ${OUT}/v++ -E -P -std=c++17 ${SRC}/test/driver/preprocess-cxx.cpp)
vcc_test_properties(driver-preprocess-cxx PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION
  "\\?\\?=define replaced 1\nlong big = 1'000'000\;\nconst char \\*raw = R\"x\\(\\?\\?=\\)x\"\;\nint attribute = 201907L;")
# #pragma vroom contains (frontend/pp/contained.cpp): the units are of one process, so headers come from the cache too
vcc_add_test(NAME driver-contained COMMAND ${OUT}/v++ -std=c++20 -fsyntax-only contained.cpp contained-none.cpp contained.cpp
  WORKING_DIRECTORY ${SRC}/test/driver)
vcc_test_properties(driver-contained PROPERTIES LABELS fast)
vcc_add_test(NAME driver-contained-module COMMAND ${OUT}/v++ -std=c++20 -fmodule-output=${OUT}/contained_module.pcm
  -c ${SRC}/test/driver/contained-module.cppm -o ${OUT}/contained-module.o)
vcc_test_properties(driver-contained-module PROPERTIES LABELS fast FIXTURES_SETUP contained-module)
vcc_add_test(NAME driver-contained-import COMMAND ${OUT}/v++ -std=c++20 -fmodule-file=contained_module=${OUT}/contained_module.pcm
  -fsyntax-only ${SRC}/test/driver/contained-import.cpp)
vcc_test_properties(driver-contained-import PROPERTIES LABELS fast FIXTURES_REQUIRED contained-module)
vcc_add_test(NAME driver-input-second-letter-w COMMAND ${OUT}/v++ -fsyntax-only MWAWCell.cpp
  WORKING_DIRECTORY ${SRC}/test/driver)
vcc_test_properties(driver-input-second-letter-w PROPERTIES LABELS fast)
# C++20's module and import directives in the C preprocessor
vcc_add_test(NAME driver-preprocess-cxx-module COMMAND ${OUT}/v++ -x c++ -std=c++20 -E -P ${SRC}/test/driver/preprocess-cxx-module.cpp)
vcc_test_properties(driver-preprocess-cxx-module PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION
  "__preprocessed_module\;\nexport __preprocessed_module foo\\.bar:part\;\n__preprocessed_import baz\;\nexport __preprocessed_import :other\;\n__preprocessed_import <h\\.h>\;\nint module = 1, import = 2\;\nmodule qq\;\nexport\nimport x\;\n$")
# ... and they succeed (PASS_REGULAR_EXPRESSION ignores the exit status)
vcc_add_test(NAME driver-preprocess-cxx-status COMMAND ${OUT}/v++ -E -P -std=c++17 ${SRC}/test/driver/preprocess-cxx.cpp)
vcc_add_test(NAME driver-preprocess-cxx-module-status COMMAND ${OUT}/v++ -x c++ -std=c++20 -E -P ${SRC}/test/driver/preprocess-cxx-module.cpp)
vcc_test_properties(driver-preprocess-cxx-status driver-preprocess-cxx-module-status PROPERTIES LABELS fast)
vcc_add_test(NAME driver-preprocess-cxx-operator-name COMMAND ${OUT}/v++ -x c++ -std=c++20 -E -P ${SRC}/test/driver/preprocess-cxx-operator-name.cpp)
vcc_test_properties(driver-preprocess-cxx-operator-name PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION
  "'and'.*'or'.*'not'.*'xor'")
vcc_add_test(NAME driver-preprocess-cxx-errors COMMAND ${OUT}/v++ -x c++ -std=c++20 -E -P ${SRC}/test/driver/preprocess-cxx-errors.cpp)
vcc_test_properties(driver-preprocess-cxx-errors PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION
  "missing '\\(' following.*cannot appear at start.*cannot be nested.*expected end of line.*parenthesized identifier")
vcc_add_test(NAME driver-preprocess-cxx-paste COMMAND ${OUT}/v++ -x c++ -std=c++20 -fno-operator-names -E -P ${SRC}/test/driver/preprocess-cxx-paste.cpp)
vcc_test_properties(driver-preprocess-cxx-paste PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION
  "int x = 1'000\;\n\"foo bar-Bz\"\na ## b\nb\nint not_is_a_name\;\n$")
# a claim names a _BitInt by its width, also below another type
vcc_add_test(NAME driver-claims-bit-int COMMAND ${OUT}/v++ -x c++ -std=c++20 -fsyntax-only -fcxx-dump=declaration-claims ${SRC}/test/driver/claims-bit-int.cpp)
vcc_test_properties(driver-claims-bit-int PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION
  "x\t_BitInt\\(33\\)\t.*pointer_to<unsigned _BitInt\\(7\\)>")
vcc_add_test(NAME driver-preprocess-c-trigraph COMMAND ${OUT}/vcc -E -P -xc -std=c17 ${SRC}/test/driver/preprocess-cxx-trigraph.c)
vcc_test_properties(driver-preprocess-c-trigraph PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION "\\(#\\)")
vcc_add_test(NAME driver-preprocess-cxx-paste-status COMMAND ${OUT}/v++ -x c++ -std=c++20 -fno-operator-names -E -P ${SRC}/test/driver/preprocess-cxx-paste.cpp)
vcc_test_properties(driver-preprocess-cxx-paste-status PROPERTIES LABELS fast)
vcc_add_test(NAME pp-cxx-token COMMAND ${OUT}/pp-cxx-token-test)
vcc_test_properties(pp-cxx-token PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME lex-tokens-release COMMAND ${OUT}/lex-tokens-release-test ${SRC}/frontend/lex/lex.cpp ${SRC}/test/lex/tokens-release-test.cpp ${OUT}/lex-tokens-release-scratch)
vcc_test_properties(lex-tokens-release PROPERTIES LABELS fast)
# ... in v++ itself: an error found after the parse quotes a line with its colours
vcc_add_test(NAME lex-tokens-release-colour COMMAND ${OUT}/v++ -fsyntax-only -fcolor-diagnostics ${SRC}/test/lex/tokens-release-colour.cpp)
vcc_test_properties(lex-tokens-release-colour PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION
  "0;34mstatic.*0;34mreturn.*0;33m// not a pointer")
vcc_add_test(NAME driver-command-lines COMMAND ${OUT}/command-lines-test ${OUT}/command-lines)
vcc_test_properties(driver-command-lines PROPERTIES LABELS "x86;fast")
# ... an arm64 Windows program and DLL, assembled and linked in process, and their images read
vcc_add_test(NAME driver-windows-arm64-image COMMAND ${OUT}/windows-arm64-image-test ${OUT}/windows-arm64-image)
vcc_test_properties(driver-windows-arm64-image PROPERTIES LABELS "x86;fast")
if(TARGET vccrt-msvc) # (not arm64's: a leaf function needs no table there)
  vcc_add_test(NAME vccrt-unwind-tables COMMAND ${OUT}/windows-unwind-tables-test ${OUT}/vccrt.lib)
  vcc_test_properties(vccrt-unwind-tables PROPERTIES LABELS "x86;fast")
endif()
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  vcc_add_test(NAME driver-link-time COMMAND ${OUT}/link-time-test ${OUT}/link-time)
  vcc_test_properties(driver-link-time PROPERTIES LABELS "x86;arm64;fast")
endif()
# ... WebAssembly's link step (driver/link-wasm.cpp): the line vlink gets, and node running what it made
find_program(VCC_NODE node HINTS "${SRC}/../work/node/bin")
foreach(width 32 64)
  vcc_add_test(NAME driver-link-wasm${width} COMMAND ${OUT}/v++ -v -target wasm${width}-unknown-unknown -O2 -nostdlib -s
    -Wl,--no-entry,--export-if-defined=__start_notes,--export-if-defined=__stop_notes ${SRC}/test/driver/link-wasm.c ${SRC}/test/driver/link-wasm-twice.c -o ${OUT}/link-wasm${width}.wasm)
  vcc_test_properties(driver-link-wasm${width} PROPERTIES LABELS "x86;fast" FIXTURES_SETUP link-wasm${width}
    PASS_REGULAR_EXPRESSION "ld.vlink -m wasm${width} --no-entry .*--strip-all .*link-wasm.c.o [^ ]*link-wasm-twice.c.o")
  if(VCC_NODE)
    vcc_add_test(NAME driver-link-wasm${width}-run COMMAND ${VCC_NODE} -e
      "WebAssembly.instantiate(require('fs').readFileSync('${OUT}/link-wasm${width}.wasm')).then(m => { const e = m.instance.exports; console.log('answer', e.answer(), Number(e.__stop_notes.value) - Number(e.__start_notes.value)) })")
    vcc_test_properties(driver-link-wasm${width}-run PROPERTIES LABELS "x86;fast" FIXTURES_REQUIRED link-wasm${width}
      PASS_REGULAR_EXPRESSION "answer 42 4")
  endif()
endforeach()
# a target v++ has no link step for: an error, not some other output
foreach(target x86_64-pc-windows-msvc)
  vcc_add_test(NAME driver-no-link-${target} COMMAND ${OUT}/vcc --target=${target} ${SRC}/test/driver/link-linux.c -o ${OUT}/no-link)
  vcc_test_properties(driver-no-link-${target} PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION "no Visual Studio with a C")
  vcc_add_test(NAME driver-no-link-${target}-status COMMAND ${OUT}/vcc --target=${target} ${SRC}/test/driver/link-linux.c -o ${OUT}/no-link)
  vcc_test_properties(driver-no-link-${target}-status PROPERTIES LABELS fast WILL_FAIL TRUE)
endforeach()
# rustc's options are no options of a C program, as in clang
foreach(option -Cpanic=abort -Zcrate-attr=no_std --crate-type --test)
  set(given ${option})
  if(option STREQUAL "--crate-type")
    set(given --crate-type proc-macro)
  endif()
  vcc_add_test(NAME driver-rust-option${option} COMMAND ${OUT}/vcc ${given} -fsyntax-only ${SRC}/test/driver/link-linux.c)
  vcc_test_properties(driver-rust-option${option} PROPERTIES LABELS fast PASS_REGULAR_EXPRESSION "error: unknown argument: '${option}'")
endforeach()
vcc_add_test(NAME vroom-library COMMAND ${OUT}/vroom-library-test)
vcc_test_properties(vroom-library PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME vroom-scheduler COMMAND ${OUT}/vroom-scheduler-test)
vcc_test_properties(vroom-scheduler PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME vroom-toolchain COMMAND ${OUT}/vroom-toolchain-test)
vcc_test_properties(vroom-toolchain PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME vroom-compile COMMAND ${OUT}/vroom-compile-test ${SRC}/test/vroom/compile ${OUT}/vroom-compile)
vcc_test_properties(vroom-compile PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME vroom-link COMMAND ${OUT}/vroom-link-test ${SRC}/test ${OUT}/vroom-link)
vcc_test_properties(vroom-link PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME vroom-archive COMMAND ${OUT}/vroom-archive-test ${SRC}/test ${OUT}/vroom-archive)
vcc_test_properties(vroom-archive PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME clang-command COMMAND ${OUT}/clang-command-test)
vcc_test_properties(clang-command PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME rustc-command COMMAND ${OUT}/rustc-command-test)
vcc_test_properties(rustc-command PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME sema-model-test COMMAND ${OUT}/sema-model-test)
vcc_test_properties(sema-model-test PROPERTIES LABELS "x86;fast")
# the C++ front end's skipping of false groups
vcc_add_test(NAME driver-preprocess-cxx-skip COMMAND ${OUT}/v++ -x c++ -std=c++20 -E -P ${SRC}/test/driver/preprocess-cxx-skip.cpp)
vcc_test_properties(driver-preprocess-cxx-skip PROPERTIES LABELS "x86;fast" PASS_REGULAR_EXPRESSION
  "^int reached;\nint taken;\nint after;\n$")
# -v's link line names a linker that CMake reads the implicit link directories from (ld.*)
vcc_add_test(NAME driver-link-line COMMAND ${OUT}/v++ -v -x c++ ${SRC}/test/driver/stdin.cpp -o ${OUT}/link-line)
vcc_test_properties(driver-link-line PROPERTIES PASS_REGULAR_EXPRESSION "ld\\.vlink " LABELS "x86;fast")
vcc_add_test(NAME driver-cxx-stdin COMMAND sh -c "${OUT}/v++ -g -x c++ - -o ${OUT}/cxx-stdin < ${SRC}/test/driver/stdin.cpp")
vcc_add_test(NAME driver-cxx-stdin-run COMMAND ${OUT}/cxx-stdin)
vcc_test_properties(driver-cxx-stdin PROPERTIES LABELS "x86;fast" FIXTURES_SETUP cxx-stdin)
vcc_test_properties(driver-cxx-stdin-run PROPERTIES LABELS "x86;fast" FIXTURES_REQUIRED cxx-stdin)
# (-isystem DIR as two arguments: the PCH once kept only the option, and its use found no header)
# words, a precompiled header and what stands on it
vcc_add_test(NAME vroom-program-module COMMAND ${OUT}/v++ -std=c++20 -fmodule-output=${OUT}/reads-header.pcm -c ${SRC}/test/driver/module-reads-header.cppm -o ${OUT}/reads-header.o)
vcc_test_properties(vroom-program-module PROPERTIES LABELS "x86;fast")
vcc_add_test(NAME vroom-program-pch COMMAND ${OUT}/v++ -std=c++20 -x c++-header -isystem ${SRC}/test/driver/pch-system ${SRC}/test/driver/pch-separate-value.hh -o ${OUT}/vroom-program.pch)
vcc_add_test(NAME vroom-program COMMAND ${OUT}/v++ -std=c++20 -include-pch ${OUT}/vroom-program.pch -isystem ${SRC}/test/driver/pch-system -c ${SRC}/test/driver/pch-separate-value.cpp -o ${OUT}/vroom-program.o)
vcc_test_properties(vroom-program-pch PROPERTIES LABELS "x86;fast" FIXTURES_SETUP vroom-program)
vcc_test_properties(vroom-program PROPERTIES LABELS "x86;fast" FIXTURES_REQUIRED vroom-program)
vcc_add_test(NAME driver-pch-separate-value COMMAND ${OUT}/v++ -std=c++20 -x c++-header -isystem ${SRC}/test/driver/pch-system ${SRC}/test/driver/pch-separate-value.hh -o ${OUT}/pch-separate-value.pch)
vcc_add_test(NAME driver-pch-separate-value-use COMMAND ${OUT}/v++ -std=c++20 -include-pch ${OUT}/pch-separate-value.pch -isystem ${SRC}/test/driver/pch-system -fsyntax-only ${SRC}/test/driver/pch-separate-value.cpp)
vcc_test_properties(driver-pch-separate-value PROPERTIES LABELS "x86;fast" FIXTURES_SETUP pch-separate-value)
vcc_test_properties(driver-pch-separate-value-use PROPERTIES LABELS "x86;fast" FIXTURES_REQUIRED pch-separate-value)
# clang accepts a module unit behind a precompiled header, and none behind a declaration of an -include's or its own
set(pch_module ${OUT}/v++ -std=c++20 -isystem ${SRC}/test/driver/pch-system)
set(pch_module_use ${pch_module} -Xclang -include-pch -Xclang ${OUT}/pch-module.pch)
vcc_add_test(NAME driver-pch-module-header COMMAND ${pch_module} -x c++-header ${SRC}/test/driver/pch-module.hh -o ${OUT}/pch-module.pch)
vcc_add_test(NAME driver-pch-module-interface COMMAND ${pch_module_use} -fmodule-output=${OUT}/behind.pcm -c ${SRC}/test/driver/pch-module.cppm -o ${OUT}/pch-module.o)
vcc_add_test(NAME driver-pch-module-part COMMAND ${pch_module_use} -fmodule-output=${OUT}/behind.part.pcm -c ${SRC}/test/driver/pch-module-part.cppm -o ${OUT}/pch-module-part.o)
vcc_add_test(NAME driver-pch-module COMMAND ${pch_module_use} -fmodule-file=behind=${OUT}/behind.pcm -c ${SRC}/test/driver/pch-module-implementation.cpp -o ${OUT}/pch-module-implementation.o)
vcc_add_test(NAME driver-pch-module-program COMMAND ${pch_module} -fmodule-file=behind=${OUT}/behind.pcm -fmodule-file=behind.part=${OUT}/behind.part.pcm ${SRC}/test/driver/pch-module-main.cpp ${OUT}/pch-module.o ${OUT}/pch-module-part.o ${OUT}/pch-module-implementation.o -o ${OUT}/pch-module)
vcc_add_test(NAME driver-pch-module-run COMMAND ${OUT}/pch-module)
vcc_add_test(NAME driver-pch-module-late COMMAND ${pch_module_use} -fsyntax-only ${SRC}/test/driver/pch-module-late.cpp)
vcc_add_test(NAME driver-include-module COMMAND ${pch_module} -include ${SRC}/test/driver/pch-module.hh -fsyntax-only ${SRC}/test/driver/pch-module-part.cppm)
# ... also one that is found beside the -include's file; what such a unit lacks is said at its own `module`
vcc_add_test(NAME driver-pch-module-beside COMMAND sh -c
  [=[mkdir -p "$2" && cd "$2" && echo 'struct Beside { int value; };' > beside.h && printf 'module;\nexport module m;\nexport int f(Beside b) { return b.value; }\n' > m.cpp && printf 'module;\nint x;\n' > none.cpp || exit 1
  "$1" -std=c++20 -x c++-header beside.h -o beside.h.pch && "$1" -std=c++20 -include beside.h -fsyntax-only m.cpp || exit 1
  "$1" -std=c++20 -include beside.h -fsyntax-only none.cpp 2>&1 | grep -q "^none.cpp:1:1: error: missing 'module' declaration"]=]
  sh ${OUT}/v++ ${OUT}/pch-module-beside)
vcc_test_properties(driver-pch-module-beside PROPERTIES LABELS "x86;fast")
vcc_test_properties(driver-pch-module-header PROPERTIES LABELS "x86;fast" FIXTURES_SETUP pch-module)
vcc_test_properties(driver-pch-module-interface driver-pch-module-part PROPERTIES LABELS "x86;fast"
  FIXTURES_REQUIRED pch-module FIXTURES_SETUP pch-module-interfaces)
vcc_test_properties(driver-pch-module PROPERTIES LABELS "x86;fast"
  FIXTURES_REQUIRED "pch-module;pch-module-interfaces" FIXTURES_SETUP pch-module-objects)
vcc_test_properties(driver-pch-module-program PROPERTIES LABELS "x86;fast"
  FIXTURES_REQUIRED "pch-module-interfaces;pch-module-objects" FIXTURES_SETUP pch-module-program)
vcc_test_properties(driver-pch-module-run PROPERTIES LABELS "x86;fast" FIXTURES_REQUIRED pch-module-program)
vcc_test_properties(driver-pch-module-late PROPERTIES LABELS "x86;fast" FIXTURES_REQUIRED pch-module
  PASS_REGULAR_EXPRESSION "a module-declaration only at the start of the translation unit")
vcc_test_properties(driver-include-module PROPERTIES LABELS "x86;fast"
  PASS_REGULAR_EXPRESSION "a module-declaration only at the start of the translation unit")
# a named pipe keeps its name, so a quoted include is looked for beside it
vcc_add_test(NAME driver-cxx-fifo COMMAND sh -c
  [=[rm -rf "$2" && mkdir -p "$2" && echo 'int beside;' > "$2/beside.h" && mkfifo "$2/main.cpp" || exit 1
     echo '#include "beside.h"' > "$2/main.cpp" & "$1" -c "$2/main.cpp" -o "$2/main.o"]=]
  sh ${OUT}/v++ ${OUT}/cxx-fifo)
vcc_test_properties(driver-cxx-fifo PROPERTIES LABELS "x86;fast" TIMEOUT 30)
endif()
# an allocation the checker refuses ends the compile with an internal error (status 70, no object), on both targets
foreach(target x86_64 aarch64)
  if(MSVC) # (the command is sh's)
    break()
  endif()
  set(object ${OUT}/allocation-check-${target}.o)
  vcc_add_test(NAME allocation-check-failure-${target} COMMAND sh -c
    [=[rm -f "$3"; "$1" --target=$4 -fvir-check-fails -c "$2" -o "$3" 2> "$3.err"; test $? = 70 && test ! -e "$3" && grep -q "internal error in function 'scaled'.*allocation check failed" "$3.err"]=]
    sh ${OUT}/vcc ${SRC}/test/driver/allocation-check.c ${object} ${target}-linux-gnu)
  vcc_test_properties(allocation-check-failure-${target} PROPERTIES LABELS "checks;fast")
endforeach()
# a Mach-O link in the order clang writes it, -platform_version's three values before the first input, and an archive
# whose 300th member is the one wanted
if(NOT MSVC) # (the command is sh's)
  vcc_add_test(NAME vlink-macho-order-and-members COMMAND sh -c
    [=[rm -rf "$3" && mkdir -p "$3/m" && cd "$3" || exit 1
       echo 'int wanted(void); int main(void) { return wanted(); }' > main.c
       echo 'int wanted(void) { return 0; }' > wanted.c
       echo 'static int other;' > other.c
       for f in main wanted other; do "$1" --target=arm64-apple-macos -c $f.c -o $f.o || exit 1; done
       i=100; while [ $i -lt 400 ]; do cp other.o m/$i.o; i=$((i + 1)); done; cp wanted.o m/last.o
       "$4" rc members.a m/*.o || exit 1
       mkdir -p usr/lib && printf '%s\n' '--- !tapi-tbd' 'tbd-version: 4' 'targets: [ arm64e-macos ]' \
         "install-name: '/usr/lib/libSystem.B.dylib'" 'exports:' '  - targets: [ arm64e-macos ]' \
         '    symbols: [ _exit, dyld_stub_binder ]' '...' > usr/lib/libSystem.B.tbd
       cp "$2" vlink || exit 1 # (away from the host's libvcc.a, which it would link)
       SDKROOT=$PWD ./vlink -arch arm64 -platform_version macos 14.0.0 14.0.0 -o out main.o members.a -lSystem]=]
    sh ${OUT}/v++ ${OUT}/vlink ${OUT}/macho-order ${CMAKE_AR})
  vcc_test_properties(vlink-macho-order-and-members PROPERTIES LABELS "x86;fast")
endif()
# a refusal at the start of arm64's lowering, before it has made anything, is an error with its reason
if(NOT MSVC) # (the command is sh's)
  vcc_add_test(NAME lowering-refusal COMMAND sh -c
    [=[rm -f "$3"; "$1" -fvir-lowering-fails --target=aarch64-linux-gnu -c "$2" -o "$3" 2> "$3.err"; test $? = 1 && test ! -e "$3" && grep -q "cannot compile function '_Z6caught.*an invoke or landing pad the lowering does not take" "$3.err"]=]
    sh ${OUT}/v++ ${SRC}/test/driver/lowering-refusal.cpp ${OUT}/lowering-refusal.o)
  vcc_test_properties(lowering-refusal PROPERTIES LABELS "checks;fast")
endif()
# the assembler refuses each instruction of a file, one a run (it stops after some errors)
if(NOT MSVC) # (the command is sh's)
  foreach(refused IN ITEMS "vasm-refused|x86-refused.s|.att_syntax" "vasm-refused-intel|x86-refused-intel.s|.intel_syntax noprefix")
    string(REPLACE "|" ";" refused "${refused}")
    list(GET refused 0 name)
    list(GET refused 1 file)
    list(GET refused 2 syntax)
    vcc_add_test(NAME ${name} COMMAND sh -c
      [=[grep -v '^#' "$2" | { bad=0; while read -r line; do printf '%s\n%s\n' "$4" "$line" > "$3.s"
        if "$1" --target=x86_64-linux-gnu "$3.s" -o "$3.o" 2> "$3.err" || ! grep -q 'error: ' "$3.err"; then echo "accepted: $line"; bad=1; fi
        done; exit $bad; }]=]
      sh ${OUT}/vasm ${SRC}/test/vas/${file} ${OUT}/${name} ${syntax})
    vcc_test_properties(${name} PROPERTIES LABELS "x86;fast")
  endforeach()
endif()
# virtest --equiv-dump on the dumps of two made-up pipelines (src/test/vir-equiv): one that drops a slot and keeps what
# the function does, and one whose `simplify` adds 2 for 1, which it must name
vcc_add_test(NAME equiv-dump-right COMMAND ${OUT}/virtest --equiv-dump ${SRC}/test/vir-equiv/right.txt)
vcc_test_properties(equiv-dump-right PROPERTIES LABELS "passes;vir;fast"
  PASS_REGULAR_EXPRESSION "dead-stores: 1 functions, 1 changed, 1 equal, 0 not compared, 0 failed")
vcc_add_test(NAME equiv-dump-wrong COMMAND ${OUT}/virtest --equiv-dump ${SRC}/test/vir-equiv/wrong.txt)
vcc_test_properties(equiv-dump-wrong PROPERTIES LABELS "passes;vir;fast"
  PASS_REGULAR_EXPRESSION "@f: after simplify: differs.*simplify: 1 functions, 1 changed, 0 equal, 0 not compared, 1 failed")
# a dump that ends in the middle of a header is a failure
vcc_add_test(NAME equiv-dump-cut COMMAND ${OUT}/virtest --equiv-dump ${SRC}/test/vir-equiv/cut.txt)
vcc_test_properties(equiv-dump-cut PROPERTIES LABELS "passes;vir;fast"
  PASS_REGULAR_EXPRESSION "incomplete dump: ; function g after canon")
# a pass that made an `ext.4u` of an index an `ext.1u` as it moved it out of a loop: it shows only in a run whose index
# is above 255 and whose loop bound, read from memory, lets the loop end (interpret.h: small_word)
vcc_add_test(NAME equiv-dump-lost-width COMMAND ${OUT}/virtest --equiv-dump --seeds 8 ${SRC}/test/vir-equiv/lost-width.txt)
vcc_test_properties(equiv-dump-lost-width PROPERTIES LABELS "passes;vir;fast"
  PASS_REGULAR_EXPRESSION "@pick: after hoist-loop-addresses: differs")
# a load that saw bytes nothing had written, but whose value is not used that round, excuses no difference in the rounds
# after a store: the runs that show whether a log depends on such bytes keep the memory outside the frame as it is
vcc_add_test(NAME equiv-dump-unwritten-unused COMMAND ${OUT}/virtest --equiv-dump ${SRC}/test/vir-equiv/unwritten-unused.txt)
vcc_test_properties(equiv-dump-unwritten-unused PROPERTIES LABELS "passes;vir;fast"
  PASS_REGULAR_EXPRESSION "@f: after pair-loads: differs")
# a volatile store of a double's bits, from an i64 loaded from a slot and then from the double itself: the same store
vcc_add_test(NAME equiv-dump-stored-bits COMMAND ${OUT}/virtest --equiv-dump ${SRC}/test/vir-equiv/stored-bits.txt)
vcc_test_properties(equiv-dump-stored-bits PROPERTIES LABELS "passes;vir;fast"
  PASS_REGULAR_EXPRESSION "slot-forwarding: 1 functions, 1 changed, 1 equal, 0 not compared, 0 failed")
# the simplifier's rules on small made-up functions (bin/virtest/rule-units.cpp): as many of each shape as it says are
# rewritten, and do the same afterwards in the interpreter; virprove-rules below proves them
if(NOT MSVC) # (the command is sh's)
  vcc_add_test(NAME simplify-rules COMMAND sh -c [=["$1" --rules > /dev/null]=] sh ${OUT}/virtest)
  # ... and the loop passes on small loops (bin/virtest/loop-shapes.cpp)
  vcc_add_test(NAME loop-rules COMMAND sh -c [=["$1" --loops > /dev/null]=] sh ${OUT}/virtest)
  vcc_test_properties(simplify-rules loop-rules PROPERTIES LABELS "passes;vir;fast" TIMEOUT 300)
endif()
# vtest --tests itself on a made-up list (src/test/test-list/selftest.list): a pass, an exit status, an output
# pattern across lines, a skip code, a failed fixture setup and the test that needs it, a timeout, WILL_FAIL and an
# environment value with a semicolon
if(NOT MSVC) # (the list's commands are sh, true, false and sleep)
  vcc_add_test(NAME vtest-tests-selftest COMMAND ${OUT}/vtest --tests --list ${SRC}/test/test-list/selftest.list
    --out ${OUT}/vtest-tests-selftest -j 4)
  vcc_test_properties(vtest-tests-selftest PROPERTIES LABELS "x86;fast" TIMEOUT 60 PASS_REGULAR_EXPRESSION
    "user +\\*\\*\\*Not run.*slow +\\*\\*\\*Failed.*\n4 passed, 4 failed, 1 skipped or disabled, of 9 tests")
  # a run leaves nothing: a test's TMPDIR goes when it ends, killed or not, and a file among the sources fails the run
  vcc_add_test(NAME vtest-tests-leftovers COMMAND sh -c
    [=[rm -rf "$2" && mkdir -p "$2" && cd "$2" && "$1/vtest" --tests --list "$3" --out build/out -j 3 > log; test $? = 8 &&
      grep -q "^2 passed, 1 failed" log && grep -q "^left behind: ./sub/left-behind" log && test -d build/out && test ! -e build/out/tmp]=]
    sh ${OUT} ${OUT}/vtest-tests-leftovers ${SRC}/test/test-list/leftovers.list)
  vcc_test_properties(vtest-tests-leftovers PROPERTIES LABELS "x86;fast" TIMEOUT 60)
  # a run's tests and suites share its cores: with two, a suite told -j 4 runs two cases at once and two tests overlap, and a
  # test of eight PROCESSORS has both to itself; with one, neither pair meets
  if(vtest_suite_files)
    vcc_add_test(NAME vtest-tests-cores COMMAND sh -c
      [=[rm -rf "$2" && mkdir -p "$2/build" && cd "$2" && PATH="$1:$PATH" && vtest --tests --list "$3" --out build/out -j 2;
        rm -f build/one build/other; vtest --tests --list "$3" --out build/out -j 1]=]
      sh ${OUT} ${OUT}/vtest-tests-cores ${SRC}/test/test-list/cores.list)
    vcc_test_properties(vtest-tests-cores PROPERTIES LABELS "x86;fast" TIMEOUT 60 PASS_REGULAR_EXPRESSION
      "\n4 passed, 0 failed.*the other held case never arrived.*\n2 passed, 2 failed")
  endif()
endif()
set(BENCH "${SRC}/scripts")
# what fetch-testsuites.sh fetched: a worktree without a work/ of its own uses the main checkout's (as vtest does)
set(vcc_work "${SRC}/../work")
if(NOT EXISTS "${vcc_work}" AND SRC MATCHES "^(.*)/[.]claude/worktrees/")
  set(vcc_work "${CMAKE_MATCH_1}/work")
endif()
cmake_host_system_information(RESULT vcc_cores QUERY NUMBER_OF_LOGICAL_CORES)
set(JOBS ${vcc_cores} CACHE STRING "parallel jobs of the harnesses that take -j (pass -DJOBS=6 on a shared machine)")

function(vcc_test name labels)
  vcc_add_test(NAME ${name} COMMAND ${ARGN} WORKING_DIRECTORY "${SRC}/..")
  vcc_test_properties(${name} PROPERTIES LABELS "${labels}" TIMEOUT 1800)
  if("${labels}" MATCHES "vtest")
    vcc_test_properties(${name} PROPERTIES RESOURCE_LOCK vtest-directory) # (they share one output directory)
  endif()
endfunction()

# '$' in an assembler source: a token of its own, or with the option a part of names (clang's -E of the same)
vcc_test(pp-assembler-dollars "x86;fast" ${OUT}/vcc -E -P ${SRC}/test/pp/assembler-dollars.S)
vcc_test_properties(pp-assembler-dollars PROPERTIES PASS_REGULAR_EXPRESSION
  "\\[.p.q\\] \\[a.p\\] \\[..p\\] \\[.p.q\\] \\[.1.q\\] .4.4 a.4\n")
vcc_test(pp-assembler-dollars-digit-separator "x86;fast" ${OUT}/vcc -std=gnu23 -fdollars-in-identifiers
  -fno-dollars-in-identifiers -E -P ${SRC}/test/pp/assembler-dollars.S)
vcc_test_properties(pp-assembler-dollars-digit-separator PROPERTIES PASS_REGULAR_EXPRESSION
  "\\[.p.q\\] \\[a.p\\] \\[..p\\] \\[.p.q\\] \\[.1.q\\] .4.4 a.4\n")
vcc_test(pp-assembler-dollars-in-identifiers "x86;fast" ${OUT}/vcc -fdollars-in-identifiers -E -P
  ${SRC}/test/pp/assembler-dollars.S)
vcc_test_properties(pp-assembler-dollars-in-identifiers PROPERTIES PASS_REGULAR_EXPRESSION
  "\\[.name.x\\] \\[a.name\\] \\[..name\\] \\[.name.x\\] \\[.1.x\\] .FOUR.FOUR a.FOUR\n")

# an output that is a device is written to, not replaced: a link to /dev/null is still one afterwards, for a program, a
# relocatable file and vobjcopy's
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  set(special "${OUT}/special-output")
  vcc_test(special-output-object "x86;fast" ${OUT}/vcc -c ${SRC}/test/driver/special-output.c -o ${special}.o)
  vcc_test_properties(special-output-object PROPERTIES FIXTURES_SETUP special-output-object)
  foreach(kind program relocatable copy)
    if(kind STREQUAL "program")
      set(command ${OUT}/vlink ${special}.o)
    elseif(kind STREQUAL "relocatable")
      set(command ${OUT}/vlink -r ${special}.o)
    else()
      set(command ${OUT}/vobjcopy -O binary ${special}.o)
    endif()
    if(NOT kind STREQUAL "copy")
      list(APPEND command -o)
    endif()
    vcc_test(special-output-${kind}-link "x86;fast" ${CMAKE_COMMAND} -E create_symlink /dev/null ${special}-${kind})
    vcc_test_properties(special-output-${kind}-link PROPERTIES FIXTURES_SETUP special-output-${kind}-link)
    vcc_test(special-output-${kind}-write "x86;fast" ${command} ${special}-${kind})
    vcc_test_properties(special-output-${kind}-write PROPERTIES FIXTURES_SETUP special-output-${kind}
      FIXTURES_REQUIRED "special-output-object;special-output-${kind}-link")
    vcc_test(special-output-${kind} "x86;fast" ${CMAKE_COMMAND} -E compare_files ${special}-${kind} /dev/null)
    vcc_test_properties(special-output-${kind} PROPERTIES FIXTURES_REQUIRED special-output-${kind})
  endforeach()
endif()

# -shared: a library and its program built and linked by v++ and vlink, then run (x86-64 Linux)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux" AND CMAKE_SYSTEM_PROCESSOR MATCHES "x86_64|AMD64")
  set(shared_dir "${SRC}/test/vlink-shared")
  vcc_test(vlink-shared-library "x86;fast" ${OUT}/vcc -O1 -fPIC -shared ${shared_dir}/lib.c -o ${OUT}/libvlink-shared.so
    -Wl,-soname,libvlink-shared.so -Wl,--version-script=${shared_dir}/lib.version)
  vcc_test_properties(vlink-shared-library PROPERTIES FIXTURES_SETUP vlink-shared-library)
  vcc_test(vlink-shared-program "x86;fast" ${OUT}/vcc -O1 ${shared_dir}/app.c ${OUT}/libvlink-shared.so
    -Wl,-rpath,${OUT} -o ${OUT}/vlink-shared-program)
  vcc_test_properties(vlink-shared-program PROPERTIES FIXTURES_REQUIRED vlink-shared-library
    FIXTURES_SETUP vlink-shared-program)
  vcc_test(vlink-shared-run "x86;fast" ${OUT}/vlink-shared-program)
  vcc_test_properties(vlink-shared-run PROPERTIES FIXTURES_REQUIRED vlink-shared-program PASS_REGULAR_EXPRESSION
    "lib ctor\ntls=7\n123 len=3 hook=1 data=11/11 app=42 weak=0 s=1\n11\nlib dtor")
  # .symver: two versions of a name, the default one what another object of the library calls; -z nodelete
  # code at the same offset in the file as in the image, which perf's unwinding counts on
  vcc_test(vlink-code-offset-program "x86;fast" ${OUT}/vcc -O1 ${shared_dir}/code-offset.c -o ${OUT}/vlink-code-offset)
  vcc_test_properties(vlink-code-offset-program PROPERTIES FIXTURES_SETUP vlink-code-offset)
  vcc_test(vlink-code-offset "x86;fast" ${OUT}/vlink-code-offset)
  vcc_test_properties(vlink-code-offset PROPERTIES FIXTURES_REQUIRED vlink-code-offset
    PASS_REGULAR_EXPRESSION "code offsets are right")
  vcc_test(vlink-versions-library "x86;fast" ${OUT}/vcc -O1 -fPIC -shared ${shared_dir}/versions-definitions.c
    ${shared_dir}/versions-caller.c -o ${OUT}/libvlink-versions.so -Wl,-z,defs -Wl,-z,nodelete
    -Wl,--version-script=${shared_dir}/versions.version)
  vcc_test_properties(vlink-versions-library PROPERTIES FIXTURES_SETUP vlink-versions)
  vcc_test(vlink-versions-program "x86;fast" ${OUT}/vcc -O1 ${shared_dir}/versions-app.c -o ${OUT}/vlink-versions-program)
  vcc_test_properties(vlink-versions-program PROPERTIES FIXTURES_SETUP vlink-versions)
  vcc_test(vlink-versions-run "x86;fast" ${OUT}/vlink-versions-program ${OUT}/libvlink-versions.so)
  vcc_test_properties(vlink-versions-run PROPERTIES FIXTURES_REQUIRED vlink-versions)
  # ... name@V1 hidden by V1's local names, as lld
  vcc_test(vlink-versions-local-library "x86;fast" ${OUT}/vcc -O1 -fPIC -shared ${shared_dir}/versions-definitions.c
    ${shared_dir}/versions-caller.c -o ${OUT}/libvlink-versions-local.so -Wl,-z,defs
    -Wl,--version-script=${shared_dir}/versions-local.version)
  vcc_test_properties(vlink-versions-local-library PROPERTIES FIXTURES_SETUP vlink-versions)
  vcc_test(vlink-versions-local-run "x86;fast" ${OUT}/vlink-versions-program ${OUT}/libvlink-versions-local.so local)
  vcc_test_properties(vlink-versions-local-run PROPERTIES FIXTURES_REQUIRED vlink-versions)
  # -r of two copies of an inline function with debug information of both
  vcc_test(vlink-relocatable-objects "x86;fast" ${OUT}/v++ -g -O0 -c ${shared_dir}/relocatable.cpp
    -o ${OUT}/vlink-relocatable-main.o)
  vcc_test_properties(vlink-relocatable-objects PROPERTIES FIXTURES_SETUP vlink-relocatable-objects)
  vcc_test(vlink-relocatable-other "x86;fast" ${OUT}/v++ -g -O0 -DOTHER -c ${shared_dir}/relocatable.cpp
    -o ${OUT}/vlink-relocatable-other.o)
  vcc_test_properties(vlink-relocatable-other PROPERTIES FIXTURES_SETUP vlink-relocatable-objects)
  vcc_test(vlink-relocatable-link "x86;fast" ${OUT}/vlink -r ${OUT}/vlink-relocatable-main.o
    ${OUT}/vlink-relocatable-other.o -o ${OUT}/vlink-relocatable-joined.o)
  vcc_test_properties(vlink-relocatable-link PROPERTIES FIXTURES_REQUIRED vlink-relocatable-objects
    FIXTURES_SETUP vlink-relocatable-joined)
  vcc_test(vlink-relocatable-program "x86;fast" ${OUT}/vcc -g ${OUT}/vlink-relocatable-joined.o
    -o ${OUT}/vlink-relocatable-program)
  vcc_test_properties(vlink-relocatable-program PROPERTIES FIXTURES_REQUIRED vlink-relocatable-joined
    FIXTURES_SETUP vlink-relocatable-program)
  vcc_test(vlink-relocatable-run "x86;fast" ${OUT}/vlink-relocatable-program)
  vcc_test_properties(vlink-relocatable-run PROPERTIES FIXTURES_REQUIRED vlink-relocatable-program)
  # what the last of -Bsymbolic, -Bsymbolic-functions and -Bno-symbolic binds within the library
  set(symbolic_flags_functions -Wl,-Bsymbolic,-Bsymbolic-functions)
  set(symbolic_result_functions 1112)
  set(symbolic_flags_all -Wl,-Bsymbolic-functions,-Bsymbolic)
  set(symbolic_result_all 1111)
  set(symbolic_flags_none -Wl,-Bsymbolic-functions,-Bno-symbolic)
  set(symbolic_result_none 2222)
  foreach(bound functions all none)
    set(name vlink-symbolic-${bound})
    vcc_test(${name}-library "x86;fast" ${OUT}/vcc -O1 -fPIC -shared ${shared_dir}/symbolic-lib.c
      -o ${OUT}/lib${name}.so -Wl,-soname,lib${name}.so ${symbolic_flags_${bound}})
    vcc_test_properties(${name}-library PROPERTIES FIXTURES_SETUP ${name}-library)
    vcc_test(${name}-program "x86;fast" ${OUT}/vcc -O1 ${shared_dir}/symbolic-app.c ${OUT}/lib${name}.so
      -Wl,-rpath,${OUT} -o ${OUT}/${name}-program)
    vcc_test_properties(${name}-program PROPERTIES FIXTURES_REQUIRED ${name}-library
      FIXTURES_SETUP ${name}-program)
    vcc_test(${name}-run "x86;fast" ${OUT}/${name}-program)
    vcc_test_properties(${name}-run PROPERTIES FIXTURES_REQUIRED ${name}-program PASS_REGULAR_EXPRESSION
      "^${symbolic_result_${bound}}\n$")
  endforeach()
  vcc_test(vlink-noinhibit-exec-program "x86;fast" ${OUT}/vcc -O1 ${shared_dir}/noinhibit-exec.c
    -Wl,--noinhibit-exec -o ${OUT}/vlink-noinhibit-exec-program)
  vcc_test_properties(vlink-noinhibit-exec-program PROPERTIES FIXTURES_SETUP vlink-noinhibit-exec-program)
  vcc_test(vlink-noinhibit-exec-run "x86;fast" ${OUT}/vlink-noinhibit-exec-program)
  vcc_test_properties(vlink-noinhibit-exec-run PROPERTIES FIXTURES_REQUIRED vlink-noinhibit-exec-program)
  # an output section's place is by the flags of all its inputs
  vcc_test(vlink-relro-read-only-program "x86;fast" ${OUT}/vcc -O1 -fPIE -pie ${shared_dir}/relro-read-only.s
    ${shared_dir}/relro-read-only.c -o ${OUT}/vlink-relro-read-only-program)
  vcc_test_properties(vlink-relro-read-only-program PROPERTIES FIXTURES_SETUP vlink-relro-read-only-program)
  vcc_test(vlink-relro-read-only-run "x86;fast" ${OUT}/vlink-relro-read-only-program)
  vcc_test_properties(vlink-relro-read-only-run PROPERTIES FIXTURES_REQUIRED vlink-relro-read-only-program
    PASS_REGULAR_EXPRESSION "started\none\ntwo\n41\n")
  vcc_test(vlink-init-array-types-program "x86;fast" ${OUT}/vcc -O1 -fPIE -pie ${shared_dir}/init-array-types.c
    ${shared_dir}/init-array-types.s -o ${OUT}/vlink-init-array-types-program)
  vcc_test_properties(vlink-init-array-types-program PROPERTIES FIXTURES_SETUP vlink-init-array-types-program)
  vcc_test(vlink-init-array-types-run "x86;fast" ${OUT}/vlink-init-array-types-program)
  vcc_test_properties(vlink-init-array-types-run PROPERTIES FIXTURES_REQUIRED vlink-init-array-types-program
    PASS_REGULAR_EXPRESSION "array\nprogbits\n1\nend\n")
  # extern "C++" in a version script
  vcc_test(vlink-names-library "x86;fast" ${OUT}/v++ -O1 -fPIC -ffunction-sections -shared ${shared_dir}/names.cpp
    -o ${OUT}/libvlink-names.so -Wl,--version-script=${shared_dir}/names.version -Wl,--gc-sections -Wl,--no-undefined)
  vcc_test_properties(vlink-names-library PROPERTIES FIXTURES_SETUP vlink-names)
  vcc_test(vlink-names-program "x86;fast" ${OUT}/v++ -O1 ${shared_dir}/names-app.cpp -o ${OUT}/vlink-names-program)
  vcc_test_properties(vlink-names-program PROPERTIES FIXTURES_SETUP vlink-names)
  vcc_test(vlink-names-run "x86;fast" ${OUT}/vlink-names-program ${OUT}/libvlink-names.so)
  vcc_test_properties(vlink-names-run PROPERTIES FIXTURES_REQUIRED vlink-names)
  vcc_test(vlink-order-library "x86;fast" ${OUT}/v++ -O1 -fPIC -ffunction-sections -shared ${shared_dir}/names.cpp
    -o ${OUT}/libvlink-order.so -Wl,--version-script=${shared_dir}/order-first.version
    -Wl,--version-script=${shared_dir}/order-second.version -Wl,--gc-sections)
  vcc_test_properties(vlink-order-library PROPERTIES FIXTURES_SETUP vlink-order)
  vcc_test(vlink-order-program "x86;fast" ${OUT}/v++ -O1 ${shared_dir}/order-app.cpp -o ${OUT}/vlink-order-program)
  vcc_test_properties(vlink-order-program PROPERTIES FIXTURES_SETUP vlink-order)
  vcc_test(vlink-order-run "x86;fast" ${OUT}/vlink-order-program ${OUT}/libvlink-order.so)
  vcc_test_properties(vlink-order-run PROPERTIES FIXTURES_REQUIRED vlink-order)
  vcc_test(vlink-names-debug "x86;fast" ${OUT}/v++ -g -O2 -fPIC -ffunction-sections -shared ${shared_dir}/names.cpp
    -o ${OUT}/libvlink-names-debug.so -Wl,--version-script=${shared_dir}/names.version -Wl,--gc-sections -Wl,-z,defs)
  vcc_test(vlink-dropped-program "x86;fast" ${OUT}/v++ -g -O1 -ffunction-sections ${shared_dir}/dropped.cpp
    -o ${OUT}/vlink-dropped-program -Wl,--dynamic-list=${shared_dir}/dropped.list -Wl,--gc-sections)
  vcc_test_properties(vlink-dropped-program PROPERTIES FIXTURES_SETUP vlink-dropped)
  vcc_test(vlink-dropped-run "x86;fast" ${OUT}/vlink-dropped-program)
  vcc_test_properties(vlink-dropped-run PROPERTIES FIXTURES_REQUIRED vlink-dropped)
endif()

# A suite of `vtest NAME`: collected, built, run and judged by one tool, no Python, no other
# compiler; its expectations are the files next to the tests.
function(vtest_suite name labels)
  list(GET ARGN 0 suite)
  if(suite IN_LIST vtest_unavailable)
    return() # (not built into this host's vtest)
  endif()
  # (@cores@: the suite takes a core of the run's for each case, bin/vtest/cores.h)
  vcc_add_test(NAME ${name} COMMAND ${OUT}/vtest ${ARGN} -j ${JOBS} --cores @cores@ --junit ${OUT}/vtest-out/${name}.junit.xml
           --record ${OUT}/test-results/${name}
           WORKING_DIRECTORY "${SRC}/..")
  vcc_test_properties(${name} PROPERTIES LABELS "${labels}" TIMEOUT 1800 COST 10)
  if(suite MATCHES "^vir-equiv") # (gigabytes each: several at once took all of a CI machine's memory)
    vcc_test_properties(${name} PROPERTIES RESOURCE_LOCK vir-equiv-memory)
  endif()
  if(suite STREQUAL "stress" OR suite STREQUAL "s1-acceptance") # (few cases, and long ones: first, or they are what is left at the end)
    vcc_test_properties(${name} PROPERTIES COST 200)
  elseif(suite STREQUAL "cxx-run" OR suite STREQUAL "libcxx")
    vcc_test_properties(${name} PROPERTIES COST 100)
  elseif(suite STREQUAL "x86-objects" OR suite STREQUAL "x86-intrinsics" OR suite STREQUAL "vcc" OR suite STREQUAL "cfi" OR suite STREQUAL "vir-run-check")
    vcc_test_properties(${name} PROPERTIES COST 50)
  elseif(suite STREQUAL "gcc" OR suite STREQUAL "gcc-dg" OR suite STREQUAL "gcc-execute" OR suite STREQUAL "contracts")
    vcc_test_properties(${name} PROPERTIES COST 30)
  endif()
  if(MSVC) # (a suite that takes longer than this is hung: the whole run is under two minutes)
    vcc_test_properties(${name} PROPERTIES TIMEOUT 300)
  endif()
  if(MSVC) # (a suite of Linux programs finds no C runtime for its target here: skipped, not failed)
    vcc_test_properties(${name} PROPERTIES SKIP_REGULAR_EXPRESSION "no case collected")
  endif()
endfunction()

if(vtest_dep)
  foreach(level 0 1 2 3)
    if(NOT MSVC) # (the C suites are not ported to the Windows target yet: doc/PLAN-msvc.md)
      vtest_suite(vcc-O${level} "x86;vtest;fast" vcc -O ${level} -d ${OUT}/vtest-out/vcc-O${level})
      # random inline asm constraint shapes, the same 48 programs each run (doc/PLAN-invariants.md IV4)
      vtest_suite(asm-random-O${level} "x86;vtest;fast" asm-random -O ${level} -d ${OUT}/vtest-out/asm-random-O${level})
    endif()
    # the C++ front end's programs (src/test/cxx/run), expectations next to them, with one check of vcc itself at each
    # of two levels: at -O0 regions.check, which exercises every job region's release path; at -O1 reading syntax the
    # analysis is past is a fault (parse.h's SyntaxRelease)
    set(vcc_checked "")
    if(level EQUAL 0)
      set(vcc_checked --set regions.check=1)
    elseif(level EQUAL 1)
      set(vcc_checked --vflags -fcxx-check-released-syntax)
    endif()
    if(NOT MSVC) # (the C++ gaps on Windows: #2082, #2083, #2183)
      vtest_suite(cxx-run-O${level} "x86;vtest" cxx-run -O ${level} ${vcc_checked} -d ${OUT}/vtest-out/cxx-run-O${level})
    endif()
    if(NOT MSVC) # (no module unit's code is made for Microsoft's ABI)
      vtest_suite(cxx-modules-O${level} "x86;vtest;fast" cxx-modules -O ${level} -d ${OUT}/vtest-out/cxx-modules-O${level})
    endif()
    vtest_suite(eh-O${level} "x86;vtest;fast" eh -O ${level} -d ${OUT}/vtest-out/eh-O${level})
    if(NOT MSVC) # (the handlers are compared with clang++'s Itanium LSDA: no such table on Windows)
      vtest_suite(eh-lsda-O${level} "x86;vtest;fast" eh-lsda -O ${level} -d ${OUT}/vtest-out/eh-lsda-O${level})
    endif()
  endforeach()
  # the source checks (vtest check): one process each, no Python
  foreach(check std-headers type-names arenas arrays buffers bytes hash-tables hashes environment cxx-nullptr cxx-record-writers layering cxx-spec-anchors host-portability tsv-files)
    vcc_add_test(NAME check-${check} COMMAND ${OUT}/vtest --check ${check} --check WORKING_DIRECTORY "${SRC}/..")
    vcc_test_properties(check-${check} PROPERTIES LABELS "x86;check;fast" TIMEOUT 120)
  endforeach()
  # against work/spec: registered where it exists (a collection-time requirement, not a skip at run time);
  # the selftest has a spec of its own
  if(EXISTS "${SRC}/../work/spec/cxx-spec/README.md")
    vcc_add_test(NAME check-spec-refs COMMAND ${OUT}/vtest --check spec-refs WORKING_DIRECTORY "${SRC}/..")
    vcc_test_properties(check-spec-refs PROPERTIES LABELS "x86;check;fast" TIMEOUT 120)
    vcc_add_test(NAME gen-syntax-views COMMAND ${OUT}/vtest --gen syntax-views --check WORKING_DIRECTORY "${SRC}/..")
    vcc_test_properties(gen-syntax-views PROPERTIES LABELS "x86;check;fast" TIMEOUT 120)
  endif()
  vcc_add_test(NAME check-gen-diagids COMMAND ${OUT}/vtest --gen diagids --check WORKING_DIRECTORY "${SRC}/..")
  vcc_test_properties(check-gen-diagids PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
  # clang's inline asm tests (src/scripts/fetch-testsuites.sh llvm): registered where they exist
  if(EXISTS "${SRC}/../work/testsuites/llvm/clang/test/CodeGen")
    vcc_add_test(NAME asm-clang COMMAND ${OUT}/vtest asm-clang -j 4 WORKING_DIRECTORY "${SRC}/..")
    vcc_test_properties(asm-clang PROPERTIES LABELS "x86;vtest" TIMEOUT 120)
  endif()
  vcc_add_test(NAME check-spec-refs-selftest COMMAND ${OUT}/vtest --check spec-refs --selftest WORKING_DIRECTORY "${SRC}/..")
  vcc_test_properties(check-spec-refs-selftest PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
  vcc_add_test(NAME check-gen-parse-examples-selftest COMMAND ${OUT}/vtest --gen parse-examples --selftest WORKING_DIRECTORY "${SRC}/..")
  vcc_test_properties(check-gen-parse-examples-selftest PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
  vcc_add_test(NAME process-test COMMAND ${OUT}/process-test WORKING_DIRECTORY "${SRC}/..")
  vcc_test_properties(process-test PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
  if(TARGET seh-handler-test)
    vcc_add_test(NAME seh-handler COMMAND ${OUT}/seh-handler-test)
    vcc_test_properties(seh-handler PROPERTIES LABELS "x86;check;fast" TIMEOUT 60)
  endif()
  vcc_add_test(NAME check-selftest COMMAND ${OUT}/vtest --check all --selftest WORKING_DIRECTORY "${SRC}/..")
  vcc_test_properties(check-selftest PROPERTIES LABELS "x86;check;fast" TIMEOUT 120)
  vtest_suite(vtest-self "x86;vtest" vtest-self)
  # CI's checks job: VIR's verifier after every pass, and the allocation check
  # the C suites, natively, no clang
  foreach(suite vcc gcc tcc inline alias) # (not on Windows: the C suites are not ported to its target yet)
    if(MSVC)
      break()
    endif()
    foreach(level 0 1 2 3)
      vtest_suite(${suite}-verify-O${level} "checks;vtest" ${suite} -O ${level} --vflags "-fvir-verify -fvir-check -fvir-passes=verify"
                  -d ${OUT}/vtest-out/${suite}-verify-O${level})
    endforeach()
  endforeach()
  # the C and C++ programs compiled at link time (-flto): each a unit written and read back
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    foreach(suite vcc gcc tcc cxx-run)
      vtest_suite(${suite}-link-time "checks;vtest" ${suite} -O 2 --vflags "-flto" -d ${OUT}/vtest-out/${suite}-link-time)
    endforeach()
  endif()
  # the C++ programs, exceptions through both languages, random inline asm
  foreach(suite cxx-run eh asm-random)
    if(MSVC)
      break()
    endif()
    foreach(level 0 1 2 3)
      vtest_suite(${suite}-verify-O${level} "checks;vtest" ${suite} -O ${level} --vflags "-fvir-verify -fvir-check -fvir-passes=verify"
                  -d ${OUT}/vtest-out/${suite}-verify-O${level})
    endforeach()
  endforeach()
  # the Rust programs (their executables are ELF's), and what the front end refuses
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    foreach(level 0 1 2 3)
      vtest_suite(rust-run-O${level} "checks;vtest;fast" rust-run -O ${level} --vflags "-fvir-verify -fvir-check -fvir-passes=verify"
                  -d ${OUT}/vtest-out/rust-run-O${level})
    endforeach()
    # ... with core's own sources (src/scripts/fetch-testsuites.sh rust-src): registered where they exist
    set(rust_sysroot "${vcc_work}/rust-src/rust-src-1.49.0/rust-src")
    if(EXISTS "${rust_sysroot}/lib/rustlib/src/rust/library/core/src/lib.rs")
      foreach(level 0 2)
        vtest_suite(rust-core-O${level} "x86;vtest;fast" rust-run -O ${level} --vflags "-fvir-verify --sysroot=${rust_sysroot}"
                    -d ${OUT}/vtest-out/rust-core-O${level})
      endforeach()
    endif()
    # ... and procedural macros, which need those of 1.101
    set(rust_sysroot "${vcc_work}/rust-src/rust-src-1.101.0/rust-src")
    if(EXISTS "${rust_sysroot}/lib/rustlib/src/rust/library/core/src/lib.rs")
      vtest_suite(rust-macros "x86;vtest;fast" rust-macros --vflags "--sysroot=${rust_sysroot}"
                  -d ${OUT}/vtest-out/rust-macros)
    endif()
  endif()
  vtest_suite(rust-fail "x86;vtest;fast" rust-fail -d ${OUT}/vtest-out/rust-fail)
  vtest_suite(rust-depfile "x86;vtest;fast" rust-depfile -d ${OUT}/vtest-out/rust-depfile)
  vtest_suite(rust-cargo "x86;vtest;fast" rust-cargo -d ${OUT}/vtest-out/rust-cargo)
  vtest_suite(diag "x86;vtest;fast" diag -d ${OUT}/vtest-out/diag)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux") # (these two read /proc/self/exe and use GNU touch)
    vtest_suite(check-accounting "x86;vtest;fast" check-accounting -d ${OUT}/vtest-out/check-accounting)
    vtest_suite(s1-acceptance "x86;vtest;fast" s1-acceptance -d ${OUT}/vtest-out/s1-acceptance)
  endif()
  vtest_suite(sema-inventory "x86;vtest;fast" sema-inventory -d ${OUT}/vtest-out/sema-inventory)
  vtest_suite(sema-growth "x86;vtest;fast" sema-growth -d ${OUT}/vtest-out/sema-growth)
  vtest_suite(cxx-include-guard "x86;vtest;fast" cxx-include-guard -d ${OUT}/vtest-out/cxx-include-guard)
  vtest_suite(vas-obj "x86;vtest;fast" vas-obj -d ${OUT}/vtest-out/vas-obj)
  vtest_suite(vas-obj-wasm "x86;vtest;fast" vas-obj-wasm)
  vtest_suite(pic "x86;vtest;fast" pic -d ${OUT}/vtest-out/pic)
  vtest_suite(bflayout "x86;vtest;fast" bflayout -d ${OUT}/vtest-out/bflayout)
  vtest_suite(ldconst "x86;vtest;fast" ldconst -d ${OUT}/vtest-out/ldconst)
  vtest_suite(vlink-msvc-cmdline "x86;vtest;fast" vlink-msvc-cmdline -d ${OUT}/vtest-out/vlink-msvc-cmdline)
  vtest_suite(msvc-run "x86;vtest;fast" msvc-run -d ${OUT}/vtest-out/msvc-run)
  vtest_suite(gcc-directives "x86;vtest;fast" gcc-directives -d ${OUT}/vtest-out/gcc-directives)
  vtest_suite(c2y-cache "x86;vtest;fast" c2y-cache -d ${OUT}/vtest-out/c2y-cache)
  vtest_suite(vlink-bad "x86;vtest;fast" vlink-bad -d ${OUT}/vtest-out/vlink-bad)
  vtest_suite(vlink-pe-bad "x86;vtest;fast" vlink-pe-bad -d ${OUT}/vtest-out/vlink-pe-bad)
  vtest_suite(vlink-wasm "x86;vtest;fast" vlink-wasm)
  vtest_suite(embed-search "x86;vtest;fast" embed-search -d ${OUT}/vtest-out/embed-search)
  if(libvcc_cpu) # (libvcc.a is made)
    foreach(level 0 2)
      vtest_suite(own-toolchain-O${level} "x86;vtest;fast" own-toolchain -O ${level} -d ${OUT}/vtest-out/own-toolchain-O${level})
    endforeach()
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    foreach(level 0 2)
      vtest_suite(cxx-library-O${level} "x86;vtest;fast" cxx-library -O ${level} -d ${OUT}/vtest-out/cxx-library-O${level})
    endforeach()
    # (11,000 cases: not one of the fast ones)
    vtest_suite(libcxx "x86;vtest" libcxx -O 0 -d ${OUT}/vtest-out/libcxx)
  endif()
  vtest_suite(cfi "x86;vtest;fast" cfi -d ${OUT}/vtest-out/cfi)
  vtest_suite(dwarf "x86;vtest;fast" dwarf -d ${OUT}/vtest-out/dwarf)
  vtest_suite(debug-info "x86;vtest;fast" debug-info -d ${OUT}/vtest-out/debug-info)
  vtest_suite(debug-values "x86;vtest;fast" debug-values -d ${OUT}/vtest-out/debug-values)
  vtest_suite(debug-coverage "x86;vtest;fast" debug-coverage -d ${OUT}/vtest-out/debug-coverage)
  vtest_suite(cxx-debug-lines "x86;vtest;fast" cxx-debug-lines -d ${OUT}/vtest-out/cxx-debug-lines)
  vtest_suite(vlink-opts "x86;vtest;fast" vlink-opts -d ${OUT}/vtest-out/vlink-opts)
  vtest_suite(onboarding "x86;vtest;fast" onboarding -d ${OUT}/vtest-out/onboarding)
  vtest_suite(cxx-depfile "x86;vtest;fast" cxx-depfile -d ${OUT}/vtest-out/cxx-depfile)
  vtest_suite(cxx-boundary "x86;vtest;fast" cxx-boundary -d ${OUT}/vtest-out/cxx-boundary)
  vtest_suite(cxx-modules-refused "x86;vtest;fast" cxx-modules-refused -d ${OUT}/vtest-out/cxx-modules-refused)
  if(NOT MSVC)
    if(CMAKE_SYSTEM_NAME STREQUAL "Linux") # (as vbuild)
      vtest_suite(vbuild-boundary "vtest;fast" vbuild-boundary -d ${OUT}/vtest-out/vbuild-boundary)
      vtest_suite(vbuild-modules "vtest;fast" vbuild-modules -d ${OUT}/vtest-out/vbuild-modules)
    endif()
    vtest_suite(bitint "x86;vtest;fast" bitint -d ${OUT}/vtest-out/bitint)
  endif()
  vtest_suite(contracts "x86;vtest;fast" contracts -d ${OUT}/vtest-out/contracts)
  # v++ -c = the object of v++ -S's text
  vtest_suite(x86-objects-O0 "x86;vtest" x86-objects -O 0)
  vtest_suite(x86-objects-O2 "x86;vtest" x86-objects -O 2)
  # GCC's own suites, from the fetched work/testsuites/gcc (src/scripts/fetch-testsuites.sh gcc), at -O0 as before
  set(gcc_testsuite "${vcc_work}/testsuites/gcc")
  if(EXISTS "${gcc_testsuite}")
    vtest_suite(gcc-dg-O0 "x86;vtest" gcc-dg -O 0 -d ${OUT}/vtest-out/gcc-dg-O0)
    vtest_suite(gcc-execute-O0 "x86;vtest" gcc-execute -O 0 -d ${OUT}/vtest-out/gcc-execute-O0)
  endif()
  vtest_suite(atomic "x86;vtest;fast" atomic -d ${OUT}/vtest-out/atomic)
  vtest_suite(stress "x86;vtest" stress -d ${OUT}/vtest-out/stress)
  if(NOT MSVC)
    vtest_suite(abi "x86;vtest;fast" abi -d ${OUT}/vtest-out/abi)
    vtest_suite(cxx-abi "x86;vtest;fast" cxx-abi -d ${OUT}/vtest-out/cxx-abi)
  endif()
  foreach(level 0 1 2 3)
    vtest_suite(x86-headers-O${level} "x86;vtest;fast" x86-headers -O ${level} -d ${OUT}/vtest-out/x86-headers-O${level})
  endforeach()
  vtest_suite(x86-intrinsics "x86;vtest" x86-intrinsics -O 0 -d ${OUT}/vtest-out/x86-intrinsics)
  vtest_suite(x86-intrinsics-O1 "x86;vtest" x86-intrinsics -O 1 -d ${OUT}/vtest-out/x86-intrinsics-O1)
  # -mgeneral-regs-only (the x86 kernel's flags): no vector or x87 register in the assembly, at the levels that
  # differ (-O0 keeps block moves inline, -O2 is the default)
  foreach(level 0 2)
    vtest_suite(x86-no-simd-O${level} "x86;vtest" x86-no-simd -O ${level} -d ${OUT}/vtest-out/x86-no-simd-O${level})
  endforeach()
endif()
if(vtest_dep)
  # every pass of the table on the functions of the C and C++ suites, run before and after it in VIR's interpreter
  # (doc/PLAN-invariants.md IV9); -O3 is -O2's pipeline
  if(NOT MSVC) # (the C suites are not ported to Windows yet)
    foreach(suite vir-equiv vir-equiv-a64)
      foreach(level 0 1 2)
        vtest_suite(${suite}-O${level} "passes;vtest" ${suite} -O ${level})
      endforeach()
    endforeach()
  endif()
  # VIR: units, shape tests, vectorizer, random mutants (no Python)
  foreach(suite vir vir-shape vir-vectorize vir-mutate vir-slots vir-random asm-shape vir-roundtrip vir-roundtrip-x86 tail-controls switch-bitsets constant-control slot-observable opt-rules-compile interrupt host-dispatch vlink-dyn x86features a64features x86target opt-debug x86-leaf-frame vir-x86 vir-run-check volatile explain unit-reread)
    if(MSVC AND suite MATCHES "^vir-roundtrip") # (they dump the functions of the C suites, not ported to Windows yet: 200 s there)
      continue()
    endif()
    vtest_suite(${suite} "vir;vtest;fast" ${suite} -d ${OUT}/vtest-out/${suite})
  endforeach()
  # the wasm targets' test runtime (doc/PLAN-wasm.md W3): the emscripten sysroot, vtest's link line and the node
  # launcher on objects clang compiled once (src/test/wasm-runtime); without work/emscripten and work/node
  # (src/scripts/fetch-testsuites.sh emscripten node) its cases are dropped with that reason.
  if(NOT MSVC)
    vtest_suite(wasm-runtime "wasm;vtest;fast" wasm-runtime)
    vcc_test_properties(wasm-runtime PROPERTIES SKIP_REGULAR_EXPRESSION "no case collected")
  endif()
endif()
# register allocation (SPEC-vir.md 15): viralloc on each src/test/vir-alloc/*.vir, which holds the expected
# output and the `; SWEEP` of register counts it checks (was src/scripts/vir-alloc.py's test mode)
file(GLOB vir_alloc_tests CONFIGURE_DEPENDS "${SRC}/test/vir-alloc/*.vir")
foreach(source ${vir_alloc_tests})
  get_filename_component(stem ${source} NAME_WE)
  vcc_add_test(NAME vir-alloc-${stem} COMMAND ${OUT}/viralloc ${source})
  vcc_test_properties(vir-alloc-${stem} PROPERTIES LABELS "vir;fast" TIMEOUT 300
    ENVIRONMENT "UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1;ASAN_OPTIONS=detect_leaks=0")
endforeach()
# src/test/vir/compile-fail: uses of vir::emit that must not compile (doc/PLAN-vir-typed-build.md TB1): each
# compiles as it is and, with -DWRONG, fails with an error naming its `// EXPECT:` text; the host's C++ compiler
file(GLOB vir_compile_fail CONFIGURE_DEPENDS "${SRC}/test/vir/compile-fail/*.cpp")
foreach(source ${vir_compile_fail})
  get_filename_component(stem ${source} NAME_WE)
  file(STRINGS ${source} expect REGEX "^// EXPECT: " LIMIT_COUNT 1)
  string(REPLACE "// EXPECT: " "" expect "${expect}")
  if(MSVC)
    # (cl runs here without the developer environment: its include directories are flags)
    set(system_includes "")
    foreach(dir ${CMAKE_CXX_STANDARD_INCLUDE_DIRECTORIES})
      list(APPEND system_includes /I${dir})
    endforeach()
    set(compile ${CMAKE_CXX_COMPILER} /nologo ${cxx_dialect} /Zs ${msvc_host_flags} ${system_includes}
        -I${SRC}/include -I${SRC}/include/host-${host_layer} ${source})
    set(wrong /DWRONG)
  else()
    set(compile ${CMAKE_CXX_COMPILER} -std=gnu++23 -fsyntax-only -I${SRC}/include -I${SRC}/include/host-${host_layer} ${source})
    set(wrong -DWRONG)
  endif()
  vcc_add_test(NAME vir-compile-fail-${stem}-right COMMAND ${compile})
  vcc_add_test(NAME vir-compile-fail-${stem}-wrong COMMAND ${compile} ${wrong})
  vcc_test_properties(vir-compile-fail-${stem}-right PROPERTIES LABELS "vir;fast")
  if(MSVC) # (the expected text is clang's wording: cl must refuse it)
    vcc_test_properties(vir-compile-fail-${stem}-wrong PROPERTIES LABELS "vir;fast" WILL_FAIL TRUE)
  else()
    vcc_test_properties(vir-compile-fail-${stem}-wrong PROPERTIES LABELS "vir;fast" PASS_REGULAR_EXPRESSION "${expect}")
  endif()
endforeach()
# Not here: harnesses that report known failures or need fetched suites (work/testsuites):
# vcc-ctests.py and the other
# arm64/qemu ones (CI's arm64 job); they are run by hand, see AGENTS.md.
include(unit-tests.cmake)
include(${SRC}/../packages/tests.cmake) # real projects through vcpkg (label packages)

if(MSVC) # the tests that link programs find the MSVC libraries (and headers) on LIB and INCLUDE, as in a developer prompt
  string(REPLACE ";" "\;" msvc_lib "$ENV{LIB}")
  string(REPLACE ";" "\;" msvc_include "$ENV{INCLUDE}")
  set_property(GLOBAL APPEND PROPERTY vcc_tests_environment "LIB=${msvc_lib}" "INCLUDE=${msvc_include}")
endif()

# generated-code speed against clang (needs work/testsuites and perf; not in CI): the instructions of the standard
# benchmark set, at each level, under the limits in the suite's PROGRAMS, a ratchet
if(vtest_dep)
  vtest_suite(speed "vtest;speed" speed -O all -d ${OUT}/vtest-out/speed)
  # opt-in: the suite needs work/testsuites and perf, so ordinary presets leave it out
  vcc_test_properties(speed PROPERTIES DISABLED TRUE)
  # how much code files of V8 become against clang (needs work/testsuites/v8-units): opt-in as well
  vtest_suite(code-size "vtest" code-size -d ${OUT}/vtest-out/code-size)
  vcc_test_properties(code-size PROPERTIES DISABLED TRUE)
endif()
# virprove (off unless VCC_ALIVE2): wrong and right changes as in a dump, each file with the verdict it must get
if(VCC_ALIVE2)
  file(GLOB virprove_wrong CONFIGURE_DEPENDS "${SRC}/test/virprove/wrong/*.txt")
  file(GLOB virprove_right CONFIGURE_DEPENDS "${SRC}/test/virprove/right/*.txt")
  vcc_add_test(NAME virprove-wrong COMMAND ${OUT}/virprove --expect --limit 60 --timeout 60000 ${virprove_wrong})
  vcc_add_test(NAME virprove-rules COMMAND sh -c
    [=["$1/virtest" --rules > "$2" && "$1/virprove" -j 4 --limit 60 --timeout 50000 --at-most unknown=0 --at-most vacuous=176 --at-most assumed=42 --at-most unsupported=0 "$2"]=]
    sh ${OUT} ${OUT}/virprove-rules.txt)
  vcc_test_properties(virprove-rules PROPERTIES TIMEOUT 1800 PROCESSORS 4)
  # (--loops fails when a function runs more rounds than that: UNROLLED in bin/virtest/rule-units.cpp)
  vcc_add_test(NAME virprove-loops COMMAND sh -c
    [=["$1/virtest" --loops > "$2" && "$1/virprove" --unroll 10 -j 4 --limit 60 --timeout 50000 --at-most unknown=0 --at-most vacuous=0 --at-most assumed=42 --at-most unsupported=0 "$2"]=]
    sh ${OUT} ${OUT}/virprove-loops.txt)
  vcc_test_properties(virprove-loops PROPERTIES TIMEOUT 1800 PROCESSORS 4)
  vcc_add_test(NAME virprove-right COMMAND ${OUT}/virprove --expect --limit 60 --timeout 60000 ${virprove_right})
endif()
