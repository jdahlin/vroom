// [temp.deduct.conv]/6: the deduced A may be less cv-qualified than A
template <typename T, int N> using Arr = T[N];
int data[3] = {1, 2, 3};
struct C {
    template <int N> operator Arr<int, N> &() { return data; }
};
int main()
{
    C c;
    const int(&y)[3] = c;
    return y[2] == 3 ? 0 : 1;
}
