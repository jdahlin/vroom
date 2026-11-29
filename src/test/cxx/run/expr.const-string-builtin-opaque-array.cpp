/* A string builtin of an array that is not constexpr, in a condition the
   front end tries to fold: it has no values to read (crashed). */
char buf[64];

int main()
{
    __builtin_strcpy(buf, "mystring");
    if (__builtin_strcmp(buf, "mystring") != 0)
        return 1;
    if (__builtin_strlen(buf) != 8)
        return 2;
    if (__builtin_memcmp(buf, "mystring", 8) != 0)
        return 3;
    if (__builtin_memchr(buf, 's', 8) != buf + 2)
        return 4;
    return 0;
}
