# What the *-emscripten-vcc triplets share: emcc and its CMake files, with v++ as its clang and vlink as its
# wasm-ld.  EM_CONFIG names Emscripten's configuration (packages/tests.cmake writes one: LLVM_ROOT is a directory with
# v++ as clang and clang++, vlink as wasm-ld; CACHE is where emcc keeps the system libraries it builds with them) and
# EMSCRIPTEN_ROOT the directory of emcc.
set(VCPKG_ENV_PASSTHROUGH_UNTRACKED EM_CONFIG EMSCRIPTEN_ROOT PATH)
set(VCPKG_CRT_LINKAGE dynamic)
set(VCPKG_LIBRARY_LINKAGE static)
set(VCPKG_CMAKE_SYSTEM_NAME Emscripten)
set(VCPKG_CHAINLOAD_TOOLCHAIN_FILE "${VCPKG_ROOT_DIR}/scripts/toolchains/emscripten.cmake")
# (exceptions and longjmp are WebAssembly's own: v++ refuses the ones through JavaScript.  The warning is that clang
# is a release older than the one emcc comes with)
set(_flags "-fwasm-exceptions -sSUPPORT_LONGJMP=wasm -Wno-version-check")
if(VCPKG_TARGET_ARCHITECTURE STREQUAL "wasm64")
  string(APPEND _flags " -m64")
endif()
set(VCPKG_C_FLAGS "${_flags}")
set(VCPKG_CXX_FLAGS "${_flags}")
set(VCPKG_LINKER_FLAGS "${_flags}")
