// [expr.eq]/3.2: two pointers to one automatic variable are equal, also where an if statement's condition is evaluated
// as a constant ([stmt.if]).

struct Pair {
    int first, second;
};

int main() {
    int number = 1;
    int other = 2;
    Pair pair = {1, 2};
    int array[2] = {1, 2};
    if (&number != &number)
        return 1;
    if (&(int &)number != &number)
        return 2;
    if (&pair != &pair)
        return 3;
    if (&pair.second != &pair.second)
        return 4;
    if (&array != &array)
        return 5;
    if (&number == &other)
        return 6;
    if (&number == &number)
        return 0;
    return 7;
}
