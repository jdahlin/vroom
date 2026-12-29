# OpenTTD 15.3, dedicated build.  Built by the triplet's compiler; the install runs `openttd -h` of the result.
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO OpenTTD/OpenTTD
    REF ${VERSION}
    SHA512 01324f1e2bc7a0781a0f67a687b5025afb72c21afb80dd0a49c26ff0c6b4576f7f9988f549d76c2c347c1d623fde8a7d90d2fa5f6f408c2ba7218269d39f57bb
    HEAD_REF master
    # tcp_content.cpp calls TryGetBaseSetFile, which only base_media_func.h defines: it linked as long as another
    # file kept a copy that it had not inlined ([temp.pre]: explicitly instantiated in some translation unit)
    PATCHES instantiate-base-set-file.patch
)
vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DOPTION_DEDICATED=ON
        -DOPTION_USE_ASSERTS=ON
        -DCMAKE_DISABLE_FIND_PACKAGE_Doxygen=ON
)
# The *-vcc triplets configure as cross builds (vcpkg passes CMAKE_SYSTEM_NAME), where CMake
# leaves the generator tools (`COMMAND strgen`, `settingsgen`) as bare names: put the directories
# the tools are built in on PATH.
foreach(config dbg rel)
    foreach(tool strgen settingsgen)
        vcpkg_add_to_path("${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-${config}/src/${tool}")
    endforeach()
endforeach()
vcpkg_cmake_build()
vcpkg_execute_required_process(
    COMMAND "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel/openttd" -h
    WORKING_DIRECTORY "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel"
    LOGNAME "run-${TARGET_TRIPLET}")
file(INSTALL "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel/openttd" DESTINATION "${CURRENT_PACKAGES_DIR}/tools/openttd"
     USE_SOURCE_PERMISSIONS)
file(INSTALL "${SOURCE_PATH}/COPYING.md" DESTINATION "${CURRENT_PACKAGES_DIR}/share/openttd" RENAME copyright)
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
