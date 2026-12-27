// self in only one of a trait's function and an impl's.
trait Has {
    fn with(&self);
    fn with_mutable(&mut self);
    fn without();
}

struct A;

impl Has for A {
    fn with() {}
    fn with_mutable() {}
    fn without(&self) {}
}

fn main() {}
