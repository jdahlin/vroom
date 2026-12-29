/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* Where a call or a panic is that a macro wrote, or that it was given: the first is
   at the macro's call. */
use std::panic::Location;
#[track_caller]
fn at() -> String {
    let l = Location::caller();
    assert_eq!(l.file(), file!());
    format!("{}:{}", l.line(), l.column())
}
macro_rules! writes {
    () => (at());
}
macro_rules! block {
    () => {{ at() }};
}
macro_rules! given {
    ($e:expr) => { $e };
}
macro_rules! divides {
    ($a:expr, $b:expr) => { $a / $b };
}

fn main() {
    println!("{} {} {}", writes!(), block!(), given!(at()));
    let a = writes!();
    let b = given!((at)());
    let c = given!(writes!());
    let d = given!(given!(at()));
    println!("{a} {b} {c} {d}");
    std::panic::set_hook(Box::new(|i| {
        let l = i.location().unwrap();
        println!("{} {}:{}", l.file() == file!(), l.line(), l.column());
    }));
    let z = std::hint::black_box(0);
    let _ = std::panic::catch_unwind(|| divides!(1 + z, z));
    let _ = std::panic::catch_unwind(|| given!(1 / z));
    let _ = std::panic::catch_unwind(|| given!((z + 1) / z) + 1);
    let _ = std::panic::catch_unwind(|| 1 + divides!((z), z));
    let _ = std::panic::catch_unwind(|| given!([1, 2][z + 5]));
    let _ = std::panic::catch_unwind(|| given!(None::<i32>.unwrap()));
}
