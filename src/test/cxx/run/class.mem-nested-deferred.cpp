/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.mem]/6: each class of a nest has default arguments, exception
   specifications, default member initializers and bodies that wait for the
   outermost class's closing brace, and name what is declared after them */
struct Outer {
    int before(int n = late) noexcept(sizeof(Late) == 8)
    {
        return n + inner_value();
    }
    int first = late + 1;
    struct Inner {
        int member(int n = late + 2) noexcept(sizeof(Late) == 1)
        {
            return n + own;
        }
        struct Innermost {
            int deepest(int n = later) noexcept(noexcept(quiet()))
            {
                return n + later;
            }
            static constexpr int later = 100;
            int x = late * 2;
        };
        int own = Innermost::later + 3;
    };
    /* (the outer class's go on after a nested one's) */
    int after(int n = Inner::Innermost::later + late) noexcept(noexcept(quiet()))
    {
        return n + first;
    }
    static int inner_value()
    {
        return Inner().member() + Inner::Innermost().x;
    }
    static void quiet() noexcept;
    struct Late {
        char c[8];
    };
    static constexpr int late = 7;
};

static_assert(noexcept(Outer().before()));
static_assert(!noexcept(Outer::Inner().member()));
static_assert(noexcept(Outer::Inner::Innermost().deepest()));
static_assert(noexcept(Outer().after()));

int main()
{
    if (Outer::Inner().member() != 9 + 103)
        return 1;
    if (Outer().before() != 7 + 112 + 14)
        return 2;
    if (Outer().after() != 107 + 8)
        return 3;
    if (Outer::Inner::Innermost().deepest() != 200)
        return 4;
    return 0;
}
