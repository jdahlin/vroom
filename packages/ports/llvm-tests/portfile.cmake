# The whole of LLVM built by v++ (the vcc build in $VCC_BUILD, default build/linux/src of the checkout), with
# assertions, and its tests run.  No directory above the build may have a name that begins with a dot: modularize
# passes over such paths, and its test fails.  Two builds:
# - llvm/ with every project and target; `check-all` is their unit and regression tests
# - runtimes/, the libraries a compiled program links: in LLVM's own build the new clang compiles these, which
#   would test nothing of v++, so they are a build of their own with v++, tested by the first build's lit and FileCheck
set(VCPKG_BUILD_TYPE release)
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO llvm/llvm-project
    REF "llvmorg-${VERSION}"
    SHA512 c9c8f83860cfea722dc79e9c03f4a9c5cf2f24fb5f89f5ddf5c238898bbba4f1234cf1910d684e160884b87fa254b094a87ef068ed176a90c6a87a5a65909689
    HEAD_REF main
    PATCHES
        # clang-tidy keeps the custom checks of the file before, whose options are freed (doc/UPSTREAM-BUGS.md)
        custom-checks-of-freed-options.patch
)
# With a system name CMake takes this for a cross build, and LLVM then builds TableGen with the machine's compiler
unset(VCPKG_CMAKE_SYSTEM_NAME)
vcpkg_find_acquire_program(PYTHON3)
set(lit_arguments "-DLLVM_LIT_ARGS=-sv -j${VCPKG_CONCURRENCY}")

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}/llvm"
    OPTIONS
        "-DLLVM_ENABLE_PROJECTS=clang;clang-tools-extra;lld;lldb;mlir;flang;polly;bolt"
        -DLLVM_TARGETS_TO_BUILD=all
        -DLLVM_ENABLE_ASSERTIONS=ON
        -DLLVM_INCLUDE_TESTS=ON
        -DLLVM_BUILD_TESTS=ON
        -DLLVM_ENABLE_ZLIB=FORCE_ON
        -DLLVM_ENABLE_ZSTD=FORCE_ON
        -DLLVM_ENABLE_LIBXML2=FORCE_ON
        -DLLVM_PARALLEL_LINK_JOBS=2
        "-DPython3_EXECUTABLE=${PYTHON3}"
        "${lit_arguments}"
)
set(build "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
vcpkg_cmake_build(LOGFILE_BASE build-projects)
vcpkg_execute_required_process(COMMAND ninja check-all
    WORKING_DIRECTORY "${build}" LOGNAME "check-projects-${TARGET_TRIPLET}")

# compiler-rt's tests are about clang's instrumentation: they are compiled by the first build's clang and linked with
# the libraries v++ made.  The others' tests are compiled by v++ too.
set(runtimes "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-runtimes")
file(REMOVE_RECURSE "${runtimes}")
vcpkg_execute_required_process(
    COMMAND "${CMAKE_COMMAND}" -G Ninja -S "${SOURCE_PATH}/runtimes" -B "${runtimes}"
        "-DCMAKE_TOOLCHAIN_FILE=${VCPKG_CHAINLOAD_TOOLCHAIN_FILE}"
        "-DVCPKG_TARGET_ARCHITECTURE=${VCPKG_TARGET_ARCHITECTURE}"
        -DCMAKE_BUILD_TYPE=Release
        "-DLLVM_ENABLE_RUNTIMES=compiler-rt;libunwind;libcxxabi;libcxx;openmp"
        -DLLVM_ENABLE_ASSERTIONS=ON
        -DLLVM_INCLUDE_TESTS=ON
        "-DLLVM_BINARY_DIR=${build}"
        "-DLLVM_TOOLS_BINARY_DIR=${build}/bin"
        "-DCOMPILER_RT_TEST_COMPILER=${build}/bin/clang"
        "-DPython3_EXECUTABLE=${PYTHON3}"
        "${lit_arguments}"
    WORKING_DIRECTORY "${CURRENT_BUILDTREES_DIR}"
    LOGNAME "config-runtimes-${TARGET_TRIPLET}")
vcpkg_execute_required_process(COMMAND ninja
    WORKING_DIRECTORY "${runtimes}" LOGNAME "build-runtimes-${TARGET_TRIPLET}")
vcpkg_execute_required_process(COMMAND ninja check-compiler-rt check-unwind check-cxxabi check-cxx check-openmp
    WORKING_DIRECTORY "${runtimes}" LOGNAME "check-runtimes-${TARGET_TRIPLET}")

file(WRITE "${CURRENT_PACKAGES_DIR}/share/${PORT}/tested" "tests of llvm-project ${VERSION} passed with ${TARGET_TRIPLET}\n")
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE.TXT")
set(VCPKG_POLICY_EMPTY_PACKAGE enabled)
