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

/* a constant read of an element runs no constructor again */
constexpr Cell cells[3][5000];
static_assert(cells[2][4999].value == 0);
struct Row {
    Cell inner[5000];
};
constexpr Row row;
static_assert(row.inner[4999].value == 0);
struct Member {
    int Cell::*pointer = nullptr;
};
constinit Member members[5000] = {};

/* a dynamic class's elements need their vptrs */
struct Shape {
    int sides;
    constexpr Shape() : sides(0)
    {
    }
    virtual int seven()
    {
        return 7;
    }
};
constinit Shape shapes[5000];
Shape *volatile last_shape = &shapes[4999];

int main()
{
    return table[0].uses.value + table[(1 << 18) - 1].key.value +
           grid[599][499].uses.value + cells[1][7].value +
           (members[4999].pointer != nullptr) + (last_shape->seven() - 7);
}
