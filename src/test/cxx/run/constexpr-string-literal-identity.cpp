// [lex.string]/9, [expr.eq]/3.1 in constant evaluation, as clang: a pointer
// to a string literal held by a constexpr variable is the same each time
// it is read, and a literal's address is not an object's.
constexpr const char *string = "hello";
constexpr const char *also_string = string;
static_assert(string == string, "");
static_assert(string == also_string, "");
static_assert(also_string + 1 == string + 1, "");
static_assert(string[1] == 'e', "");

char x;
constexpr char arr[2] = {};
static_assert("a" != &x, "");
static_assert("ab" != arr, "");
static_assert(+"foo" != +"bar", "");

int main()
{
    const char *volatile s = also_string;
    if (s[4] != 'o' || string != also_string)
        return 1;
    return 0;
}
