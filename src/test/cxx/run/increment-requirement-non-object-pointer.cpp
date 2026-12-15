/* cxx-run-flags: -std=c++20 */
/* [expr.pre.incr]/1, [expr.prim.req]: ++ of a pointer to void, to a function, to an array of unknown bound or to
   a class being defined is ill-formed, so a requirement of it is unsatisfied (libstdc++'s __cpp17_iterator, asked
   about basic_json* inside basic_json) */
template <class I> concept Incrementable = requires(I it) { ++it; };
static_assert(!Incrementable<void *>);
static_assert(!Incrementable<int (*)()>);
static_assert(!Incrementable<int (*)[]>);
static_assert(Incrementable<int *>);
struct Json {
    static constexpr bool self_pointer = Incrementable<Json *>;
    int v;
};
static_assert(!Json::self_pointer);
int main() { return Json::self_pointer ? 1 : 0; }
