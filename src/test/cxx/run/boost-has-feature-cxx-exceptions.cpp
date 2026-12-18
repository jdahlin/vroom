// Boost.Config clang.hpp: !__has_feature(cxx_exceptions) defines
// BOOST_NO_EXCEPTIONS, which hid current_exception_diagnostic_information.
#if !__has_feature(cxx_exceptions) || !__has_extension(cxx_exceptions)
#error cxx_exceptions
#endif
int main() { return 0; }
