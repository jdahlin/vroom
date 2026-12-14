# The source files of vpp on a Windows host, one per line: cmake -P src/print-sources.cmake (bench/msvc-self.py
# compiles them for the MSVC target).  The lists are sources.cmake's, the same as CMakeLists.txt builds from.
set(CMAKE_CURRENT_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(CMAKE_HOST_WIN32 TRUE)
include("${CMAKE_CURRENT_LIST_DIR}/sources.cmake")
set(vpp_files bin/vpp/vpp.cpp bin/vpp/rename-symbol.cpp ${LEX_SRC} ${LIB_SRC} ${AS_FILES} ${as_SRC} ${obj_SRC}
  ${PP_SRC} ${pp_SRC} ${cc_SRC} ${codegen_SRC} ${driver_SRC} ${vir_SRC} ${gen_SRC} ${VIRA_SRC} ${cplusplus_SRC}
  ${cxxlower_SRC})
list(REMOVE_DUPLICATES vpp_files)
list(JOIN vpp_files "\n" text)
message("${text}")
