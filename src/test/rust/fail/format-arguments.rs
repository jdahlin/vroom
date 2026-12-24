// arguments that cannot be written; each error is at what the program says, not
// in the library's macro
use std::fmt;

struct Plain;
struct Wrong;
impl fmt::Display for Wrong {
    fn fmt(&self, f: &mut fmt::Formatter) -> fmt::Result {
        f.write_str(1)
    }
}
macro_rules! say { ($($t:tt)*) => { println!($($t)*) }; }

fn no_variable() { println!("{name}"); }
fn not_shown() { println!("{}", Plain); }
fn not_debug() { println!("{:?}", Some(Plain)); }
fn in_macro() { say!("{}", Plain); }
fn not_hexadecimal() { println!("{:x}", "s"); }
fn width_type() { println!("{:1$}", 1, "w"); }
fn precision_type() { println!("{:.*}", 'c', 1.5); }
fn compared() { assert_eq!(Plain, Plain); }
fn condition() { assert!(1); }
fn to_nothing() { write!(3, "x"); }
fn main() {
    let x = format_args!("{}", Plain);
}
