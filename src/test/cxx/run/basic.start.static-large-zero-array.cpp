/* cxx-run-flags: -std=c++20 */
/* [basic.start.static]/2: an array of more elements than the evaluator
   expands (its steps give out in the elements' constructors), all zero from
   one element's construction, is data: constinit refuses a dynamic one */
struct Cell {
    constexpr Cell() : value()
    {
    }
    int value;
};

struct Counter {
    Cell key, uses;
};

constinit Counter table[1 << 18];
constinit Counter grid[600][500];

int main()
{
    return table[0].uses.value + table[(1 << 18) - 1].key.value +
           grid[599][499].uses.value;
}
