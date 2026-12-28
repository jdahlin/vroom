/* The names of a WebAssembly function outside its module mean nothing on another target. */
//% flags --target=x86_64-linux-gnu -std=c++20
__attribute__((export_name("a"))) int f();
__attribute__((import_module("m"), import_name("n"))) int h();
