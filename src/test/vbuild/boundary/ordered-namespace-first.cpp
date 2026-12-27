// shared: the file's first token opens the unnamed namespace, which a file it
// does not include has opened: it is this file's, before what follows
namespace
{
struct Counted {
    static int count;
};
int Counted::count = 4;
}
int counted()
{
    return ++Counted::count;
}
