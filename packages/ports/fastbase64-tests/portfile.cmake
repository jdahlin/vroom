# (it has a Makefile only; build/ has the same in CMake)
include("${CMAKE_CURRENT_LIST_DIR}/../../library-tests.cmake")
library_tests(REPO lemire/fastbase64 REF a2e0967dfcb8f0129ea45b9b24cc410e4cac117f
    SHA512 0b350b9265cb504c2d84923ea85a40996434cf617351b518946076550ae49eb9585232ea6e88cf8b51b24caf047afce69e3cebd819ffd4d67c352db733bf250d
    SUBDIR build)
