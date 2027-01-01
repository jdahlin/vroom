/* Constants by their names alone as arguments: each has its own value */
const A: usize = 3;
const B: usize = 5;
struct Size<const N: usize>;
impl<const N: usize> Size<N> {
    fn get(&self) -> usize {
        N
    }
}
struct Both {
    a: Size<A>,
    b: Size<B>,
}
fn first() -> Size<A> {
    Size
}
fn second() -> Size<B> {
    Size
}
trait Of<const N: usize> {
    fn of(&self) -> usize {
        N * 10
    }
}
impl Of<A> for u8 {}
impl Of<B> for u16 {}

/* ... and one in an impl's header does not become another type's */
trait Has<const N: usize> {
    type T;
}
trait Asks<H, const N: usize> {
    fn f(&self)
    where
        H::T: Sized,
        H: Has<N>;
}
impl<H> Asks<H, A> for u8 {
    fn f(&self)
    where
        H::T: Sized,
        H: Has<A>,
    {
    }
}
struct Inner<const N: usize>([u8; N]);
struct Outer<const N: usize> {
    inner: Inner<N>,
}
impl<const N: usize> Outer<N> {
    fn new(inner: Inner<N>) -> Self {
        Self { inner }
    }
}

fn main() {
    let both = Both { a: Size, b: Size };
    println!("{} {}", both.a.get(), both.b.get());
    println!("{} {}", first().get(), second().get());
    println!("{} {}", 0u8.of(), 0u16.of());
    println!("{}", Outer::new(Inner([1; 7])).inner.0.len());
}
