/* A function that returns an `impl A`, passed by its name: what the instance
made for it is given is of the type behind that. */

trait Show {
    fn number(&self) -> u8;
}

impl Show for u8 {
    fn number(&self) -> u8 {
        *self
    }
}

struct Mapped<F>(F);

trait Go {
    type Out;
    fn go(&mut self) -> Self::Out;
}

impl<B, F: FnMut(u8) -> B> Go for Mapped<F> {
    type Out = B;
    fn go(&mut self) -> B {
        (self.0)(3)
    }
}

trait Same<T> {
    fn same(&mut self) -> T;
}

/* (found by what G gives) */
impl<T, G: Go<Out = T>> Same<T> for G {
    fn same(&mut self) -> T {
        self.go()
    }
}

fn shown(x: u8) -> impl Show {
    x + 1
}

fn plain(x: u8) -> u8 {
    x + 2
}

fn adder(n: u8) -> impl Fn(u8) -> u8 {
    move |x| x + n
}

fn passes_on(x: u8) -> impl Show {
    run(Mapped(shown)).number() + x
}

fn run<G: Go>(mut g: G) -> G::Out {
    Same::<G::Out>::same(&mut g)
}

fn main() {
    assert!(run(Mapped(plain)) == 5);
    assert!(run(Mapped(shown)).number() == 4);
    assert!(run(Mapped(|x| shown(x))).number() == 4);
    assert!(run(Mapped(passes_on)).number() == 7);
    assert!(run(Mapped(adder))(4) == 7);
}
