/* #[macro_use] extern crate: its macros are known where nothing else has the
   name, before the declaration too; the last such crate wins. */
/* rust-run-edition: 2021 */
/* rust-run-flags: --extern named=crates/named.rs --extern-edition named=2015 --extern macros=crates/macros.rs */
fn before() -> &'static str {
    second!()
}
macro_rules! own {
    () => {
        "the crate's own"
    };
}
#[macro_use]
extern crate macros;
#[macro_use(own, first)]
extern crate named;

mod inner {
    use macros::first;
    pub fn g() -> (&'static str, &'static str) {
        (first!(), own!())
    }
}
mod defined {
    macro_rules! second {
        () => {
            "defined's second"
        };
    }
    pub fn g() -> &'static str {
        second!()
    }
}

fn main() {
    println!("{} {} {}", before(), own!(), first!());
    println!("{} {}", inner::g().0, inner::g().1);
    println!("{} {}", defined::g(), renamed!());
    println!("{}", macros::uses_hidden());
}
