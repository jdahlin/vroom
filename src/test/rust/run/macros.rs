// macro_rules!: fragments, repetitions, hygiene, macros in every place a
// call may stand, their scope, and the token macros

macro_rules! square { ($e:expr) => { $e * $e }; }

// rules are tried in order; tokens that are no fragment
macro_rules! calc {
    (add $a:expr, $b:expr) => { $a + $b };
    (sub $a:expr, $b:expr) => { $a - $b };
    ($a:literal => $b:ident) => { $a * $b };
    () => { -1 };
}

macro_rules! max {
    ($x:expr) => { $x };
    ($x:expr, $($rest:expr),+ $(,)?) => {{
        let a = $x;
        let b = max!($($rest),+);
        if a > b { a } else { b }
    }};
}

macro_rules! count {
    () => { 0usize };
    ($head:tt $($tail:tt)*) => { 1usize + count!($($tail)*) };
}

// items, a struct's fields, an impl's functions
macro_rules! record {
    ($(#[$m:meta])* $v:vis struct $name:ident { $($f:ident : $t:ty = $d:expr),* $(,)? }) => {
        $(#[$m])* $v struct $name { $($f: $t),* }
        impl $name {
            $v fn new() -> Self { $name { $($f: $d),* } }
            $( $v fn $f(&self) -> $t { self.$f } )*
            fn fields() -> usize { count!($($f)*) }
        }
    };
}
record! {
    #[derive(Debug, Clone, Copy)]
    pub struct Settings { width: u32 = 80, height: u32 = 24, ratio: f64 = 1.5, }
}

trait Name { fn name() -> &'static str; fn bits() -> u32; }
macro_rules! names {
    ($($t:ty : $bits:literal),* $(,)?) => {
        $( impl Name for $t {
            fn name() -> &'static str { stringify!($t) }
            fn bits() -> u32 { $bits }
        } )*
    };
}
names! { u8: 8, i32: 32, bool: 1 }

macro_rules! methods {
    ($($name:ident = $value:expr;)*) => { $( fn $name(&self) -> i32 { $value + self.0 } )* };
}
struct Wrapped(i32);
impl Wrapped {
    methods! { one = 1; two = 2; }
    methods!(three = 3;);
}
macro_rules! methods_of_trait { ($n:ident) => { fn $n(&self) -> u32; }; }
trait Shape { methods_of_trait!(sides); fn twice(&self) -> u32 { self.sides() * 2 } }
impl Shape for Wrapped { fn sides(&self) -> u32 { 4 } }

// types and patterns
macro_rules! pair { ($t:ty) => { ($t, $t) }; }
macro_rules! small { () => { 0..=9 }; ($p:pat) => { Some($p) }; }
fn swap(p: pair!(i32)) -> pair![i32] { (p.1, p.0) }
fn kind(n: Option<i32>) -> &'static str {
    match n {
        small!(small!()) => "small",
        small!(10 | 20) => "round",
        Some(_) => "big",
        None => "none",
    }
}

// nested repetitions, and a separator that is a token of its own
macro_rules! table {
    ($($row:ident : [$($cell:expr),*]);* $(;)?) => {
        $( let $row = [$($cell),*]; let mut sum = 0; for c in $row { sum += c; }
           println!("{} {} {}", stringify!($row), $row.len(), sum); )*
    };
}
macro_rules! arrows { ($first:ident $(=> $next:ident)*) => { concat!(stringify!($first) $(, ">", stringify!($next))*) }; }

// macros that define macros
macro_rules! make_adder {
    ($name:ident, $by:expr) => { macro_rules! $name { ($x:expr) => { $x + $by }; } };
}
make_adder!(add_five, 5);

// hygiene: what a macro names is not the caller's, except what it is given
macro_rules! using_a { ($e:expr) => {{ let a = 42; $e + a }}; }
macro_rules! declare { ($n:ident, $v:expr) => { let hidden = $v; let mut $n = hidden * 2; $n += 1; }; }
macro_rules! breaks_out { ($e:expr) => { 'a: loop { loop { if $e { break 'a; } break; } break; } }; }
macro_rules! labelled { ($l:lifetime, $b:block) => { $l: loop { $b } }; }

