/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.explicit]/4: explicit instantiations of members named by
   qualified-ids, of a specialization by an alias of it too */
template<class C> struct Stream {
    int add(int x);
    template<class T> int insert(T x) { return int(x) + 1; }
};
template<class C> int Stream<C>::add(int x) { return x + 2; }
typedef Stream<char> CharStream;
template int CharStream::add(int);
template int CharStream::insert(long);
extern template int CharStream::insert(int);
int main() {
    CharStream s;
    return s.add(1) == 3 && s.insert(2L) == 3 ? 0 : 1;
}
