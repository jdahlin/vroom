# Real projects built by vcpkg with v++ (the *-vcc triplets) and with clang (the stock triplet), then
# compared.  Included by src/tests.cmake; the tests exist when a vcpkg checkout is found (VCPKG_ROOT, or
# work/vcpkg: `git clone https://github.com/microsoft/vcpkg work/vcpkg && work/vcpkg/bootstrap-vcpkg.sh`)
# and are labelled `packages`: `ctest --preset vcc -L packages`.  The registry commit is pinned by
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
  function(package_install name port triplet)
    add_test(NAME packages.${name}.${triplet} COMMAND ${CMAKE_COMMAND} -E env VCPKG_ROOT=${vcpkg_root} VCC_BUILD=${OUT}
      ${VCPKG} install ${port} --classic --triplet=${triplet} --overlay-triplets=${PKG}/triplets
      --overlay-ports=${PKG}/ports --x-install-root=${PKG_BUILD}/installed
      --x-buildtrees-root=${PKG_BUILD}/buildtrees --x-packages-root=${PKG_BUILD}/packages
      --downloads-root=${vcpkg_root}/downloads)
    set_tests_properties(packages.${name}.${triplet} PROPERTIES LABELS "packages" TIMEOUT 1800
      RESOURCE_LOCK vcpkg-install)
  endfunction()

  # the installs, in both triplets: the libraries first (the programs of the next ports link them), then the
  # projects; nlohmann-json-tests and openttd test inside their install (the port runs the project's tests / `openttd -h`)
  set(libraries zlib liblzma libpng lzo sqlite3)
  foreach(port ${libraries} stockfish nlohmann-json-tests openttd)
    package_install(${port} ${port} ${pkg_arch}-linux-vcc)
    package_install(${port} ${port} ${pkg_arch}-linux) # clang: the reference
  endforeach()
  set_tests_properties(packages.libpng.${pkg_arch}-linux-vcc packages.openttd.${pkg_arch}-linux-vcc
    PROPERTIES DEPENDS packages.zlib.${pkg_arch}-linux-vcc)

  # package_smoke(NAME SOURCE LIBRARY...): a program linked with each build's static libraries runs and prints PASS_RE
  function(package_smoke name source pass_re)
    foreach(t ${pkg_arch}-linux-vcc ${pkg_arch}-linux)
      set(inst ${PKG_BUILD}/installed/${t})
      set(libs "")
      foreach(l ${ARGN})
        list(APPEND libs ${inst}/lib/${l})
      endforeach()
      add_test(NAME packages.${name}.smoke.${t} COMMAND ${OUT}/v++ ${PKG}/tests/${source} -I${inst}/include ${libs}
        -lm -ldl -lpthread -o ${PKG_BUILD}/${name}-smoke-${t})
      add_test(NAME packages.${name}.smoke-run.${t} COMMAND ${PKG_BUILD}/${name}-smoke-${t})
      set_tests_properties(packages.${name}.smoke.${t} PROPERTIES LABELS "packages" FIXTURES_SETUP ${name}-smoke-${t}
        DEPENDS "packages.${name}.${t}")
      set_tests_properties(packages.${name}.smoke-run.${t} PROPERTIES LABELS "packages" FIXTURES_REQUIRED ${name}-smoke-${t}
        PASS_REGULAR_EXPRESSION "${pass_re}")
    endforeach()
  endfunction()
  package_smoke(sqlite3 sqlite3-smoke.c "sum=30" libsqlite3.a)
  package_smoke(zlib zlib-smoke.c "zlib .* ok" libz.a)
  package_smoke(liblzma lzma-smoke.c "lzma ok" liblzma.a)
  # xfail: TODO.md T-packages-lzma (vcc's liblzma crashes in lzma_decode); remove with the fix
  set_tests_properties(packages.liblzma.smoke-run.${pkg_arch}-linux-vcc PROPERTIES WILL_FAIL TRUE)
  package_smoke(libpng png-smoke.c "png .* ok" libpng16.a libz.a)

  # stockfish: `bench` searches a fixed set of positions; the node count must be the clang build's
  add_test(NAME packages.stockfish.bench COMMAND ${CMAKE_COMMAND}
    -DA=${PKG_BUILD}/installed/${pkg_arch}-linux-vcc/tools/stockfish/stockfish
    -DB=${PKG_BUILD}/installed/${pkg_arch}-linux/tools/stockfish/stockfish
    "-DARGS=bench;16;1;10" "-DPATTERN=Nodes searched  *: ([0-9]+)"
    -P ${PKG}/tests/compare-output.cmake)
  set_tests_properties(packages.stockfish.bench PROPERTIES LABELS "packages" TIMEOUT 600
    DEPENDS "packages.stockfish.${pkg_arch}-linux-vcc;packages.stockfish.${pkg_arch}-linux"
    WILL_FAIL TRUE) # xfail: TODO.md T-packages-stockfish (vcc's build throws std::bad_cast at start); remove with the fix
endif()
