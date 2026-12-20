/* diag-vxx-flags: -std=c++20 -fsema2 */
/* [temp.pre]: template-declarations sema2 analyses: function and variable
   templates, their redeclarations and default template-arguments */
template <class T> int f();
template <typename T, int N = 3> int g()
{
    return 7;
}
template <class T> int f();
template <class> int v = 0;
template <class T, class U = int> int w;
template <class T, class... P> int x;
template <class T, class U> int h();
template <class T, class U = int> int h();
template <class T, class U> int h()
{
    return 0;
}
int main()
{
    return 0;
}
