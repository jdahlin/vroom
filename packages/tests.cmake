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

  foreach(port sqlite3 stockfish)
    package_install(${port} ${port} ${pkg_arch}-linux-vcc)
    package_install(${port} ${port} ${pkg_arch}-linux) # clang: the reference
  endforeach()

  # sqlite3: a program linked with each build's library runs and prints the same sum
  foreach(t ${pkg_arch}-linux-vcc ${pkg_arch}-linux)
    add_test(NAME packages.sqlite3.smoke.${t} COMMAND ${OUT}/v++ ${PKG}/tests/sqlite3-smoke.c
      -I${PKG_BUILD}/installed/${t}/include ${PKG_BUILD}/installed/${t}/lib/libsqlite3.a -lm -ldl -lpthread
      -o ${PKG_BUILD}/sqlite3-smoke-${t})
    add_test(NAME packages.sqlite3.smoke-run.${t} COMMAND ${PKG_BUILD}/sqlite3-smoke-${t})
    set_tests_properties(packages.sqlite3.smoke.${t} PROPERTIES LABELS "packages" DEPENDS packages.sqlite3.${t}
      FIXTURES_SETUP sqlite3-smoke-${t})
    set_tests_properties(packages.sqlite3.smoke-run.${t} PROPERTIES LABELS "packages" FIXTURES_REQUIRED sqlite3-smoke-${t}
      PASS_REGULAR_EXPRESSION "sum=30")
  endforeach()
  set_tests_properties(packages.sqlite3.smoke.${pkg_arch}-linux PROPERTIES DEPENDS packages.sqlite3.${pkg_arch}-linux)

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
