/* rust-run-needs: core */
/* A function whose `where` does not hold for an object is not in its table; one
   whose does is called as any other. */
struct X;
trait Foo<T> {
    fn no(&self, a: &Option<T>) -> bool
    where
        Option<T>: PartialOrd,
        T: Copy,
    {
        *a < *a
    }
    fn yes(&self, a: Option<T>) -> bool
    where
        Option<T>: PartialOrd,
        T: Copy,
    {
        a < a || a <= a
    }
    fn last(&self) -> i32 {
        7
    }
}
impl Foo<X> for () {}
impl Foo<i32> for () {}

fn main() {
    let x: &dyn Foo<X> = &();
    let y: &dyn Foo<i32> = &();
    assert!(x.last() == 7);
    assert!(y.last() == 7);
    assert!(y.yes(Some(3)));
    assert!(!y.no(&Some(3)));
}
