/* [over.match.list]/1: an omitted base is copy-list-initialized */
/* diag-flags: -std=c++17 */
/* diag-differs: clang words it "chosen constructor is explicit in
   copy-initialization" */
struct A {
    explicit A() = default;
    A &operator=(const A &);
};
struct B : A {};
B b{};
