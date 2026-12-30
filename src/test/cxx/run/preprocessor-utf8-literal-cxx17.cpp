/* cxx-run-flags: -std=c++17 */
/* [lex.ccon]: before C++20 a u8 character literal is a char, signed in #if
   too */
#if u8'\0' - 1 > 0
#error u8 literals are of type char
#endif
static_assert(sizeof(u8'a') == 1);
int main()
{
    return 0;
}
