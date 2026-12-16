# driver: compile jobs

One compile job from a clang command line: `job.cpp` calls the pieces (`cmdline.cpp`, `searchpath.cpp`, `predef.cpp`, `depfile.cpp`, `output.cpp`, the link steps). Checked by CTest (`src/tests.cmake`).
