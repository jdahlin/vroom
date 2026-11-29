// [dcl.init.string]/1, /3: a constexpr character array initialized by a
// string-literal is read by the constant evaluator, as are the table a
// lambda fills from it (libc++'s text_encoding alias offsets).
constexpr char name[] = "ab";
constexpr char padded[5] = "cd";
constexpr char16_t wide[] = u"ef";
constexpr const char (&alias)[3] = name;
static_assert(name[1] == 'b' && name[2] == 0);
static_assert(padded[1] == 'd' && padded[4] == 0);
static_assert(wide[1] == u'f' && alias[0] == 'a');

struct Encodings {
    static constexpr unsigned long long count = 5;
    static constexpr char aliases[] = "ab\0cd\0ef\0gh\0";
    struct Offsets {
        unsigned short table[count];
    };
    static constexpr Offsets offsets = [] {
        Offsets made{};
        made.table[0] = sizeof(aliases) - 1;
        unsigned long long index = 1;
        for (unsigned short at = 0;
             at < sizeof(aliases) - 1 && index < count; at++) {
            if (aliases[at] == '\0')
                made.table[index++] = at + 1;
        }
        return made;
    }();
};
static_assert(Encodings::offsets.table[1] == 3);

constexpr int sum()
{
    char local[4] = "xy";
    local[2] = 1;
    return local[0] + local[1] + local[2] + local[3];
}
static_assert(sum() == 'x' + 'y' + 1);

int main()
{
    return Encodings::offsets.table[4] - 12 + (sum() - 'x' - 'y' - 1);
}
