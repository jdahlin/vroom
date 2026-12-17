// C++ phase 1 to 4 as clang: no trigraphs from C++17, raw strings, digit
// separators and the alternative tokens in #if
??=define replaced 1
#if 1 and not 0 and (2 bitor 1) == 3
long big = 1'000'000;
#endif
const char *raw = R"x(??=)x";
#if __has_cpp_attribute(nodiscard) > 1
int attribute = __has_cpp_attribute(nodiscard);
#endif
