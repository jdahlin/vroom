/* [temp.friend], [class.friend]/6: a friend function template defined in its class and redeclared by another friend
   declaration keeps its definition in the class's scope (a private static member is named in the body) */
class K {
    static int secret() { return 7; }
    template <class T> friend int peek(T) { return secret(); }
    template <class T> friend int peek(T);
};
template <class T> int peek(T);
int main() { return peek(1) == 7 ? 0 : 1; }
