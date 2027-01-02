# LibreOffice's own configure and make, with v++ (the vcc build in VCC_BUILD, default build/linux/src of the
# checkout) for everything: the office, the forty libraries it bundles, the generators it runs while it builds.
# No desktop, Java or Python.  The install runs LibreOffice's unit and slow tests, and converts a document.
# Needs autoconf, automake, bison, flex, gperf, nasm, perl and libxml2's and libxslt's programs.
set(VCPKG_BUILD_TYPE release)
vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO LibreOffice/core
    REF "libreoffice-${VERSION}"
    SHA512 74db4d1da95a65c1287cf26a06a940814c173919bb14b6fce7e8d9b12117f164080e83a7d951f1edf2a8da19736ce6b77d46cb6889a1a6f9b1cf4c45563e9cf7
)
# (what bin/lo-pack-sources adds to the released archives: without it make takes the sources for a git checkout)
file(WRITE "${SOURCE_PATH}/sources.ver" "lo_sources_ver=${VERSION}\n")
if(VCC_BUILD)
    set(vcc_bin "${VCC_BUILD}")
else()
    get_filename_component(vcc_bin "${CMAKE_CURRENT_LIST_DIR}/../../../build/linux/src" ABSOLUTE)
endif()

set(build "${CURRENT_BUILDTREES_DIR}/${TARGET_TRIPLET}-rel")
file(REMOVE_RECURSE "${build}")
file(MAKE_DIRECTORY "${build}")

# Only the libraries this port asks for: another port's ICU or libxml2 in the same directory would be found before
# the ones LibreOffice bundles.
set(system "${CURRENT_BUILDTREES_DIR}/system-${TARGET_TRIPLET}")
file(REMOVE_RECURSE "${system}")
file(MAKE_DIRECTORY "${system}/include" "${system}/lib/pkgconfig" "${system}/share/pkgconfig")
foreach(pattern
        include/boost "include/expat*.h" include/fast_float include/frozen include/glm
        "include/tommath*.h" include/zconf.h include/zlib.h "include/zstd*.h" include/zdict.h
        "lib/libboost_*" "lib/libexpat*" "lib/libtommath*" "lib/libz.*" "lib/libzstd*"
        lib/pkgconfig/expat.pc lib/pkgconfig/libtommath.pc lib/pkgconfig/libzstd.pc
        lib/pkgconfig/zlib.pc)
    file(GLOB found "${CURRENT_INSTALLED_DIR}/${pattern}")
    get_filename_component(directory "${system}/${pattern}" DIRECTORY)
    foreach(one IN LISTS found)
        get_filename_component(name "${one}" NAME)
        file(CREATE_LINK "${one}" "${directory}/${name}" SYMBOLIC)
    endforeach()
endforeach()

# The tests that cannot pass here:
# - connectivity_commontools and services ask for the MariaDB driver and for Python, which are off
# - TODO: #2174 the CompilerTests are clang's -verify, which v++ did not have when this was written
function(leave_out module test)
    vcpkg_replace_string("${SOURCE_PATH}/${module}" "${test}" "")
endfunction()
leave_out(connectivity/Module_connectivity.mk "\tCppunitTest_connectivity_commontools \\\n")
leave_out(postprocess/Module_postprocess.mk "\tCppunitTest_services \\\n")
foreach(module o3tl sal)
    vcpkg_replace_string("${SOURCE_PATH}/${module}/Module_${module}.mk" "$(if $(COM_IS_CLANG)," "$(if ,")
endforeach()
# - sfx2_misc wants a read-only file refused, which root's is not
execute_process(COMMAND id -u OUTPUT_VARIABLE user OUTPUT_STRIP_TRAILING_WHITESPACE)
if(user STREQUAL "0")
    leave_out(sfx2/Module_sfx2.mk "    CppunitTest_sfx2_misc \\\n")
endif()

# (configure records it: sw_htmlexport needs the sources outside the directory of temporary files)
file(MAKE_DIRECTORY "${build}/tmp")
set(ENV{TMPDIR} "${build}/tmp")
set(ENV{PKG_CONFIG_PATH} "${system}/lib/pkgconfig")
set(ENV{CPATH} "${system}/include")
set(ENV{LIBRARY_PATH} "${system}/lib")

