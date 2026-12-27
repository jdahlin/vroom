/* sema2-call-of-converted-parameter.cpp's definitions */
template <class T> struct View {
    T *first;
    int size;
    template <class R> View(R &from) : first(from.begin()), size(from.size())
    {
    }
    View(const View &) = default;
    View &operator=(const View &) = default;
};
int sum(View<int> view)
{
    int total = 0;
    for (int i = 0; i < view.size; i++)
        total += view.first[i];
    return total;
}
