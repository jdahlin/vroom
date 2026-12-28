// What nothing says the type of, by why it has to be known.
trait Made {
    const N: u32;
    fn made() -> Self;
}
impl Made for u8 {
    const N: u32 = 1;
    fn made() -> u8 {
        1
    }
}
impl Made for u16 {
    const N: u32 = 2;
    fn made() -> u16 {
        2
    }
}

fn bounded<T: Made>() {}
fn unbounded<T>() {}
fn sized<const N: usize>() {}

fn call() {
    bounded();
}
fn call_unbounded() {
    unbounded();
}
fn call_sized() {
    sized();
}
fn call_trait() {
    let _ = Made::made();
}
fn constant() {
    let _ = Made::N;
}
fn receiver() {
    let x;
    x.method();
}
fn main() {}
