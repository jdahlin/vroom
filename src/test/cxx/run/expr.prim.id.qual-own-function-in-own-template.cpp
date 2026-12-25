/* cxx-run-flags: -std=c++20 -fsema2 */
// [temp.dep.type]/9, [class.qual]: a member class's static functions called by its name in a function of
// the class template, before anything completes the member class, and offsetof of its members
extern "C" int printf(const char *, ...);
template <int k> struct Table {
    struct Chunk {
        Chunk *next; struct Mark { unsigned begin, end; } mark; unsigned long long r; unsigned data[1];
        static constexpr long next_at() { return __builtin_offsetof(Chunk, next); }
        static constexpr long mark_at() { return __builtin_offsetof(Chunk, mark) + __builtin_offsetof(Mark, end); }
        static constexpr long data_at() { return __builtin_offsetof(Chunk, data); }
    };
    long sum() { return Chunk::next_at() + 100 * Chunk::mark_at() + 10000 * Chunk::data_at() + k; }
};
int main() { Table<1> t; printf("%ld\n", t.sum()); }
