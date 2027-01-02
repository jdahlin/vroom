# The source files of v++ on a Windows host, one per line: cmake -P src/print-sources.cmake (src/scripts/msvc-self.py
# compiles them for the MSVC target).  The lists are sources.cmake's, the same as CMakeLists.txt builds from.
set(CMAKE_CURRENT_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}")
set(CMAKE_HOST_WIN32 TRUE)
include("${CMAKE_CURRENT_LIST_DIR}/sources.cmake")
set(vxx_files ${interface_SRC} bin/v++/v++.cpp bin/v++/batch.cpp bin/v++/program.cpp bin/driver/process-line.cpp bin/driver/output.cpp
  bin/v++/debug-bundle.cpp ${LEX_SRC} ${LIB_SRC} ${AS_FILES} ${as_SRC} ${obj_SRC}
  ${PP_SRC} ${diag_SRC} ${pp_SRC} ${cc_SRC} ${c_lower_SRC} ${codegen_SRC} ${vroom_SRC} ${command_SRC} ${vir_SRC} ${gen_SRC} ${VIRA_SRC} ${cplusplus_SRC}
  ${rust_SRC} ${LD_SRC} ${LD_PARTS})
list(REMOVE_DUPLICATES vxx_files)
list(JOIN vxx_files "\n" text)
message("${text}")
