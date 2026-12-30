# The builtin tables and the reader that generates them.
# ---- generated builtin tables (tools/gen-builtin-registrations.py) ----
# A build-time generator only (never part of vcc itself): self-hosting
# (CMAKE_CXX_COMPILER=vcc) still builds it with a real host compiler, since
# C++ code generation does not implement exceptions yet (PLAN-vir-eh.md).
set(reader_SRC tools/clang-builtins/main.cpp tools/clang-builtins/reader.cpp tools/clang-builtins/arm.cpp)
if(VCC_BUILTIN_READER_CXX)
  # The reader stays at ${OUT}/clang-builtin-reader (src/scripts/vcc-builtins.py finds it
  # there) and `clang-builtin-reader` stays a buildable target; the imported
  # executable the generators use has its own name.
  set(reader_bin "${OUT}/clang-builtin-reader")
  add_custom_command(OUTPUT ${reader_bin}
    COMMAND ${VCC_BUILTIN_READER_CXX} -std=c++23 -O2 -Wall -Wextra ${vcc_werror_flag}
            ${reader_SRC} -o ${reader_bin}
    DEPENDS ${reader_SRC} tools/clang-builtins/reader.h
    WORKING_DIRECTORY "${SRC}" COMMENT "Building clang-builtin-reader with ${VCC_BUILTIN_READER_CXX}")
  add_custom_target(clang-builtin-reader DEPENDS ${reader_bin})
  add_executable(clang-builtin-reader-imported IMPORTED GLOBAL)
  set_target_properties(clang-builtin-reader-imported PROPERTIES IMPORTED_LOCATION ${reader_bin})
  add_dependencies(clang-builtin-reader-imported clang-builtin-reader)
  set(reader_target clang-builtin-reader-imported)
else()
  add_executable(clang-builtin-reader ${reader_SRC})
  set(reader_target clang-builtin-reader)
  if(MSVC)
    target_compile_options(clang-builtin-reader PRIVATE /nologo /std:c++latest /permissive- /Zc:__cplusplus /utf-8 /EHsc /O2)
    target_compile_definitions(clang-builtin-reader PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
  else()
    target_compile_options(clang-builtin-reader PRIVATE -std=c++23 -O2 -Wall -Wextra ${vcc_werror_flag})
  endif()
endif()
file(GLOB builtin_td CONFIGURE_DEPENDS "${SRC}/third_party/clang-builtins/clang/include/clang/Basic/*.td")
set(BUILTIN_GENERATED
  ${GEN}/frontend/integer-builtins.h ${GEN}/frontend/stdc-builtins.h
  ${GEN}/frontend/cxx-builtins.h ${GEN}/frontend/sema-builtins.h
  ${GEN}/frontend/sema-x86-builtins.h
  ${GEN}/frontend/cplusplus/c/target-builtins.h
  ${GEN}/frontend/cplusplus/c/builtin-stubs.h ${GEN}/frontend/x86-instructions.h)
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_custom_command(OUTPUT ${BUILTIN_GENERATED}
  COMMAND Python3::Interpreter tools/gen-builtin-registrations.py
          --reader $<TARGET_FILE:${reader_target}> --output-root ${GEN}
  DEPENDS ${reader_target} tools/gen-builtin-registrations.py ${builtin_td}
          frontend/cplusplus/c/builtins-registry.cpp
          include/frontend/x86-stencil-names.h
          include/frontend/builtin-fold.h
  WORKING_DIRECTORY "${SRC}" COMMENT "Generating the builtin tables")
add_custom_target(builtin-registrations DEPENDS ${BUILTIN_GENERATED})
add_custom_target(clang-builtin-reader-check
  COMMAND Python3::Interpreter scripts/vcc-builtins.py --check-clang-reader
          --clang-reader $<TARGET_FILE:${reader_target}>
  COMMAND Python3::Interpreter tools/gen-builtin-registrations.py --check
          --reader $<TARGET_FILE:${reader_target}> --output-root ${GEN}
  DEPENDS builtin-registrations WORKING_DIRECTORY "${SRC}" USES_TERMINAL)
