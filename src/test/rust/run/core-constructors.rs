/* rust-run-needs: core */
#[derive(Debug, Clone, Copy, PartialEq)]
struct Metres(f64);
#[derive(Debug)]
struct Pair<A, B>(A, B);
#[derive(Debug)]
enum Shape { Round(i32), Box(i32, i32) }
impl Shape { fn all() -> [fn(i32) -> Shape; 1] { [Self::Round] } }
fn apply<A, B, F: Fn(A, B) -> R, R>(f: F, a: A, b: B) -> R { f(a, b) }
const WRAP: fn(i32) -> Option<i32> = Some;
struct Holder<T>(T);
impl<T> Holder<T> { fn make(x: T) -> Self { let f = Self; f(x) } }
fn main() {
    println!("{:?}", Some(5).map(Some));
    println!("{:?}", Some(2.5).map(Metres));
    println!("{:?} {:?}", apply(Pair, 1, "x"), apply(Shape::Box, 3, 4));
    let f: fn(i32) -> Shape = Shape::Round;
    println!("{:?} {:?} {:?}", f(3), Shape::all()[0](9), WRAP(1));
    let r: Result<i32, String_> = Err(3).map_err(String_);
    println!("{:?} {}", r, Holder::make(4).0);
    let g = Ok::<i32, u8>;
    println!("{:?} {:?}", g(1), g(2));
    let (a, b) = (Metres, 1);
    println!("{:?} {}", a(2.0), b);
}
#[derive(Debug)]
struct String_(i32);
