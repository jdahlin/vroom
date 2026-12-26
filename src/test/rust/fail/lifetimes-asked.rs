/* What a path, a bound, a cast or an async function asks of the lifetimes */
/* rust-fail-flags: --edition=2021 */
struct A<'a>(&'a ());
impl A<'static> {
    const N: i32 = 10;
}
fn constant<'a>() -> i32 { A::<'a>::N }

trait Holds<'a> {
    const C: &'a u32;
}
impl<'a, T> Holds<'a> for T {
    const C: &'a u32 = &22;
}
fn of_trait<'a>() -> &'static u32 { <() as Holds<'a>>::C }
fn of_parameter<'a, T: Holds<'a>>() -> &'static u32 { T::C }
fn matched<'a>(x: &'static u32) {
    match x {
        <() as Holds<'a>>::C => {}
        &_ => {}
    }
}

trait Root {}
trait Leaf {}
impl<T: Leaf> Root for T {}
impl<T> Leaf for &'static T {}
fn needs_root<T: Root>(_x: T) {}
fn proven<'a>(a: &'a ()) { needs_root(a); }

trait Takes<X> {}
fn takes_any<T: for<'a> Takes<&'a isize>>() {}
struct Any;
impl<'a> Takes<&'a isize> for Any {}
struct Fixed;
impl Takes<&'static isize> for Fixed {}
fn general() { takes_any::<Any>(); takes_any::<Fixed>(); }

fn led<'a, 'b>(x: &&'a i32) -> *const &'b i32 { x }
fn element<'a, 'b>(x: &'a i32) -> *const &'b i32 {
    let y = &[x; 3] as *const &i32;
    y
}
fn compared<'a, 'b>(x: *mut &'a i32, y: *mut &'b i32) -> bool { x == y }
fn pointer<'a, 'b>() -> fn(&'a u32, &'b u32) -> &'a u32 {
    let g: fn(_, _) -> _ = |_x, y| y;
    g
}
fn same(x: &u32) -> &u32 { x }
fn each_its_own<'a, 'b>(x: &'a u32, y: &'b u32) -> (&'a u32, &'b u32) {
    let f: fn(&u32) -> &u32 = same;
    (f(x), f(y))
}

impl A<'_> {
    async fn of_self(&self, x: &u32) -> &u32 { x }
    async fn right(&self, x: &u32) -> &() { self.0 }
}
fn main() {}
