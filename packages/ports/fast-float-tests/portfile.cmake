# (its CMake takes the two at the head of their main branch)
vcpkg_from_github(OUT_SOURCE_PATH doctest REPO lemire/doctest REF dfb11445b941a75813c26aa9184f08c6ce774615 SHA512 f3efd226cc80f15ffc1dc888e1697454033f33b0c2d8cc33c23c452b756e5df89158993bbdf86d045a9ba7fbd0c6089e08e704ef2589bb4a9bb253fbd487c880)
vcpkg_from_github(OUT_SOURCE_PATH supplemental REPO fastfloat/supplemental_test_files REF 088643e8d5010bd3d1540fe48685601b43b9a3e5 SHA512 34d7c01cb036f5317507fac72f5c7d41f11aacc3d87c102068fbc849e77637a1955c2313a02347dfebc60b85cf831a3274af5639919d7683bd8e19ef5c66a86c)
include("${CMAKE_CURRENT_LIST_DIR}/../../library-tests.cmake")
library_tests(REPO fastfloat/fast_float REF 4cac4cd08c48fc7aa985136383734cbdbd3e3c11
    SHA512 565a5de484161437ad650ce927e5bfa626b8b0e3f510a24d3a6fff6f00e9e37ad50c5c4683d73036d3bd44ef3c4aef4867e5dbbeffc47a89466e57a6b230a364
    OPTIONS -DFASTFLOAT_TEST=ON
        -DFETCHCONTENT_SOURCE_DIR_DOCTEST=${doctest}
        -DFETCHCONTENT_SOURCE_DIR_SUPPLEMENTAL_TEST_FILES=${supplemental})