set(cxx "${vcc_bin}/v++")
if(VCPKG_TARGET_ARCHITECTURE STREQUAL "arm64")
    # TODO: #2074 Highway chooses SVE at run time where the CPU has it, and vroom's <arm_sve.h> has few of the intrinsics
    string(APPEND cxx " -DHWY_DISABLED_TARGETS=HWY_ALL_SVE")
endif()

vcpkg_execute_required_process(
    COMMAND "${SOURCE_PATH}/autogen.sh" "--srcdir=${SOURCE_PATH}"
        "CC=${vcc_bin}/vcc" "CXX=${cxx}" "CPPFLAGS=-isystem ${system}/include" "LDFLAGS=-L${system}/lib"
        --enable-option-checking=fatal --with-parallelism=${VCPKG_CONCURRENCY}
        "--with-external-tar=${DOWNLOADS}/libreoffice" --enable-fetch-external
        --without-java --without-help --without-doxygen --without-myspell-dicts --without-junit
        --without-gssapi
        --disable-gui --disable-cups --disable-dbus --disable-gstreamer-1-0 --disable-opencl --disable-skia
        --disable-ccache --disable-pch --disable-odk --disable-online-update --disable-python --disable-ldap
        --disable-coinmp
        --disable-firebird-sdbc --disable-mariadb-sdbc --disable-postgresql-sdbc
        --with-system-boost "--with-boost=${system}" --with-system-expat
        --with-system-fast-float --with-system-frozen --with-system-glm --with-system-libtommath
        --with-system-zlib --with-system-zstd
        --without-system-fontconfig --without-system-freetype --without-system-nss
    WORKING_DIRECTORY "${build}"
    LOGNAME configure-${TARGET_TRIPLET})
file(MAKE_DIRECTORY "${DOWNLOADS}/libreoffice")
vcpkg_execute_required_process(COMMAND make build-non-l10n-only
    WORKING_DIRECTORY "${build}" LOGNAME build-${TARGET_TRIPLET})

# The tests measure text: with the fonts LibreOffice bundles, not the machine's own of the same names.
file(WRITE "${build}/fonts.conf" "<?xml version=\"1.0\"?><!DOCTYPE fontconfig SYSTEM \"fonts.dtd\"><fontconfig>\
<include ignore_missing=\"yes\">/etc/fonts/conf.d</include><cachedir>${build}/fontcache</cachedir></fontconfig>\n")
set(ENV{FONTCONFIG_FILE} "${build}/fonts.conf")
vcpkg_execute_required_process(COMMAND make unitcheck slowcheck
    WORKING_DIRECTORY "${build}" LOGNAME test-${TARGET_TRIPLET})

file(WRITE "${build}/tmp/sum.csv" "20,22,=A1+B1\n")
vcpkg_execute_required_process(
    COMMAND "${build}/instdir/program/soffice" "-env:UserInstallation=file://${build}/tmp/user"
        --headless --convert-to ods sum.csv
    WORKING_DIRECTORY "${build}/tmp" LOGNAME run-ods-${TARGET_TRIPLET})
vcpkg_execute_required_process(
    COMMAND "${build}/instdir/program/soffice" "-env:UserInstallation=file://${build}/tmp/user"
        --headless --convert-to html sum.ods
    WORKING_DIRECTORY "${build}/tmp" LOGNAME run-html-${TARGET_TRIPLET})
file(READ "${build}/tmp/sum.html" page)
if(NOT page MATCHES ">42<|>42.*</td>")
    message(FATAL_ERROR "soffice did not calculate 20 + 22: ${build}/tmp/sum.html")
endif()

file(INSTALL "${build}/instdir/" DESTINATION "${CURRENT_PACKAGES_DIR}/tools/libreoffice" USE_SOURCE_PERMISSIONS)
vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/COPYING.MPL" "${SOURCE_PATH}/COPYING.LGPL" "${SOURCE_PATH}/COPYING")
set(VCPKG_POLICY_EMPTY_INCLUDE_FOLDER enabled)
