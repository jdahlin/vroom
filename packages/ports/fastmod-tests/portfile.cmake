# (the full tests take several minutes; the quick ones are what its CI runs)
include("${CMAKE_CURRENT_LIST_DIR}/../../library-tests.cmake")
library_tests(REPO lemire/fastmod REF 1f3f5dc81e561a9b02a19a59cd577aa413799c96
    SHA512 7e1bcbd9a06a13da55f249c7deb03dbac90cea59c451fe89d080a1c46de1567d84fc41776bc827d4b4196a4644c2623c469c2abf6dc40f3ef7f776a16ae06e94
    OPTIONS -DFASTMOD_QUICK_TESTS=ON)
