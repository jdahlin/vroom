// [impl.clang] std::nullptr_t keeps the width check on every target (clang:
// "cast from pointer to smaller type"), the MSVC target's warning is for pointers
short n() { return reinterpret_cast<short>(nullptr); }
