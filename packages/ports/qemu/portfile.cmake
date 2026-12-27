# QEMU's own configure (meson underneath), compiler v++ in the *-vcc triplets and clang in the stock ones (the
# reference).  Scope: x86_64-linux-user plus tools; the port runs `meson test` (the unit tests) inside the install.
vcpkg_download_distfile(ARCHIVE
    URLS "https://download.qemu.org/qemu-${VERSION}.tar.xz"
    FILENAME "qemu-${VERSION}.tar.xz"
    SHA512 40102a009a539f9e7836d7aa9d26a2b31bd796531fd684fc9d8a88aee1cfe3f4ed50e43c4e9fa5968465e3762fbc3e7e946120b4471c32a5941fdd224368cc6b)
vcpkg_extract_source_archive(SOURCE_PATH ARCHIVE "${ARCHIVE}")

if(DEFINED ENV{VCC_BUILD})
    set(vcc_bin "$ENV{VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()
if(VCPKG_CHAINLOAD_TOOLCHAIN_FILE MATCHES "vcc-toolchain")
    set(QEMU_CC "${vcc_bin}/v++")
    set(QEMU_CXX "${vcc_bin}/v++")
else()
    set(QEMU_CC clang)
    set(QEMU_CXX clang++)
endif()

# configure makes a virtualenv and installs its bundled meson wheel with pip: the host python needs ensurepip
# (Debian's python3-venv); without it a seeded environment from uv is used
vcpkg_find_acquire_program(PYTHON3)
execute_process(COMMAND "${PYTHON3}" -c "import ensurepip" RESULT_VARIABLE have_ensurepip OUTPUT_QUIET ERROR_QUIET)
if(NOT have_ensurepip EQUAL 0)
    find_program(UV uv HINTS "$ENV{HOME}/.local/bin" REQUIRED)
    set(seeded "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-python")
    vcpkg_execute_required_process(COMMAND "${UV}" venv --seed --clear "${seeded}"
        WORKING_DIRECTORY "${CURRENT_BUILDTREES_DIR}" LOGNAME python-${TARGET_TRIPLET})
    set(PYTHON3 "${seeded}/bin/python3")
endif()
set(build "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${build}")
file(MAKE_DIRECTORY "${build}")
vcpkg_execute_required_process(
    COMMAND "${SOURCE_PATH}/configure" --cc=${QEMU_CC} --cxx=${QEMU_CXX} --host-cc=${QEMU_CC}
        --prefix=${CURRENT_PACKAGES_DIR} --target-list=x86_64-linux-user --disable-system --disable-docs
        --disable-werror --python=${PYTHON3}
        # 16-byte atomics are libatomic calls (as GCC: even with -mcx16 only clang inlines cmpxchg16b)
        --extra-ldflags=-latomic
    WORKING_DIRECTORY "${build}"
    LOGNAME configure-${TARGET_TRIPLET})
vcpkg_execute_required_process(COMMAND ninja WORKING_DIRECTORY "${build}" LOGNAME build-${TARGET_TRIPLET})
vcpkg_execute_required_process(COMMAND ninja test WORKING_DIRECTORY "${build}" LOGNAME test-${TARGET_TRIPLET})
vcpkg_execute_required_process(COMMAND ninja install WORKING_DIRECTORY "${build}" LOGNAME install-${TARGET_TRIPLET})
file(INSTALL "${SOURCE_PATH}/COPYING" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}" RENAME copyright)
