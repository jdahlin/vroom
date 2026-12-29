# FMT_MODULE: the module `fmt` (src/fmt.cc) by CMake's FILE_SET CXX_MODULES, and module-test, which imports it
include("${CMAKE_CURRENT_LIST_DIR}/../../library-tests.cmake")
library_tests(REPO fmtlib/fmt REF 12.2.1
    SHA512 d00479330c8b8c6a61a9420ac86c855964c3b611c0989158921a1ff7d1cac09f91cdec56219aebfbca0c47a3bdea98139620d45edaf14641b73288dcb3a6cc1c
    OPTIONS -DFMT_TEST=ON -DFMT_DOC=OFF -DFMT_MODULE=ON -DCMAKE_CXX_STANDARD=20)