macro_rules! op { ($a:expr, $o:tt, $b:expr) => { $a $o $b }; }
macro_rules! make { ($t:ident, $($f:ident $v:expr),*) => { $t { $($f: $v),* } }; }
macro_rules! run { ($($s:stmt;)*) => { $($s;)* }; }
macro_rules! function { ($(#[$m:meta])* fn $n:ident($($p:ident: $t:ty),*) $(-> $r:ty)? $b:block) => { fn $n($($p: $t),*) $(-> $r)? $b }; }
function! { fn sum3(a: i32, b: i32, c: i32) -> i32 { a + b + c } }
function! { fn hello() { println!("hello"); } }
macro_rules! item { ($($i:item)*) => { $($i)* }; }
item! { const LIMIT: i32 = 7; fn limit() -> i32 { LIMIT } #[derive(Debug)] enum Way { Up, Down } }

#[macro_use]
mod inner {
    macro_rules! from_inner { () => { $crate::inner::value() }; }
    #[macro_export]
    macro_rules! exported { ($e:expr) => { $crate::inner::value() + $e }; }
    pub fn value() -> i32 { 100 }
    macro_rules! doubled { ($e:expr) => { ($e) * 2 }; }
    pub(crate) use doubled;
    pub(crate) use doubled as twice;
}
mod other {
    use crate::inner::twice;
    use crate::late;
    pub fn both() -> i32 { twice!(4) + crate::inner::doubled!(1 + 1) + late!() + crate::late!() }
}

macro_rules! shadowed { () => { 1 }; }
fn first() -> i32 { shadowed!() }
macro_rules! shadowed { () => { 2 }; }

fn sevens() -> i32 {
    let x = 7;
    macro_rules! x_here { () => { x }; }
    let x = 100;
    macro_rules! shadowed { () => { x_here!() + x }; }
    shadowed!()
}

fn main() {
    println!("{} {}", square!(2 + 3), square!(1) + 1);
    let n = 6;
    println!("{} {} {} {}", calc!(add 1, 2), calc!(sub 1, 2) * 2, calc!(7 => n), calc!());
    println!("{} {}", max!(3), max!(1, 9, 4,));
    println!("{}", count!(a b (c d) [e] , ;));
    let s = Settings::new();
    println!("{:?} {} {} {} {}", s, s.width(), s.height(), s.ratio(), Settings::fields());
    println!("{} {} {}", u8::name(), <i32>::name(), bool::bits() + i32::bits());
    let w = Wrapped(10);
    println!("{} {} {} {}", w.one(), w.two(), w.three(), w.twice());
    let p = swap((1, 2));
    println!("{} {}", p.0, p.1);
    println!("{} {} {} {}", kind(Some(5)), kind(Some(20)), kind(Some(21)), kind(None));
    table! { odd: [1, 3, 5]; even: [2, 4]; }
    println!("{}", arrows!(a => b => c));
    println!("{}", add_five!(3) * 2);
    let a = 1;
    println!("{}", using_a!(a * 10));
    declare!(total, a + 2);
    total += 1;
    println!("{total}");
    let mut rounds = 0;
    'a: loop {
        rounds += 1;
        breaks_out!(rounds > 0);
        if rounds == 3 { break 'a; }
    }
    println!("{rounds}");
    labelled!('done, { rounds += 1; if rounds > 5 { break 'done; } });
    println!("{}", rounds);
    println!("{} {} {}", op!(1 + 1, *, 3), op!(7, >>, 1), op!(1, <, 2));
    let made = make!(Settings, width 1, height 2, ratio 0.5);
    println!("{}", made.height);
    run! { let q = 3; println!("{}", q); let r = q + 1; println!("{r}"); }
    println!("{}", sum3(1, 2, 3));
    hello();
    println!("{} {:?} {:?}", limit(), Way::Up, Way::Down);
    println!("{} {} {}", from_inner!(), exported!(1), crate::exported!(2));
    println!("{} {} {} {}", other::both(), first(), shadowed!(), sevens());
    println!("{}", stringify!(a + b, "x\n" [1 , 2]));
    println!(concat!("{}", " and ", 1, 2.5, true, 'c', -3), "text");
    println!("{} {}", line!(), column!());
    assert!(square!(2) == 4);
    debug_assert_eq!(square!(3), 9);
    std::println!("{}", core::matches!(Some(3), small!(3)));
    if square!(2) > 3 { println!("block") }
    max!(1, 2)
        ;
    println!("{}", { declare!(z, 2); z });
}
#[macro_export]
macro_rules! late { () => { 1000 }; }
