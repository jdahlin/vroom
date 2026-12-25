/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.deduct.type]: a partial specialization's `T const` matches no
   reference type */
template <class Tag, class Op, class... A> constexpr int chosen = 0;
struct Tag {};
template <class T = void> struct Less {};
template <class G, class Op, class... A>
constexpr int chosen<G, Op const, A...> = 1;
template <class G, class Op, class... A>
constexpr int chosen<G, Op &, A...> = 2;
template <class G, class Op, class... A>
constexpr int chosen<G, Op &&, A...> = 3;

struct Compare {};

int main()
{
    return chosen<Tag, Compare &, int> != 2 ||
           chosen<Tag, Compare const &, int> != 2 ||
           chosen<Tag, Compare &&, int> != 3 ||
           chosen<Tag, Less<> const, int> != 1 ||
           chosen<Tag, Compare, int> != 0;
}
