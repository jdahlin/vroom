/* rust-run-needs: newer std */
/* rust-run-edition: 2024 */
/* What is known later: an object's lifetime, by its trait and by the bound that
   a closure is of, and an operand's type.  With the unstable features
   macro_metavar_expr_concat, register_tool. */
#![feature(macro_metavar_expr_concat)]
#![feature(register_tool)]
#![register_attribute_tool(formatter)]
#![register_attribute_tool(linter)]
#![register_lint_tool(linter)]
#![allow(linter::anything)]

use std::any::Any;
use std::fmt::Display;
use std::ops::Not;

/* a trait with a 'static supertrait makes its object 'static */
trait Kind: Any {
    fn number(&self) -> u32;
}
impl Kind for u32 {
    fn number(&self) -> u32 {
        *self
    }
}
fn as_any(kind: &dyn Kind) -> &dyn Any {
    kind
}

/* the object's lifetime in a closure's parameter is the bound one */
fn each(items: &[u8], see: &mut dyn FnMut(&dyn Display)) {
    for item in items {
        see(item);
    }
}
fn count(items: &[u8]) -> usize {
    let mut found = 0;
    each(items, &mut |_shown: &dyn Display| found += 1);
    let text = String::from("borrowed");
    let mut see = |shown: &dyn Display| println!("{shown} {}", text.len());
    see(&text.as_str());
    found
}

/* the operand of `!` is known later */
struct Flag(bool);
impl Not for Flag {
    type Output = &'static str;
    fn not(self) -> &'static str {
        if self.0 { "was set" } else { "was not set" }
    }
}
fn apply<T, R>(value: T, function: impl Fn(T) -> R) -> R {
    function(value)
}
fn late() -> &'static str {
    let mut held = None;
    if held.is_none() {
        held = Some(Flag(true));
    }
    apply(held.unwrap(), |flag| !flag)
}

/* a name and a string of several parts */
macro_rules! named {
    ($name:ident) => {
        fn ${concat(get_, $name)}() -> &'static str {
            ${concat_str("the ", $name)}
        }
    };
}
named!(size);

/* the attributes of the tools that a crate names */
#[linter::skip(all)]
#[formatter::keep]
mod outer {
    #[linter::skip]
    pub fn value() -> i32 {
        3
    }
}

fn main() {
    println!("{:?}", as_any(&7u32).downcast_ref::<u32>());
    let boxed: Box<dyn Kind> = Box::new(8u32);
    println!("{}", boxed.number());
    println!("{}", count(&[1, 2, 3]));
    println!("{}", late());
    println!("{}", get_size());
    println!("{}", outer::value());
}
