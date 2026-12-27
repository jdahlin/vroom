/* rust-run-needs: newer */
/* rust-run-edition: 2024 */
/* What a macro is given of a comment that documents, and fragments that are
   only written out. */
#![feature(macro_guard_matcher)]
macro_rules! text { ($($t:tt)*) => { stringify!($($t)*) }; }
macro_rules! attributes { ($(#[$m:meta])* $name:ident) => { [$(stringify!($m)),*] }; }
macro_rules! guard { ($g:guard) => { stringify!($g) }; }
macro_rules! older { ($e:expr_2021) => { "value" }; ($($t:tt)*) => { "tokens" }; }
macro_rules! newer { ($e:expr) => { "value" }; ($($t:tt)*) => { "tokens" }; }
macro_rules! alternatives { ($p:pat) => { 1 }; ($($p:pat_param)|+) => { 2 }; }

fn main() {
    println!("{:?}", attributes! {
        /// One "quoted" line
        /** and a block */
        #[inline]
        name
    });
    println!("{}", text!(~ a ~b r#fn 'r));
    println!("{} | {}", guard!(if true), guard!(if let Some(x) = y && x == 1));
    println!("{} {}", older!(_), newer!(_));
    println!("{} {}", older!(const { 1 }), newer!(const { 1 }));
    println!("{}", alternatives!(1 | 2));
}
