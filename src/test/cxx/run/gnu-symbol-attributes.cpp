//% skip when=os:darwin why=its assembler names lack Mach-O's underscore
/* [ext:gnu_attributes], [ext:gnu_asm_label]: what a declaration's
   attributes ask of its symbol, wherever they are written */
int order;
int started, startedlate;

__attribute__((constructor(200))) static void first()
{
    started = ++order;
}
static void second() __attribute__((constructor(201)));
static void second()
{
    startedlate = ++order;
}

/* two functions and a variable by the names their labels give */
int renamed(int) __asm__("given_name");
extern "C" int given_name(int);
int renamed(int a)
{
    return a + 1;
}
int plain __asm__("given_object") = 7;
extern "C" int given_object;

/* a weak function no unit defines has a null address; a weak definition
   is a definition */
extern "C" void nowhere() __attribute__((weak));
__attribute__((weak)) int replaceable()
{
    return 3;
}
__attribute__((weak)) int replaceable_object = 4;

/* the machine mode's type */
typedef int wide __attribute__((mode(DI)));
typedef unsigned narrow __attribute__((__mode__(__QI__)));
int short_object __attribute__((mode(HI)));

inline __attribute__((used)) int kept()
{
    return 5;
}
__attribute__((visibility("hidden"))) int hidden()
{
    return 6;
}
int placed __attribute__((section(".data.placed"))) = 8;

template <class T>
__attribute__((visibility("hidden"), noinline)) T twice(T a)
{
    return a + a;
}

int main()
{
    if (started != 1 || startedlate != 2)
        return 1;
    if (given_name(4) != 5 || renamed(1) != 2)
        return 2;
    given_object = 9;
    if (plain != 9)
        return 3;
    if (nowhere)
        return 4;
    if (replaceable() != 3 || replaceable_object != 4)
        return 5;
    if (sizeof(wide) != 8 || sizeof(narrow) != 1 || narrow(-1) != 255)
        return 6;
    if (sizeof short_object != 2)
        return 7;
    if (hidden() != 6 || placed != 8 || twice(21) != 42)
        return 8;
    return 0;
}
