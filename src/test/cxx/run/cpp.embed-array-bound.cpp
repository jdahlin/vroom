// #embed (P1967R14 (C++26)) for an array whose bound is not known where it is
// written: [dcl.init.aggr]/5, the elements after the bytes are zero, and the
// bytes never give an array its bound that has one
//% flags -std=c++26

using size_t = decltype(sizeof 0);
extern "C" void *malloc(size_t);
void *operator new[](size_t n) { return malloc(n); }

/* the bytes 0 to 4 and `zeros` zeros */
template <class T> bool is_padded(const T *at, int zeros)
{
    for (int i = 0; i < 5; i++)
        if (at[i] != i)
            return false;
    for (int i = 0; i < zeros; i++)
        if (at[5 + i])
            return false;
    return true;
}

/* (what the stack had there is no zero) */
void fill()
{
    volatile char used[512];
    for (volatile char &c : used)
        c = 0x55;
}

template <int N> bool local()
{
    unsigned char a[N] = {
#embed "embed-bytes.bin" limit(5)
    };
    static_assert(sizeof a == N);
    return is_padded(a, N - 5);
}

template <int N> bool terminated()
{
    char a[N] = {
#embed "embed-bytes.bin" limit(5)
        , 0};
    static_assert(sizeof a == N);
    return is_padded(a, N - 5);
}

template <class T, int N> bool typed()
{
    T a[N] = {
#embed "embed-bytes.bin" limit(5)
    };
    static_assert(sizeof a == N * sizeof(T));
    return is_padded(a, N - 5);
}

template <int N> struct Static {
    static inline const signed char bytes[N] = {
#embed "embed-bytes.bin" limit(5)
    };
};

template <int N> struct Member {
    unsigned char bytes[N] = {
#embed "embed-bytes.bin" limit(5)
    };
    unsigned char after = 7;
};

template <int N> struct Initialized {
    unsigned char bytes[N];
    unsigned char after = 7;
    Initialized()
        : bytes{
#embed "embed-bytes.bin" limit(5)
          }
    {
    }
};

template <int N> constexpr unsigned char variable[N] = {
#embed "embed-bytes.bin" limit(5)
};

template <int N> unsigned char *allocated()
{
    return new unsigned char[N]{
#embed "embed-bytes.bin" limit(5)
    };
}

unsigned char *allocated_of(int n)
{
    return new unsigned char[n]{
#embed "embed-bytes.bin" limit(5)
    };
}

template <class T> int count_of()
{
    T a[] = {
#embed "embed-bytes.bin" limit(5)
    };
    return sizeof a / sizeof(T);
}

/* the bytes are operands of comma operators ([expr.comma]/1): each
   value is discarded */
int statement(int y)
{
    {
#embed "embed-bytes.bin" limit(5)
        , y++;
    }
    {
        y++,
#embed "embed-bytes.bin" limit(5)
            , y++;
    }
    return y;
}

int main()
{
    fill();
    if (!local<5>() || !local<8>() || !local<300>())
        return 1;
    fill();
    if (!terminated<6>() || !terminated<9>())
        return 2;
    fill();
    if (!typed<char, 9>() || !typed<unsigned char, 9>() || !typed<int, 9>())
        return 3;
    if (sizeof Static<9>::bytes != 9 || !is_padded(Static<9>::bytes, 4))
        return 4;
    Member<9> member;
    if (sizeof member != 10 || !is_padded(member.bytes, 4) || member.after != 7)
        return 5;
    Initialized<9> made;
    if (sizeof made != 10 || !is_padded(made.bytes, 4) || made.after != 7)
        return 6;
    if (sizeof variable<9> != 9 || !is_padded(variable<9>, 4))
        return 7;
    if (!is_padded(allocated<9>(), 4) || !is_padded(allocated_of(9), 4))
        return 8;
    if (count_of<char>() != 5 || count_of<int>() != 5)
        return 9;
    if (statement(1) != 4)
        return 10;
    return 0;
}
