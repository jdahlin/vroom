# `cmake --install build/cmake/vcc --prefix DIR`: what a release holds (.github/workflows/nightly.yml).  DIR may be
# moved: v++ finds its headers from where it is (bin/driver/process-line.cpp).
#   bin/              v++, vcc, vrustc, vlink, vasm, the built files as they are
#   lib/vcc/headers/  vcc's own headers
#   lib/vcc/libv++.a  Linux: the compiled part of vroom's own C++ library
#   lib/vcc/include/  Linux: the resource headers it was configured with (clang's: stddef.h, the intrinsics)
#   share/doc/vcc/    the licences
if(NOT MSVC)
  install(PROGRAMS "${OUT}/v++" "${OUT}/vcc" "${OUT}/vrustc" "${OUT}/vlink" "${OUT}/vasm" DESTINATION bin)
  install(DIRECTORY "${SRC}/headers/" DESTINATION lib/vcc/headers)
  if(TARGET libvxx)
    install(FILES "${OUT}/libv++.a" DESTINATION lib/vcc)
  endif()
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    install(DIRECTORY "${resource_inc}/" DESTINATION lib/vcc/include)
  endif()
  install(FILES "${SRC}/../LICENSE" DESTINATION share/doc/vcc)
  install(FILES "${SRC}/third_party/clang-builtins/clang/LICENSE.TXT" DESTINATION share/doc/vcc
    RENAME LICENSE-clang.txt)
endif()
