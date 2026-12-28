/* A type that nothing says: where it is best written, and what asks for it
   (E0282, E0283, E0284). */
mod sources {
    pub struct Of<T>(Option<T>);
    fn both<A, B>() -> (Of<A>, Of<B>) {
        (Of(None), Of(None))
    }
    fn a_function() {
        let _pair =
            both();
    }
    fn a_variable() {
        let _x = None;
    }
    fn a_result() {
        let _f = || {
            let _ = 1;
            Err(1)
        };
    }
    fn a_parameter() {
        let _f = |_a,
                  b: u8| b;
    }
}
mod questions {
    pub trait Gives<T> {
        fn give(&self) -> T;
        fn take(self);
    }
    pub struct Thing;
    impl Gives<u8> for Thing {
        fn give(&self) -> u8 { 1 }
        fn take(self) {}
    }
    impl Gives<u16> for Thing {
        fn give(&self) -> u16 { 1 }
        fn take(self) {}
    }
    pub struct Around<T>(T);
    pub trait Later<U> {
        fn later(self) -> U;
    }
    impl<T: Gives<U>, U> Later<U> for Around<T> {
        fn later(self) -> U { self.0.give() }
    }
    fn each() {
        Thing.give();
        Thing.take();
    }
    fn through_an_impl() {
        Around(Thing).later();
    }
}
mod constants {
    pub struct Counted<const N: usize>;
    impl<const N: usize> Counted<N> {
        fn new() -> Self { Self }
    }
    fn number<const N: usize>() {}
    fn call() { number(); }
}
mod patterns {
    struct Zeroes;
    impl Into<[u8; 2]> for Zeroes {
        fn into(self) -> [u8; 2] { [0; 2] }
    }
    fn one_that_may_fail() {
        if let [_a, _b] = Zeroes.into() {}
    }
    fn plain() -> u8 {
        let [a, _b] = Zeroes.into();
        a
    }
}
mod pointers {
    fn unknown(p: *const u8) {
        (p as *const _).is_null();
    }
}

fn main() {}
