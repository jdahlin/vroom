/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* rust-run-flags: -Coverflow-checks=on -Cdebug-assertions=off --remap-path-prefix=/=own --extern checking=crates/checking.rs --extern-option checking=-Cdebug-assertions=on --extern-option=checking=--remap-path-prefix=crates=kept --extern careless=crates/careless.rs --extern-option careless=-Coverflow-checks=off --extern-option careless=--remap-path-prefix=crates=lost --extern-option careless=--remap-path-scope=diagnostics */
/* Each crate has options of its own.  What a generic function of the library
   checks is as the crate that uses it says, so that there are two of it. */
use std::hint::black_box;
use std::panic::catch_unwind;

fn show(name: &str, f: impl Fn() -> u8 + std::panic::UnwindSafe) {
    match catch_unwind(f) {
        Ok(n) => println!("{name}: {n}"),
        Err(_) => println!("{name}: panics"),
    }
}

fn main() {
    std::panic::set_hook(Box::new(|_| {}));
    println!("{} {}", checking::has_assertions(), careless::has_assertions());
    println!("{}", cfg!(debug_assertions));
    show("checking next", || checking::next(&mut black_box(255)));
    show("careless next", || careless::next(&mut black_box(255)));
    let all = black_box([200u8, 100]);
    show("checking total", move || checking::total(&all));
    show("careless total", move || careless::total(&all));
    show("own sum", move || all.iter().sum());
    show("checking closure", move || checking::by_closure(&all));
    show("careless closure", move || careless::by_closure(&all));
    show("checking generic", || checking::add_one(black_box(255u8)));
    show("careless generic", || careless::add_one(black_box(255u8)));
    show("checking adder", || checking::adder(1)(black_box(255)));
    show("careless adder", || careless::adder(1)(black_box(255)));
    /* (a macro's is the file of the crate that calls it) */
    for name in [checking::file(), careless::file(), checking::named!(), file!()] {
        println!("{} {}", name.starts_with("kept/"), name.starts_with("own/"));
    }
    println!("{}", careless::file().contains("lost"));
}
