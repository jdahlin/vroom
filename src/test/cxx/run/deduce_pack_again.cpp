/* [temp.deduct.type]/2: a pack deduced from one parameter and again from
   the function parameter pack that expands a pattern around it */
template <class T> struct node {
    int value = 0;
};
template <class... T> struct label {};

struct assembler {
    void bind(int *) {}
    template <class... T> int bind(label<T...> *, node<T> *...phis)
    {
        return (0 + ... + phis->value);
    }
};

int main()
{
    assembler as;
    label<long, char> two;
    node<long> a;
    node<char> b;
    a.value = 3;
    b.value = 4;
    return as.bind(&two, &a, &b) != 7;
}
