// The message of a failed static_assert, and a deleted function's, is the
// string's value: its simple escapes are read ([lex.ccon]/3)
static_assert(sizeof(int) == 0, "store it in an \"auto\" variable\?");
static_assert(sizeof(int) == 0, "two " "pieces: \'b\' \\ \"c\"");
template <class T> struct empty {
    static_assert(sizeof(T) == 0, "a\ttab in \"T\"");
};
empty<int> object;
