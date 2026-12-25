// supertraits with an associated type of the same name each keep their own, in a
// trait object, in what it is upcast to, and in a bound
trait B { type T; fn b(&self) -> Self::T; }
trait C { type T; fn c(&self) -> Self::T; }
trait A: B<T = u8> + C<T = &'static str> { fn both(&self) -> (<Self as B>::T, <Self as C>::T) { (self.b(), self.c()) } }
struct S;
impl B for S { type T = u8; fn b(&self) -> u8 { 5 } }
impl C for S { type T = &'static str; fn c(&self) -> &'static str { "str" } }
impl A for S {}
trait D: C<T = u64> { type T; fn d(&self) -> <Self as D>::T; }
struct N;
impl C for N { type T = u64; fn c(&self) -> u64 { 1 << 40 } }
impl D for N { type T = char; fn d(&self) -> char { 'd' } }
trait P: B { fn p(&self) {} } trait Q: P + C<T = i64> {}
impl B for N { type T = i8; fn b(&self) -> i8 { -3 } }
trait R: B<T = i8> + C<T = u64> {} impl R for N {}
trait I: Iterator<Item = u16> + E {} trait E { type Item; fn e(&self) -> Self::Item; }
struct It(u16); impl Iterator for It { type Item = u16; fn next(&mut self) -> Option<u16> { self.0 += 1; Some(self.0) } }
impl E for It { type Item = [u64; 2]; fn e(&self) -> [u64; 2] { [1 << 40, 7] } }
trait J: Iterator<Item = u16> + E<Item = [u64; 2]> {} impl J for It {}
fn generic<X: A + ?Sized>(x: &X) -> (u8, &'static str) { (x.b(), x.c()) }
fn main() {
    let d: &dyn A = &S;
    println!("{} {} {:?} {:?}", d.b(), d.c(), d.both(), generic(d));
    let c: &dyn C<T = &'static str> = d; let b: &dyn B<T = u8> = d;
    println!("{} {}", b.b(), c.c());
    let d: &dyn D<T = char> = &N; let c: &dyn C<T = u64> = d;
    println!("{} {} {}", d.d(), d.c(), c.c());
    let r: &dyn R = &N; println!("{} {}", r.b(), r.c());
    println!("{:?} {}", far(&N), near(&N));
    let j: &mut dyn J = &mut It(3); println!("{:?} {:?} {:?}", j.next(), j.e(), Iterator::next(j));
}
trait F: C { type T; fn f(&self) -> <Self as F>::T; }
impl F for N { type T = char; fn f(&self) -> char { 'f' } }
fn far<X: F<T = char>>(x: &X) -> (char, <X as F>::T) { (x.f(), x.f()) }
fn near<X: F<T = char>>(x: &X) -> <X as C>::T { x.c() }
