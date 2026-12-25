trait A {}
struct S<T>(T);
type Before<T> where T: A = S<T>;
type After<T> = S<T> where T: A;
fn main() {}
