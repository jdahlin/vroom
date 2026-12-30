/* the same twice: options-by-crate.rs gives each its own options */
pub fn next(at: &mut u8) -> u8 {
    *at += 1;
    *at
}

pub fn has_assertions() -> bool {
    let mut is_run = false;
    debug_assert!({
        is_run = true;
        true
    });
    is_run && cfg!(debug_assertions)
}

/* made where it is used */
pub fn sum<T: std::iter::Sum<T> + Copy>(all: &[T]) -> T {
    all.iter().copied().sum()
}

/* its own addition is this crate's */
pub fn add_one<T: Into<u8>>(to: T) -> u8 {
    let n: u8 = to.into();
    n + std::hint::black_box(1)
}

pub fn total(all: &[u8]) -> u8 {
    sum(all)
}

pub fn by_closure(all: &[u8]) -> u8 {
    all.iter().fold(0, |x, y| x + y)
}

pub fn adder(n: u8) -> impl Fn(u8) -> u8 {
    move |to| to + n
}

pub fn file() -> &'static str {
    file!()
}

#[macro_export]
macro_rules! named {
    () => {
        file!()
    };
}
