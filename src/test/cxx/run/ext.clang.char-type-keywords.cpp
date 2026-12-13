/* cxx-run-flags: -std=c++98 */
/* [ext:clang_char_type_keywords] __char16_t and __char32_t are char16_t and
   char32_t where the standard's keywords are off (libc++'s <__config> in
   C++03 typedefs them) */
typedef __char16_t my_char16;
typedef __char32_t my_char32;
int main()
{
    my_char16 a = 0x1234;
    my_char32 b = 0x12345;
    if (sizeof(a) != 2 || sizeof(b) != 4)
        return 1;
    return (a != 0x1234) + 2 * (b != 0x12345);
}
