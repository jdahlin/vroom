/* what one macro hands on to another, and repetitions inside delimiters */
#![recursion_limit = "256"]
#![allow(semicolon_in_expressions_from_macros)]
macro_rules! kind {
    ($l:literal) => { "literal" };
    ($t:ident) => { "identifier" };
    ($e:expr) => { "expression" };
    ($($t:tt)*) => { "tokens" };
}
macro_rules! expression {
    ($e:expr) => { kind!($e) };
}
macro_rules! literal {
    ($e:literal) => { kind!($e) };
}
macro_rules! name {
    ($e:ident) => { kind!($e) };
}
macro_rules! tokens {
    ($($e:tt)*) => { kind!($($e)*) };
}
macro_rules! type_or_value {
    ($e:expr) => { "value" };
    ($t:ty) => { "type" };
}
macro_rules! of_type {
    ($t:ty) => { type_or_value!($t) };
}

macro_rules! block_of {
    ({ $($t:tt)* }) => { { $($t)* } };
}
macro_rules! items {
    ({ $($i:item)* }) => { $($i)* };
}
macro_rules! statements {
    ([ $($s:stmt;)* ]) => { $($s;)* };
}
macro_rules! nested {
    ($( ( $($a:tt)* ) )*) => { [$( count!($($a)*) ),*] };
}
macro_rules! count {
    () => { 0 };
    ($first:tt $($rest:tt)*) => { 1 + count!($($rest)*) };
}
items!({
    fn one() -> i32 { 1 }
    fn two() -> i32 { 2 }
});

macro_rules! doubled {
    ($a:expr) => {
        $a * 2
    };
}
fn begins(x: i32) -> i32 {
    doubled!(unsafe { x } + 1)
}
fn begins_block(x: i32) -> i32 {
    macro_rules! last {
        ($a:expr) => {{
            $a * 2
        }};
    }
    last!(if x > 0 { x } else { 0 } + 1)
}
macro_rules! ends {
    () => {
        3;
    };
}
fn ends() -> i32 {
    ends!()
}
macro_rules! deep {
    ($x:expr;) => { $x };
    ($x:expr; $first:tt $($rest:tt)*) => { { deep!($x + 1; $($rest)*) } };
}

/* a call without a `;` that ends what a call became */
macro_rules! last_inner { () => { let x = 1; println!("{}", x); } }
macro_rules! last_outer { () => { last_inner!() } }
macro_rules! last_two { () => { last_outer!(); last_inner!() } }
macro_rules! last_value { () => { 5 } }
macro_rules! last_through { () => { last_value!() } }

fn main() {
    last_outer!();
    last_two!();
    let last = last_through!();
    println!("{}", last);
    println!("{} {} {}", expression!(1 + 2), expression!(1), expression!(-1));
    println!("{} {} {}", literal!(1), name!(a), tokens!(a b));
    println!("{} {}", of_type!(Vec<i32>), of_type!([u8; 4]));
    println!("{}", block_of!({ let a = 1; a + 1 }));
    println!("{} {}", one(), two());
    statements!([let a = 4; let b = a + 1;]);
    println!("{} {:?}", a + b, nested!((a b) () (c (d e) f)));
    println!("{} {} {}", begins(3), begins_block(3), ends());
    println!("{}", deep!(0; a a a a a a a a a a a a a a a a a a a a a a a a a a
        a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a
        a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a
        a a a a a a a a a a a a a a
        a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a
        a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a
        a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a a));
}
