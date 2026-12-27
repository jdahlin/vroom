// questions that have no end: rustc ends the item with the first one
trait Next {
    type Next;
}
struct One;
impl Next for One {
    type Next = <One as Next>::Next;
}

trait Pair {
    type A;
    type B;
}
impl Pair for One {
    type A = Option<Self::B>;
    type B = Option<<One as Pair>::A>;
}

struct Larger<T>(T);
trait Grows {}
impl<T> Grows for T where Larger<T>: Grows {}

/* the type is the bound's: no circle */
trait Given {
    type Output;
}
impl<T> Given for T
where
    T: Given,
{
    type Output = <T as Given>::Output;
}

fn main() {}
