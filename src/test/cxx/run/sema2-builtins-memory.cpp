/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [impl.clang] the memory and string builtins are calls of the C
   library's functions, beside the program's own declarations of them;
   memmove of overlapping bytes.  The exit status is the number of wrong
   values */
extern "C" void *memcpy(void *, const void *, decltype(sizeof 0));
static_assert(noexcept(__builtin_strlen("")));
template <class T> unsigned long length(const T *s)
{
    return __builtin_strlen(s);
}
int main()
{
    int wrong = 0;
    char bytes[8];
    wrong += __builtin_memset(bytes, 0, 8) != bytes;
    wrong += __builtin_memcpy(bytes, "abcdef", 7) != bytes;
    wrong += memcpy(bytes, "abcdef", 7) != bytes;
    wrong += __builtin_strlen(bytes) != 6;
    wrong += length("four") != 4;
    wrong += __builtin_strcmp(bytes, "abcdef") != 0;
    wrong += __builtin_strcmp(bytes, "abd") >= 0;
    __builtin_memmove(bytes + 1, bytes, 5);
    wrong += __builtin_memcmp(bytes, "aabcde", 7) != 0;
    __builtin_memmove(bytes, bytes + 1, 6);
    wrong += __builtin_memcmp(bytes, "abcde", 6) != 0;
    wrong += __builtin_memchr(bytes, 'c', 6) != bytes + 2;
    wrong += __builtin_memchr(bytes, 'z', 6) != nullptr;
    int from = 41;
    int to = 0;
    __builtin_memcpy(&to, &from, sizeof to);
    wrong += to != 41;
    return wrong;
}
