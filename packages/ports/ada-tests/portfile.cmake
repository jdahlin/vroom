include("${CMAKE_CURRENT_LIST_DIR}/../../library-tests.cmake")
library_tests(REPO ada-url/ada REF 93ade64587c6e4c40df48354baec670e59e477dd
    SHA512 54e0c0b2fcbb165f9f7091aa9d3e0db6560d1cc3620a07829a3aee8d379ee5e68726d60a12127a97e6db629346fee811916edbfd8c50fe5e11e1d0ab461b6d7b
    OPTIONS -DADA_TESTING=ON)
