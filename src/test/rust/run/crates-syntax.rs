/* rust-run-needs: newer */
/* rust-run-edition: 2021 */
// Macros, derives and assignments as crates of crates.io write them.
#![allow(dead_code, unused)]
mod derived_by_fragment {
    macro_rules! k { ($([$d:ty])? $n:ident { $(#[$m:meta])* $v:ident }) => { #[derive(Debug, Clone)] $(#[derive($d)])? enum $n { $(#[$m])* $v } } }
    k!([Default] E { #[default] B });
    macro_rules! p { ($($p:path),*) => { #[derive($($p),*)] struct S(i32); } }
    p!(Clone, core::fmt::Debug);
    pub fn main() {
        println!("{:?} {:?}", E::default().clone(), S(4).clone());
    }
}
mod fragments {
    macro_rules! a { ([$v:vis $s:ident $n:ident $w:vis] $($t:tt)*) => { $v $s $n { $($t)* } $w fn f() -> i32 { 6 } } }
    macro_rules! b { ($v:vis $s:ident $n:ident $($t:tt)*) => { a!{[$v $s $n $v] $($t)*} } }
    b!(struct A x: i32);
    mod m {
        b!(pub(crate) struct B pub x: i32);
    }
    pub fn main() {
        println!("{} {} {}", A { x: f() }.x, m::B { x: 1 }.x, m::f());
    }
}
mod selected {
    pub fn main() {
        let r = cfg_select! { feature = "no" => unsafe { 1 }, _ => unsafe { 2 }, };
        let q = cfg_select! { unix => { 3 } _ => 4 };
        println!("{r} {q}");
        let n = 1;
        println!("{crate} {fn} {self}", crate = if n == 1 { "crate" } else { "crates" }, fn = 2, self = 3);
        println!("{type}", type = 5);
    }
}
mod empty_enum {
    pub enum E {
        #[cfg(no)]
        A,
    }
    impl E {
        fn f(&self) -> i32 {
            #[allow(unused_imports)]
            use self::E::*;
            let n: &str = match *self {
                #[cfg(no)]
                A => "a",
            };
            #[allow(unreachable_code)]
            {
                n.len() as i32
            }
        }
    }
    pub fn main() {
        let x: Option<E> = None;
        if let Some(e) = &x {
            println!("{}", e.f());
        }
        println!("none");
    }
}
mod underscore {
    struct A(i32);
    fn a() -> A {
        let c;
        c = A(3);
        _ = c;
        c
    }
    fn b() -> A {
        let c;
        match Some(A(4)) {
            Some(x) => {
                c = x;
                _ = c;
            }
            None => return A(0),
        }
        c
    }
    pub fn main() {
        println!("{} {}", a().0, b().0);
        let v = (A(1), A(2));
        (_, _) = v;
        let (_, x) = v;
        println!("{}", x.0 + v.0 .0);
    }
}
mod underscore_drops {
    struct D(&'static str);
    impl Drop for D {
        fn drop(&mut self) {
            println!("drop {}", self.0);
        }
    }
    fn m() -> D {
        D("made")
    }
    pub fn main() {
        let d = D("kept");
        _ = d;
        println!("1");
        _ = m();
        println!("2");
        _ = &m();
        println!("3");
        (_ = m(), println!("4"));
        let mut x = 1;
        _ = {
            x += 1;
            x
        };
        match _ = d {
            () => println!("5 {x}"),
        }
        _ = d.0;
    }
}
mod left_out_macros {
    macro_rules! log { ($($t:tt)*) => { #[cfg(no)] { $($t)* } } }
    macro_rules! warn { ($($t:tt)*) => { log!(log::warn!($($t)*)) } }
    fn a(x: Result<i32, i32>) {
        match x {
            Ok(_) => {}
            Err(_e) => {
                warn!("bad {}", _e)
            }
        }
    }
    fn b(x: bool) {
        if x {
            log!(1)
        }
    }
    fn c() {
        warn!("x");
    }
    fn d(x: bool) {
        if x {
            warn!(1)
        } else {
            warn! {2}
        }
    }
    pub fn main() {
        a(Err(1));
        b(true);
        c();
        d(false);
        println!("ok");
    }
}
mod left_out_derives {
    #[cfg(no)]
    #[derive(nowhere::Format)]
    pub struct D<'a>(pub nowhere::F<'a>);
    #[derive(Clone)]
    #[cfg(no)]
    #[derive(nowhere::Format)]
    pub struct E;
    pub fn main() {}
}
fn main() {
    println!("derived_by_fragment");
    derived_by_fragment::main();
    println!("fragments");
    fragments::main();
    println!("selected");
    selected::main();
    println!("empty_enum");
    empty_enum::main();
    println!("underscore");
    underscore::main();
    println!("underscore_drops");
    underscore_drops::main();
    println!("left_out_macros");
    left_out_macros::main();
    println!("left_out_derives");
    left_out_derives::main();
}
