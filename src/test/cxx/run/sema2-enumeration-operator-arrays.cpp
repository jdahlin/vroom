/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [over.match.oper]/3.2: with no operand of class type, a
   candidate's parameters are compared with the enumeration operands alone:
   array operands and references to arrays beside them */
enum E { one = 1 };
int operator+(E e, const int (&values)[3]) { return e + values[2]; }
int operator+(const int (&values)[3], E e) { return values[0] - e; }
int main()
{
    const int values[3] = {5, 6, 7};
    const int *second = &values[one];
    return !(one + values == 8 && values + one == 4 && *second == 6);
}
