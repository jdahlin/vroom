# Real projects built by vcpkg with v++ (the *-vcc triplets), then run.  Included by src/tests.cmake; the tests exist when a vcpkg checkout is found (VCPKG_ROOT, or
# work/vcpkg: `git clone https://github.com/microsoft/vcpkg work/vcpkg && work/vcpkg/bootstrap-vcpkg.sh`)
# and are labelled `packages`.  They are slow and the vcc preset leaves them out;
# run them with `build/linux/src/vtest --tests --preset packages`.  The registry commit is pinned by
# packages/vcpkg.json's builtin-baseline; the overlay ports, triplets and patches are in this directory.
find_program(VCPKG vcpkg HINTS "$ENV{VCPKG_ROOT}" "${SRC}/../work/vcpkg" "${SRC}/../../../../work/vcpkg" NO_DEFAULT_PATH)
if(VCPKG AND NOT MSVC)
  get_filename_component(vcpkg_root "${VCPKG}" DIRECTORY)
  get_filename_component(PKG "${SRC}/../packages" ABSOLUTE)
  if(CMAKE_SYSTEM_PROCESSOR MATCHES "aarch64|arm64")
    set(pkg_arch arm64)
  else()
    set(pkg_arch x64)
  endif()
  set(PKG_BUILD "${OUT}/../vcpkg")
  get_filename_component(PKG_BUILD "${PKG_BUILD}" ABSOLUTE)
  # PKG_INSTALL(triplet): the vcpkg install of one port in one triplet, into the build tree
  set(package_root installed)
  function(package_install name port triplet)
    vcc_add_test(NAME packages.${name}.${triplet} COMMAND ${CMAKE_COMMAND} -E env VCPKG_ROOT=${vcpkg_root}
      ${emscripten_environment} ${VCPKG} install ${port} --classic --triplet=${triplet} --overlay-triplets=${PKG}/triplets
      --overlay-ports=${PKG}/ports --x-install-root=${PKG_BUILD}/${package_root}
      --x-buildtrees-root=${PKG_BUILD}/buildtrees --x-packages-root=${PKG_BUILD}/packages
      --downloads-root=${vcpkg_root}/downloads --x-cmake-args=-DVCC_BUILD=${OUT} ${ARGN})
    vcc_test_properties(packages.${name}.${triplet} PROPERTIES LABELS "packages" TIMEOUT 1800
      RESOURCE_LOCK vcpkg-install)
  endfunction()

  # emcc for the *-emscripten-vcc triplets: work/emscripten (src/scripts/fetch-testsuites.sh emscripten, not pruned) with
  # v++ and vlink where it looks for clang and wasm-ld, and a cache of its own: the system libraries there are v++'s
  set(emscripten_environment "")
  find_program(EMCC emcc HINTS "${SRC}/../work/emscripten/emscripten" "${SRC}/../../../../work/emscripten/emscripten" NO_DEFAULT_PATH)
  if(EMCC)
    get_filename_component(emscripten_root "${EMCC}" DIRECTORY)
    get_filename_component(emscripten_install "${emscripten_root}" DIRECTORY)
    get_filename_component(emscripten_work "${emscripten_install}" DIRECTORY)
    set(tools "${PKG_BUILD}/emscripten/bin")
    file(MAKE_DIRECTORY "${tools}")
    file(GLOB llvm_tools "${emscripten_install}/bin/llvm-*" "${emscripten_install}/bin/clang-scan-deps")
    foreach(tool IN LISTS llvm_tools)
      get_filename_component(tool_name "${tool}" NAME)
      file(CREATE_LINK "${tool}" "${tools}/${tool_name}" SYMBOLIC)
    endforeach()
    file(CREATE_LINK "${OUT}/vcc" "${tools}/clang" SYMBOLIC)
    file(CREATE_LINK "${OUT}/v++" "${tools}/clang++" SYMBOLIC)
    file(CREATE_LINK "${OUT}/vlink" "${tools}/wasm-ld" SYMBOLIC)
    file(CONFIGURE OUTPUT "${PKG_BUILD}/emscripten/config" CONTENT "LLVM_ROOT = '${tools}'
BINARYEN_ROOT = '${emscripten_install}'
NODE_JS = '${emscripten_work}/node/bin/node'
CACHE = '${PKG_BUILD}/emscripten/cache'
")
    set(emscripten_environment "EM_CONFIG=${PKG_BUILD}/emscripten/config" "EMSCRIPTEN_ROOT=${emscripten_root}"
      "PATH=${emscripten_work}/node/bin:$ENV{PATH}")
  endif()

  # the installs: the libraries first (the programs of the next ports link them), then the
  # projects; nlohmann-json-tests, openttd, postgresql, skia, skia-full, v8, webkit-jsc, webkit-wpe, chromium, boost-tests and libreoffice test inside their install (the port runs the project's
  # tests / `openttd -h` / `make check-world` / `dm` / `mjsunit` / `jsc -e` / a page in a headless view;
  # chromium loads one in headless_shell; libreoffice's `make unitcheck slowcheck`)
  set(libraries zlib liblzma libpng lzo sqlite3)
  foreach(port ${libraries} stockfish nlohmann-json-tests openttd postgresql skia skia-full v8 webkit-jsc webkit-wpe chromium libreoffice)
    package_install(${port} ${port} ${pkg_arch}-linux-vcc)
  endforeach()
  package_install(sqlite3-tests sqlite3-tests ${pkg_arch}-linux-vcc)
  # Daniel Lemire's libraries (SIMD kernels chosen at run time), each built with its tests, which run in the install
  foreach(library ada croaring ewahboolarray fast-float fastbase64 fastmod fastpfor simdcomp
      simdcompressionandintersection simdjson simdutf streamvbyte xor-singleheader)
    package_install(${library} ${library}-tests ${pkg_arch}-linux-vcc)
  endforeach()
  # 350 programs in one file (index-cpp), at -O0 to -O3, checked by their checksums in the install
  package_install(index-cpp index-cpp-tests ${pkg_arch}-linux-vcc)
  # {fmt} with its C++20 module and the test that imports it
  package_install(fmt fmt-tests ${pkg_arch}-linux-vcc)
  # (39,000 steps, 4.3 hours on six processors)
  vcc_test_properties(packages.chromium.${pkg_arch}-linux-vcc PROPERTIES TIMEOUT 36000)
  # (16,000 files and 628 test programs: 1.2 hours on four processors)
  vcc_test_properties(packages.libreoffice.${pkg_arch}-linux-vcc PROPERTIES TIMEOUT 36000)
  # every Boost library's tests, 160 directories, by the libraries' first letters: hours on six processors.  Each part is
  # an install of its own, and none is taken from vcpkg's cache, which knows nothing of the part
  foreach(letters a-c d-g h-n o-z)
    set(package_root installed-boost-tests-${letters})
    package_install(boost-tests-${letters} boost-tests ${pkg_arch}-linux-vcc "--x-cmake-args=-DVCC_BOOST_LIBS=^libs/[${letters}]"
      --binarysource=clear)
    vcc_test_properties(packages.boost-tests-${letters}.${pkg_arch}-linux-vcc PROPERTIES TIMEOUT 36000)
  endforeach()
  set(package_root installed)
  # the whole of LLVM 23 (clang, lld, lldb, mlir, flang, polly, bolt and the runtimes) and its tests; it runs lit in the
  # install
  package_install(llvm llvm-tests ${pkg_arch}-linux-vcc)
  # (12,700 steps and the runtimes' 3,000, then every test)
  vcc_test_properties(packages.llvm.${pkg_arch}-linux-vcc PROPERTIES TIMEOUT 86400)
  # the CPython interpreter; the install runs `make test`
  package_install(cpython cpython ${pkg_arch}-linux-vcc)
  # the ffmpeg program is a feature (the default ones are the libraries)
  package_install(ffmpeg "ffmpeg[ffmpeg]" ${pkg_arch}-linux-vcc)
  # (hours on the nightly job's four processors: webkit-wpe is 2,900 files and its libraries)
  foreach(port ffmpeg openttd postgresql skia skia-full v8 webkit-jsc webkit-wpe)
    vcc_test_properties(packages.${port}.${pkg_arch}-linux-vcc PROPERTIES TIMEOUT 18000)
  endforeach()
  vcc_test_properties(packages.libpng.${pkg_arch}-linux-vcc packages.openttd.${pkg_arch}-linux-vcc
    packages.postgresql.${pkg_arch}-linux-vcc packages.skia.${pkg_arch}-linux-vcc
    PROPERTIES DEPENDS packages.zlib.${pkg_arch}-linux-vcc)

  # package_smoke(NAME SOURCE LIBRARY...): a program linked with each build's static libraries runs and prints PASS_RE
  function(package_smoke name source pass_re)
    foreach(t ${pkg_arch}-linux-vcc)
      set(inst ${PKG_BUILD}/installed/${t})
      set(libs "")
      foreach(l ${ARGN})
        list(APPEND libs ${inst}/lib/${l})
      endforeach()
      vcc_add_test(NAME packages.${name}.smoke.${t} COMMAND ${OUT}/vcc ${PKG}/tests/${source} -I${inst}/include ${libs}
        -lm -ldl -lpthread -o ${PKG_BUILD}/${name}-smoke-${t})
      vcc_add_test(NAME packages.${name}.smoke-run.${t} COMMAND ${PKG_BUILD}/${name}-smoke-${t})
      vcc_test_properties(packages.${name}.smoke.${t} PROPERTIES LABELS "packages" FIXTURES_SETUP ${name}-smoke-${t}
        DEPENDS "packages.${name}.${t}")
      vcc_test_properties(packages.${name}.smoke-run.${t} PROPERTIES LABELS "packages" FIXTURES_REQUIRED ${name}-smoke-${t}
        PASS_REGULAR_EXPRESSION "${pass_re}")
    endforeach()
  endfunction()
  package_smoke(sqlite3 sqlite3-smoke.c "sum=30 ok" libsqlite3.a)
  package_smoke(zlib zlib-smoke.c "zlib .* ok" libz.a)
  package_smoke(liblzma lzma-smoke.c "lzma ok" liblzma.a)
  package_smoke(libpng png-smoke.c "png .* ok" libpng16.a libz.a)

  # WebAssembly: the libraries and their smoke programs, SQLite's fuzzcheck, run by node
  if(EMCC)
    foreach(t wasm32-emscripten-vcc wasm64-emscripten-vcc)
      foreach(port ${libraries} sqlite3-tests)
        package_install(${port} ${port} ${t})
      endforeach()
      vcc_test_properties(packages.libpng.${t} PROPERTIES DEPENDS packages.zlib.${t})
    endforeach()
    # FATE's tests that need no samples (packages/ports/ffmpeg-tests), with simd128 and threads
    package_install(ffmpeg-tests ffmpeg-tests wasm32-emscripten-vcc)
    # CPython and 21 of its test files (it has no wasm64)
    package_install(cpython-tests cpython-tests wasm32-emscripten-vcc)
    # (Skia's build has no wasm64; dm with simd128 and threads)
    package_install(skia skia wasm32-emscripten-vcc)
    vcc_test_properties(packages.skia.wasm32-emscripten-vcc PROPERTIES DEPENDS packages.libpng.wasm32-emscripten-vcc)
    # emscripten_smoke(NAME SOURCE PASS_RE LIBRARY...): as package_smoke, linked by emcc
    function(emscripten_smoke name source pass_re)
      foreach(width 32 64)
        set(t wasm${width}-emscripten-vcc)
        set(inst ${PKG_BUILD}/installed/${t})
        set(libs "")
        foreach(l ${ARGN})
          list(APPEND libs ${inst}/lib/${l})
        endforeach()
        vcc_add_test(NAME packages.${name}.smoke.${t} COMMAND ${CMAKE_COMMAND} -E env ${emscripten_environment} ${EMCC}
          -m${width} -O2 -fwasm-exceptions -sSUPPORT_LONGJMP=wasm -sALLOW_MEMORY_GROWTH -Wno-version-check
          ${PKG}/tests/${source} -I${inst}/include ${libs} -o ${PKG_BUILD}/${name}-smoke-${t}.js)
        vcc_add_test(NAME packages.${name}.smoke-run.${t} COMMAND ${emscripten_work}/node/bin/node
          ${PKG_BUILD}/${name}-smoke-${t}.js)
        # (emcc's cache is one: a program builds the system libraries it is the first to need)
        vcc_test_properties(packages.${name}.smoke.${t} PROPERTIES LABELS "packages" FIXTURES_SETUP ${name}-smoke-${t}
          DEPENDS "packages.${name}.${t}" RESOURCE_LOCK vcpkg-install)
        vcc_test_properties(packages.${name}.smoke-run.${t} PROPERTIES LABELS "packages"
          FIXTURES_REQUIRED ${name}-smoke-${t} PASS_REGULAR_EXPRESSION "${pass_re}")
      endforeach()
    endfunction()
    emscripten_smoke(sqlite3 sqlite3-smoke.c "sum=30 ok" libsqlite3.a)
    emscripten_smoke(zlib zlib-smoke.c "zlib .* ok" libz.a)
    emscripten_smoke(liblzma lzma-smoke.c "lzma ok" liblzma.a)
    emscripten_smoke(libpng png-smoke.c "png .* ok" libpng16.a libz.a)
  endif()

  # stockfish: `bench` searches a fixed set of positions; the node count is the one clang's build gives
  vcc_add_test(NAME packages.stockfish.bench COMMAND ${CMAKE_COMMAND}
    -DA=${PKG_BUILD}/installed/${pkg_arch}-linux-vcc/tools/stockfish/stockfish
    "-DARGS=bench;16;1;10" "-DPATTERN=Nodes searched  *: ([0-9]+)" -DEXPECTED=359960
    -P ${PKG}/tests/check-output.cmake)
  vcc_test_properties(packages.stockfish.bench PROPERTIES LABELS "packages" TIMEOUT 600
    DEPENDS "packages.stockfish.${pkg_arch}-linux-vcc")
endif()
