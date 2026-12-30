/* rust-run-edition: 2021 */
/* an item or a statement that a macro has matched is one token to the macros
   that it is handed to (reference.macro.decl.meta.transcription), and its own
   tokens elsewhere */
macro_rules! count {
    () => { 0 };
    ($one:tt $($rest:tt)*) => { 1 + count!($($rest)*) };
}
macro_rules! count_item {
    ($i:item) => { count!($i) };
}
macro_rules! count_statement {
    ($s:stmt) => { count!($s ;) };
}
macro_rules! kind {
    ($e:expr) => { "expression" };
    (struct $($t:tt)*) => { "struct" };
    ($i:item) => { "item" };
}
macro_rules! kind_of_item {
    ($i:item) => { kind!($i) };
}
macro_rules! statement {
    ($p:pat) => { "pattern" };
    (let $($t:tt)*) => { "let" };
    ($s:stmt) => { "statement" };
}
macro_rules! kind_of_statement {
    ($s:stmt) => { statement!($s) };
}

/* handed on three times, with an attribute and in braces */
macro_rules! third {
    ({ $i:item } [$($name:ident)*]) => { #[derive(Clone, Debug)] $i };
}
macro_rules! second {
    ($($t:tt)*) => { third! { $($t)* } };
}
macro_rules! first {
    ($i:item) => { second! { { $i } [a b] } };
}
first! {
    #[derive(PartialEq)]
    pub struct Point { x: i32, y: i32 }
}

/* among others, some of them left out */
macro_rules! all {
    ($($i:item)*) => { $(only! { $i })* };
}
macro_rules! only {
    ($i:item) => { #[allow(dead_code)] $i };
}
all! {
    #[cfg(any())] fn left_out() -> Missing {}
    const SEVEN: i32 = 7;
    mod inner { pub fn eight() -> i32 { 8 } }
    impl Point { fn sum(&self) -> i32 { self.x + self.y } }
}

/* a `let` needs no semicolon behind it */
macro_rules! block {
    ($s:stmt) => {{ $s }};
    ($s:stmt => $e:expr) => {{ $s; $e }};
}
macro_rules! run {
    ($($s:stmt;)*) => { $($s;)* };
}

/* to what has no rules */
macro_rules! printed {
    ($i:item $e:expr) => { println!("{}", { $i $e }) };
}
macro_rules! asked {
    ($i:item $e:expr) => { assert!({ $i $e > 1 }) };
}
macro_rules! negated {
    ($i:item $e:expr) => { !identity({ $i $e }) };
}
fn identity(of: bool) -> bool { of }

/* a macro that is defined by another, with an item in it */
macro_rules! defines {
    ($name:ident $i:item) => {
        macro_rules! $name {
            ($e:expr) => {{ $i $e }};
        }
    };
}
defines! { with_nine fn nine() -> i32 { 9 } }

macro_rules! two_items {
    () => { fn one() -> i32 { 1 } fn two() -> i32 { 2 } };
}
macro_rules! as_statement {
    ($e:expr) => { $e; };
}

fn main() {
    println!("{} {}", count_item!(#[inline] fn f() {}), count_item!(struct S;));
    println!("{}", count_statement!(let x = 1 + 2));
    println!("{} {}", kind!(struct S;), kind_of_item!(struct S;));
    println!("{} {}", kind_of_statement!(let x = 1), kind_of_statement!(use std::fmt;));
    let p = Point { x: 3, y: 4 };
    println!("{:?} {} {}", p.clone(), p == p.clone(), p.sum());
    println!("{} {}", SEVEN, inner::eight());
    block!(#[allow(unused)] let x = 5);
    println!("{}", block!(let _x = 5 => 6));
    println!("{}", block!(1 + 1));
    let mut total = 0;
    run! { total += 1; if total > 0 { total += 10 }; total *= 2; }
    println!("{}", total);
    printed!(fn f() -> i32 { 11 } f() + 1);
    asked!(const N: i32 = 2; N);
    println!("{}", negated!(const YES: bool = true; YES));
    println!("{}", with_nine!(nine() + 1));
    as_statement! { two_items! {} }
}
