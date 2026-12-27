/* Auto traits have nothing of their own. */
#![feature(auto_traits)]

auto trait Generic<T> {}
auto trait Borrowed<'a> {}
auto trait Above: Copy {}
auto trait Where
where
    Self: 'static + Copy,
{
}
auto trait Items {
    type A;
    fn f() {}
}
auto trait All<T>: Copy {
    fn f();
}
auto trait Good {}

/* what a bound may not say without negative_bounds */
fn negative<T: !Copy + Clone>(_: T) {}

fn main() {}
