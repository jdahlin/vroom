// a bound the argument does not meet
trait Named {}
struct A;
fn takes<T: Named>(x: T) {}
fn main() {
    takes(A);
    println!("{:?}", A);
    let same = A == A;
}
