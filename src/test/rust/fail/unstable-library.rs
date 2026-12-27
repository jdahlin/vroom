/* What the library has not promised to keep needs its feature */
use core::ops::Coroutine;

struct A;
fn is_one<T: Coroutine>(_x: T) {}
fn by_path<T: std::ops::Coroutine>(_x: T) {}
fn main() {}
