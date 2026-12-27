/* [basic.start.static]/3, [impl.clang]: an address converted to an integer as
   wide and back, with an integer added, is static data: read before any
   dynamic initialization, as Boost.DLL's exported aliases are; one through a
   narrower type is the value the conversions give */
using word = __UINTPTR_TYPE__;

static int answer()
{
    return 42;
}
int object[4];

extern const void *alias;
extern word element;
extern char *second;
struct Entry {
    const void *address;
    word number;
};
extern Entry entries[2];

static int early()
{
    int right = 0;
    right += alias == reinterpret_cast<const void *>(&answer);
    right += element == reinterpret_cast<word>(&object[2]);
    right += second == reinterpret_cast<char *>(&object[1]);
    right += entries[1].address == &object[3];
    right += entries[0].number == reinterpret_cast<word>(&object[0]) - 8;
    return right;
}
int seen = early();

const void *alias =
    reinterpret_cast<const void *>(reinterpret_cast<word>(&answer));
word element = 2 * sizeof(int) + reinterpret_cast<word>(&object[0]);
char *second = reinterpret_cast<char *>(reinterpret_cast<word>(object) + 4);
Entry entries[2] = {
    {nullptr, reinterpret_cast<word>(&object[0]) - 8},
    {reinterpret_cast<const void *>(reinterpret_cast<word>(&object[3])), 0}};

word narrowed =
    static_cast<unsigned char>(reinterpret_cast<word>(&object[1]));
word difference =
    reinterpret_cast<word>(&object[3]) - reinterpret_cast<word>(&object[1]);

int main()
{
    if (seen != 5)
        return 1;
    if (narrowed !=
        static_cast<unsigned char>(reinterpret_cast<word>(&object[1])))
        return 2;
    return difference != 8;
}
