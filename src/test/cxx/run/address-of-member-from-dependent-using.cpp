/* [namespace.udecl]/1, [temp.dep.type]/6: &E::c, c what a using-declaration of a dependent base names,
   as Chromium's adapter of a container adaptor's protected member. */
template<class T> struct queue {
    using container_type = T;
    queue(T from) : c(from) {}
protected:
    T c;
};
template<class A> const typename A::container_type &container(const A &from)
{
    struct exposed : A {
        using A::c;
    };
    return from.*&exposed::c;
}
int main() { return container(queue<int>(4)) - 4; }
