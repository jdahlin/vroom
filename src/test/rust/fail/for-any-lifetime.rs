/* rust-fail-flags: --edition=2021 */
/* what is written for<'a> is so for each 'a: as a fn pointer, as a bound and as a
   dyn A */
#![allow(unused)]

fn some<'a>() -> fn(&'a u8) {
    loop {}
}
fn pointers(of_static: fn(&'static u8)) {
    let a: for<'a> fn(&'a u8) = of_static;
    let b: for<'a> fn(&'a u8) = some();
}
struct Changes<'a>(*mut &'a u8);
fn both(f: for<'a> fn(Changes<'a>, Changes<'a>)) {
    let c: for<'a, 'b> fn(Changes<'a>, Changes<'b>) = f;
}
fn named<'a>(f: fn(Changes<'a>)) -> for<'b> fn(Changes<'b>) {
    f
}

trait Pair<'a, 'b> {}
fn objects<'x>(a: &dyn for<'a> Pair<'a, 'a>) {
    let b: &dyn for<'a, 'b> Pair<'a, 'b> = a;
}

trait Of<X> {}
struct Same;
impl<'a> Of<(&'a u8, &'a u8)> for Same {}
fn takes_same<T: for<'a> Of<(&'a u8, &'a u8)>>() {}
fn takes_each<T: for<'a, 'b> Of<(&'a u8, &'b u8)>>() {}
fn bounds() {
    takes_same::<Same>();
    takes_each::<Same>();
}

trait Shown {}
impl Shown for &'static u8 {}
fn shows<T>(x: &T)
where
    for<'a> &'a T: Shown,
{
}
impl<A> Shown for fn(A) {}
fn is_shown<T: Shown>() {}
fn types() {
    shows(&1u8);
    is_shown::<fn(u8)>();
    is_shown::<fn(&u8)>();
}

fn calls(f: impl Fn(&u8)) {}
fn gives<F: Fn(&u8) -> T, T>(f: F) {}
fn same(x: &u8) -> &u8 {
    x
}
fn closures() {
    calls(|_| ());
    let f = |_| ();
    calls(f);
    gives::<_, &u8>(same);
}

trait Get {}
fn has_get<T: Get>() {}
fn given<'min, 'max: 'min, T: 'max>()
where
    &'max T: Get,
{
    has_get::<&'min T>();
}
fn main() {}
