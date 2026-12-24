// a trait that is its own supertrait

trait A: B {}
trait B: A {}

struct S;
impl A for S {}
impl B for S {}

fn main() {}
