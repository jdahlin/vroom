// The library of names-app.cpp: which of its functions names.version exports.  unfinished() is none of them, so
// --gc-sections drops it and what it calls need not be defined.
namespace engine
{
struct Object {
    int number;
};
int start(int count, char **)
{
    return count + 1;
}
int start(Object *object)
{
    return object->number;
}
struct Manager {
    static Manager &shared();
    int use(Object *object, const Object &);
    int state = 3;
};
Manager &Manager::shared()
{
    static Manager manager;
    return manager;
}
int Manager::use(Object *object, const Object &other)
{
    return object->number + other.number + state;
}
int helper_first()
{
    return 5;
}
int helper_fallback()
{
    return 9;
}
int helper_second(long)
{
    return 6;
}
void nowhere();
void unfinished()
{
    nowhere();
}
} // namespace engine
extern "C" int c_star(void)
{
    return 7;
}
extern "C" int c_starry(void)
{
    return 8;
}
