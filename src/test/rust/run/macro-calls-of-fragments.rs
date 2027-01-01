/* What a macro was given stands where its body names it: a statement needs no
   `;` behind it, a path may be the name of a macro that is called, and an
   attribute's value may be a call of $crate's. */
/* rust-run-edition: 2021 */
/* rust-run-needs: newer std */
#[macro_export]
macro_rules! text {
    () => {
        "text"
    };
}
macro_rules! twice {
    ($s:stmt) => {
        $s twice!();
    };
    () => {
        COUNT.with(|c| c.set(c.get() + 1));
    };
}
macro_rules! shows {
    ($s:stmt; $e:expr) => {
        $s println!("{}", $e);
    };
}
macro_rules! documented {
    ($i:item) => {
        #[doc = $crate::text!()]
        #[rust_analyzer::completions(ignore_flyimport)]
        $i
    };
}
mod when {
    macro_rules! yes {
        (if {$($a:tt)*} else {$($b:tt)*}) => { $($a)* };
    }
    macro_rules! no {
        (if {$($a:tt)*} else {$($b:tt)*}) => { $($b)* };
    }
    pub(crate) use {no, yes};
}
macro_rules! pick {
    ($c:path => {$($a:tt)*} else {$($b:tt)*}) => {
        $c! { if {$($a)*} else {$($b)*} }
    };
}
thread_local!(static COUNT: std::cell::Cell<u32> = const { std::cell::Cell::new(0) });

pick! { crate::when::yes => { fn f() -> u32 { 1 } } else { fn f() -> u32 { 2 } } }
struct S;
impl S {
    pick! { crate::when::no => { fn g() -> u32 { 3 } } else { fn g() -> u32 { 4 } } }
}
documented! {
    fn h() -> u32 {
        5
    }
}

fn main() {
    let mut a = 1;
    twice!(a += 1);
    twice!(println!("a statement"));
    twice!(if a > 1 { a *= 7 });
    shows!(let b = a * 2; b);
    pick! { crate::when::yes => { println!("{} {} {}", f(), S::g(), h()) } else { } }
    println!("{} {}", a, COUNT.with(|c| c.get()));
}
