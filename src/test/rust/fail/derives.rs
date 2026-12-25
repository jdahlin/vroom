/* What a derive needs of its type and of the fields */
mod ordering_derives {
    struct N;
    #[derive(PartialEq, PartialOrd)]
    struct A(N);
    #[derive(PartialEq, Eq, PartialOrd, Ord)]
    struct B(f32);
    #[derive(PartialOrd)]
    struct C(i32);
    #[derive(PartialEq, Ord)]
    struct D(i32);
    pub fn main() { let a = A(N) < A(N); }
}
fn main() {}
