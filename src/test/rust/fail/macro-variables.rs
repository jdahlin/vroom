/* What is wrong with a macro's variables before anything calls it:
   meta_variable_misuse. */
#![deny(meta_variable_misuse)]
#![allow(unused_macros)]

macro_rules! unknown {
    () => {
        $name
    };
}
macro_rules! repeating {
    ($($a:ident)*) => {
        $a
    };
}
macro_rules! other_operator {
    ($($a:ident)+) => {
        $($a)*
    };
}
macro_rules! of_inner_macros {
    ($name:ident $($a:ident)*) => {
        macro_rules! $name {
            ($b:expr) => { $b + $c };
            ($a:expr) => { 1 };
        }
        $(macro_rules! $a { () => { $a } })*
    };
}
macro_rules! right {
    ($($a:ident $($b:ident),*);*) => {
        $($a $($a $b)*);*
    };
}

fn main() {}
