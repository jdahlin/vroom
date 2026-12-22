/* [expr.ass]/3: a pointer assigned an object of a class, by its conversion
   function; [expr.prim.lambda.closure]/7: a closure object's */
int global = 3;
struct Pointer {
    operator int *() const
    {
        return &global;
    }
};

int main()
{
    Pointer object;
    int *p = nullptr;
    p = object;
    int sum = *p;
    p = Pointer();
    sum += *p;
    auto next = [](int x) { return x + 1; };
    auto twice = [](auto x) { return x * 2; };
    int (*f)(int) = nullptr;
    f = next;
    sum += f(1);
    f = twice;
    sum += f(5);
    return sum != 18;
}
