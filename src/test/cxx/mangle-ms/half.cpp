// The 16-bit floating types of clang's own: classes of the namespace __clang.
// [ext:clang_float16]
void half(__fp16 *) {}
// MANGLE: ?half@@YAXPEAU_Half@__clang@@@Z
void float16(_Float16) {}
// MANGLE: ?float16@@YAXU_Float16@__clang@@@Z
