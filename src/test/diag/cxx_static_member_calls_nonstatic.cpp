/* [over.call.func]/3: a non-static member function called in the
   declaration of a static member function, without an object */
struct S {
    int f(int);
    static auto a() -> decltype(f(1));
};
