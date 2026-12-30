# Compile and link flags, include directories, file maps.  After host.cmake.
# ---- flags (the Makefile's VCC_CFLAGS, VCC_FAST, VCC_LDFLAGS) ----
if(MSVC)
  # cl: the flags are all ours (no build type adds /RTC1, /Od or /EHsc); no sanitizers, LTO or PGO yet
  foreach(lang C CXX)
    set(CMAKE_${lang}_FLAGS "" CACHE STRING "" FORCE)
    foreach(cfg DEBUG RELEASE RELWITHDEBINFO MINSIZEREL)
      set(CMAKE_${lang}_FLAGS_${cfg} "" CACHE STRING "" FORCE)
    endforeach()
  endforeach()
  if(VCC_SANITIZE OR VCC_LTO OR VCC_PGO)
    message(FATAL_ERROR "VCC_SANITIZE, VCC_LTO and VCC_PGO are not supported with cl")
  endif()
  # C4068: the sources' GCC and clang pragmas, which cl does not know
  set(MSVC_OPT "/O1" CACHE STRING "cl optimization flags")
  set(cxx_dialect /std:c++latest /permissive- /Zc:__cplusplus /Zc:preprocessor /utf-8 /EHs-c- /GR-)
  # what the host headers need before <windows.h>: for every cl that reads them (tests.cmake runs one by hand)
  set(msvc_host_flags /FIhost/posix.h -D_CRT_SECURE_NO_WARNINGS -DNOMINMAX -D_CRT_NONSTDC_NO_DEPRECATE -DWIN32_LEAN_AND_MEAN)
  set(vcc_cflags /nologo /Z7 /W1 /wd4068 /w14700 /w14701 /w14703 ${msvc_host_flags} "-DVCC_INCDIR=\"${SRC}/headers\"")
  set(san_flags "")
  set(san_ld "")
  set(lto "")
  set(pgo "")
  set(pthread_flag "")
  if(VCC_WERROR)
    list(APPEND vcc_cflags /WX)
  endif()
  set(vcc_fast ${vcc_cflags} ${MSVC_OPT})
  set(vcc_ldflags /STACK:67108864 /INCREMENTAL:NO /DEBUG /OPT:REF /OPT:ICF) # (a .pdb beside every program: stacks, profilers, debuggers) # (64 MB: the parser's recursion)
  set(CPLUSPLUS_FLAGS "")
else()
set(pthread_flag -pthread)
set(cxx_dialect -std=gnu++23 -fno-exceptions -fno-rtti)
# The sources are C that also compiles as C++; keep C++ from warning on its idioms
set(dialect_warn -Wno-missing-field-initializers -Wno-missing-braces)
if(vcc_clang)
  list(APPEND dialect_warn -Wno-c99-designator -Wno-vla-cxx-extension
    -Wno-writable-strings -Wno-deprecated-anon-enum-enum-conversion)
endif()
set(extra_warn -Wmissing-prototypes -Wunreachable-code -Wnull-dereference
  -Wredundant-decls -Wpointer-arith -Wextra-semi -Wcovered-switch-default
  -Wduplicate-enum -Wloop-analysis -Wunused-member-function -Wshadow-field -Wmissing-noreturn
  -Wundef -Wmissing-variable-declarations -Wformat=2 -Wno-format-nonliteral
  -Wconditional-uninitialized -Wcast-qual -Wunreachable-code-aggressive
  -Wunused-macros -Wextra-semi-stmt -Wformat-signedness
  -Wshadow-uncaptured-local -Wimplicit-int-conversion
  -Wshorten-64-to-32 -Wshadow -Wsign-conversion)
set(vcc_cflags -O2 -Wall -Wextra -Wimplicit-fallthrough -Wno-unused-parameter)
if(VCC_EXTRA_WARNINGS AND vcc_clang) # the extra warnings are clang's
  list(APPEND vcc_cflags ${extra_warn})
endif()
if(NOT vcc_clang)
  # GCC warnings that report what the sources do on purpose, or that clang has
  # no counterpart of and that are false positives here:
  #   format-truncation, stringop-truncation: bounded snprintf/strncpy into
  #     fixed buffers and Mach-O's 16-byte names truncate by design
  #   format-zero-length: an empty print() is a harmless call
  #   clobbered: GCC's guess about locals across setjmp; clang has no such check
  list(APPEND dialect_warn -Wno-format-truncation -Wno-stringop-truncation
    -Wno-format-zero-length -Wno-clobbered)
endif()
list(APPEND vcc_cflags ${dialect_warn})
if(APPLE)
  # Recent macOS SDKs mark sprintf(3) deprecated in favour of snprintf(3);
  # vcc's own callers already bound their buffers by hand, and glibc (Linux)
  # does not deprecate it, so this is SDK noise, not a vcc diagnostic.
  list(APPEND vcc_cflags -Wno-deprecated-declarations)
