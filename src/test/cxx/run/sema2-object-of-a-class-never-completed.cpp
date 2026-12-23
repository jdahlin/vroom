/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-object-of-a-class-never-completed-other.cpp */
/* [basic.types]/5: an object of a class this unit only declares is named, referred to and its address kept, in a default argument (V8's kNoOOMDetails), a call, a constant table and a lambda */
struct Details;
struct Process {
    static const Details none;
    static const Details heap;
    static int fatal(const Details &details = none);
};
int value(const Details &details);
static const Details *const table[] = {&Process::none, &Process::heap};
const Details &chosen = Process::heap;
int main()
{
    auto call = [] { return Process::fatal(); };
    static const Details *const local = &Process::none;
    return !(call() == 3 && Process::fatal(Process::heap) == 40000 &&
             value(*table[1]) == 40000 && value(chosen) == 40000 &&
             local == table[0] && table[0] != table[1]);
}
