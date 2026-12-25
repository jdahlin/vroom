/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-call-of-converted-parameter-other.cpp */
/* [abi:calls] a call of a function of another unit whose class parameter
   only the choice of its converting constructor completes, a specialization with its
   own copy members */
template <class T> struct View {
    T *first;
    int size;
    template <class R> View(R &from) : first(from.begin()), size(from.size())
    {
    }
    View(const View &) = default;
    View &operator=(const View &) = default;
};
struct Numbers {
    int values[3] = {1, 2, 3};
    int *begin()
    {
        return values;
    }
    int size() const
    {
        return 3;
    }
};
int sum(View<int> view);

int main()
{
    Numbers numbers;
    return sum(numbers) != 6;
}