endif()
if(VCC_WERROR)
  list(APPEND vcc_cflags -Werror)
endif()
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND NOT APPLE)
  # vtest is linked with -pie (tools.cmake); a distribution's GCC compiles for it by default, GNU's own does not
  list(APPEND vcc_cflags -fPIE)
endif()
list(APPEND vcc_cflags ${host_defs} "-DVCC_INCDIR=\"${SRC}/headers\"")
set(san_flags "")
set(san_ld "")
set(vcc_opt -O2 ${host_cpu})
if(VCC_SANITIZE)
  set(vcc_opt -O1 ${host_cpu})
  set(san_flags -O1 -g -fno-omit-frame-pointer -Wno-deprecated-declarations)
  if(VCC_SANITIZE STREQUAL "address")
    list(APPEND san_flags -fsanitize=address,undefined)
    # ASan's frames are 2-3x larger: a 64 MB main stack for the parser's recursion
    if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
      set(san_ld "-Wl,-stack_size,0x4000000")
    endif()
  else()
    list(APPEND san_flags -fsanitize=thread)
  endif()
  if(VCC_LTO)
    message(FATAL_ERROR "the sanitizer variants build without LTO")
  endif()
endif()
list(APPEND vcc_cflags ${san_flags})
# ThinLTO is clang's: a GCC host has -flto=auto
set(vcc_lto "${VCC_LTO}")
if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU" AND vcc_lto STREQUAL "-flto=thin")
  set(vcc_lto "-flto=auto")
endif()
separate_arguments(lto UNIX_COMMAND "${vcc_lto}")
separate_arguments(pgo UNIX_COMMAND "${VCC_PGO}")
set(vcc_fast ${vcc_cflags} ${vcc_opt} ${pgo} -pthread)
# -O3 also at link time: the driver passes it to ld, which then folds code
set(vcc_ldflags -O3 ${san_flags} ${san_ld} ${pgo} ${lto})
if(lto)
  if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Darwin")
    list(APPEND vcc_ldflags "-Wl,-cache_path_lto,${CMAKE_BINARY_DIR}/lto-cache")
  else()
    list(APPEND vcc_ldflags "-Wl,--thinlto-cache-dir=${CMAKE_BINARY_DIR}/lto-cache" -fuse-ld=lld)
    # calls across files inlined up to 400, not 250: the front end's rules are
    # many small functions (2 to 3% fewer cycles on SQLite, the standard headers
    # and Stockfish's search.cpp, 1% in the C front end; v++ is 1.7 MB larger
    # and links 10% slower; 800 gave no more)
    if(vcc_clang)
      list(APPEND vcc_ldflags "-Wl,-mllvm,-inline-threshold=400")
    endif()
  endif()
endif()
# The C++ front end's subset of C++ (doc/PLAN-cxx-spec.md, Conventions)
set(CPLUSPLUS_FLAGS -fno-rtti -Wold-style-cast ${vcc_werror_flag})
if(vcc_clang)
  list(APPEND CPLUSPLUS_FLAGS -Wglobal-constructors -Wexit-time-destructors)
endif()
endif() # (MSVC's flags above, the others' here)
# the host layer: <host/*.h> is include/host-posix/host or include/host-windows/host
if(CMAKE_HOST_SYSTEM_NAME STREQUAL "Windows")
  set(host_layer windows)
else()
  set(host_layer posix)
endif()
set(vcc_includes "${SRC}/include" "${SRC}/include/host-${host_layer}" "${GEN}")
if(CMAKE_SYSTEM_NAME STREQUAL "Darwin" OR host_layer STREQUAL "windows")
  list(APPEND vcc_includes "${SRC}/include/host-elf") # <elf.h> (the suites read ELF files)
endif()

# The Makefile compiles a source by its path relative to src/, so __FILE__
# (VBUG's messages) is that path; a header found through -Iinclude keeps its
# absolute path, and so do the files a unity TU includes.  Map each source
# directory but include/ back to the relative path.
set(file_maps "")
if(NOT MSVC)
  if(vcc_clang)
    set(file_maps "-fdebug-compilation-dir=${SRC}")
  else()
    set(file_maps "-fdebug-prefix-map=${SRC}=.")
  endif()
  file(GLOB src_dirs LIST_DIRECTORIES true RELATIVE "${SRC}" "${SRC}/*")
  foreach(d IN LISTS src_dirs)
    if(IS_DIRECTORY "${SRC}/${d}" AND NOT d STREQUAL "include" AND NOT d STREQUAL "cmake")
      list(APPEND file_maps "-ffile-prefix-map=${SRC}/${d}/=${d}/")
    endif()
  endforeach()
endif()
