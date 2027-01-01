# 350 programs in one file of 66,000 lines, each checked against a checksum
include("${CMAKE_CURRENT_LIST_DIR}/../../library-tests.cmake")
library_tests(REPO kostya/index-cpp REF c377a8d016aaa3a411cd6b51c4c72c3b663defcd
    SHA512 ac8fdd4e2af111b1b03ab43a657331d18ecf8fb561dd1aa000b856177a9c0596bcb3710b5f7f862483c89c5756b3c7e06d3b54b5e0be8f7a670e334388590cc4
    SUBDIR cmake)
