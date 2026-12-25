// [ext:clang_atomic] an implicit read of a 16-byte atomic object is libatomic's: not generated, never two plain loads
_Atomic(unsigned __int128) wide;
unsigned __int128 read() { return wide; }
