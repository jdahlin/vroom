/* the types that a body writes, and those of the values it makes, have what
   their bounds ask for */
trait Foo { fn z() -> Self; }
impl Foo for u8 { fn z() -> u8 { 1 } }
struct S<T: Foo>(T);
struct N<T: Foo> { x: Option<T> }
impl<T: Foo> S<T> { fn new() -> Self { S(T::z()) } }
enum E<T: Foo> { A, B(T) }
fn a() { let x: S<i32>; }
fn b() { let x: Option<S<_>> = Some(S(1u8)); }
fn c() { let y = N { x: Some(1i32) }; }
fn d() { let y = E::B(1i32); }
fn e() { let y = |x: [S<i32>; 2]| 1; }
fn g() { let y = E::<u32>::A; }
fn h() { let y: N<_> = N { x: None::<i64> }; }
fn main() { b(); }
