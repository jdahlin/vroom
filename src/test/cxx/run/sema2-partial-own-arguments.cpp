/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.class.spec]: partial specializations naming the parameters in
   order that still specialize: one argument of a pack, and constraints */
template<class... T> struct First { static int of() { return 0; } };
template<class T> struct First<T> { static int of() { return int(sizeof(T)); } };
template<class T> struct Small { static int of() { return 1; } };
template<class T> requires (sizeof(T) == 1) struct Small<T> {
    static int of() { return 2; }
};
int main() {
    return First<>::of() == 0 && First<char>::of() == 1 &&
                   Small<char>::of() == 2 && Small<int>::of() == 1
               ? 0 : 1;
}
