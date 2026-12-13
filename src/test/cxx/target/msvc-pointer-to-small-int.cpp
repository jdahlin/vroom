// [impl.clang] x86_64-pc-windows-msvc: a pointer cast to a smaller integer type
// is -Wpointer-to-int-cast there, an error on the other targets.
long to_long(int *p) { return (long)p; }
short to_short(int *p) { return (short)p; }
