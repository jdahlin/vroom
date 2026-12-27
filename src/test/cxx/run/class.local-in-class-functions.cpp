/* [class.local]: a class defined in the body of a conversion function or of a
   friend defined in a class is the function's, not the surrounding class's:
   its members are emitted, and two functions can each have one of the name.
   The function still has the class's access */

struct Number {
    operator int()
    {
        struct Local {
            static int twice(int n) { return 2 * n; }
            int plus(int n) { return value + n; }
            int value = 1;
        };
        return Local::twice(secret) + Local().plus(4);
    }
    operator long()
    {
        struct Local {
            static long half(long n) { return n / 2; }
        };
        return Local::half(secret);
    }
    friend int first(Number number)
    {
        struct Local {
            static int plus_one(int n) { return n + 1; }
        };
        return Local::plus_one(number.secret);
    }
    friend int second(Number number)
    {
        struct Local {
            static int plus_two(int n) { return n + 2; }
        };
        return Local::plus_two(number.secret);
    }

  private:
    static constexpr int secret = 10;
};

template <class T> struct Holder {
    T held;
    operator T()
    {
        struct Local {
            static T same(T t) { return t; }
        };
        return Local::same(held);
    }
    friend T taken(Holder holder)
    {
        struct Local {
            static T next(T t) { return t + 1; }
        };
        return Local::next(holder.held);
    }
};

int main()
{
    Number number;
    if (static_cast<int>(number) != 25)
        return 1;
    if (static_cast<long>(number) != 5)
        return 2;
    if (first(number) != 11 || second(number) != 12)
        return 3;
    Holder<int> holder{7};
    if (static_cast<int>(holder) != 7 || taken(holder) != 8)
        return 4;
    return 0;
}
