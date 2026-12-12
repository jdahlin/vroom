// [basic.stc.dynamic]: the global allocation and deallocation functions (as cl.exe names them)
void *operator new(decltype(sizeof 0)) { return 0; }
void *operator new[](decltype(sizeof 0)) { return 0; }
void operator delete(void *) noexcept {}
void operator delete[](void *) noexcept {}
void operator delete(void *, decltype(sizeof 0)) noexcept {}
// MSVC: ??2@YAPEAX_K@Z
// MSVC: ??_U@YAPEAX_K@Z
// MSVC: ??3@YAXPEAX@Z
// MSVC: ??_V@YAXPEAX@Z
// MSVC: ??3@YAXPEAX_K@Z
