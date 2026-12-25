// a macro of the library that leaves the function, and NaN padded with zeros
fn never() -> u32 { println!("{}", return 7) }
fn never2() -> u32 { eprint!("{}", return 8) }
trait C<X> { type T; fn c(&self) -> Self::T; }
trait X: C<u8, T = u8> + C<u16, T = u64> { fn all(&self) -> (u8, u64) { (<Self as C<u8>>::c(self), <Self as C<u16>>::c(self)) } }
struct S; impl C<u8> for S { type T = u8; fn c(&self) -> u8 { 1 } } impl C<u16> for S { type T = u64; fn c(&self) -> u64 { 1 << 40 } } impl X for S {}
fn main() {
    println!("[{:06}] [{:+06}] [{:+}] [{:<6}] [{:06}]", f64::NAN, f64::NAN, f64::NAN, f64::NAN, -f64::INFINITY);
    println!("{} {}", never(), never2());
    let x: &dyn X = &S; println!("{:?} {}", x.all(), <dyn X as C<u8>>::c(x));
    let () = println!("x"); let u = match 1 { 1 => println!("a"), _ => print!("b") }; println!("{:?}", u);
}
