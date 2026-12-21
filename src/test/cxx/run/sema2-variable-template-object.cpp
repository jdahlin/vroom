/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.inst]/7: a variable template's specialization whose object is used
   is defined, weak, where it is used */
template <class T> int counter;
template <class T> inline int seven = 7;
template <class T> constexpr int three = 3;
template <class T> const int size = sizeof(T);
template <int N> int number = N;
namespace ns
{
template <class T> int nested = 5;
}
static int read(const int *p)
{
    return *p;
}
int main()
{
    counter<int> += 2;
    ++counter<int>;
    counter<char> = 40;
    if (counter<int> != 3 || counter<char> != 40)
        return 1;
    if (seven<int> != 7 || read(&three<long>) != 3)
        return 2;
    if (read(&size<long long>) != 8 || number<9> != 9)
        return 3;
    ns::nested<int>++;
    return ns::nested<int> - 6;
}
