// macro calls that no rule takes, or that become nothing that can stand there;
// each function is read apart from the others
macro_rules! pick { (a) => { 1 }; ($x:expr; b) => { $x }; }
macro_rules! two { () => { 1 2 }; }
macro_rules! forever { ($($t:tt)*) => { forever!($($t)* x) }; }
macro_rules! doubles { ($($t:tt)*) => { doubles!($($t)* $($t)*) }; }
macro_rules! unclear { ($($i:ident)* $last:ident) => { 1 }; }
macro_rules! ways { ($($(b)+)+) => { 1 }; }
macro_rules! first_is_final { ($e:expr) => { 1 }; (x + ;) => { 2 }; }
macro_rules! an_item { ($i:item) => { $i }; }
macro_rules! pairs { ($($a:expr),*; $($b:expr),*) => { [$($a + $b),*] }; }
macro_rules! not_repeated { ($a:expr) => { [$($a),*] }; }
macro_rules! still_repeated { ($($a:expr),*) => { $a }; }
macro_rules! no_such { ($a:expr) => { $b }; }
macro_rules! says { ($($t:tt)*) => { compile_error!(concat!("no ", stringify!($($t)*))) }; }
macro_rules! typed { ($e:expr) => { $e as usize }; }
mod inner { macro_rules! hidden { () => { 1 }; } }

fn no_rule() { pick!(a); pick!(1; c); }
fn too_short() { pick!(1;); }
fn empty() { pick!(); }
fn leftover() { let x = two!(); }
fn recursion() { forever!(); }
fn ambiguous() { unclear!(x y); }
fn many_ways() { ways!(b b b b b b b b b b b b b b b b b b b b b b b b b b b b); }
fn fatal() { first_is_final!(x + ;); }
fn item() { an_item!(3); }
fn lengths() { pairs!(1, 2; 3); }
fn depth() { not_repeated!(1); }
fn deeper() { still_repeated!(1, 2); }
fn parameter() { no_such!(1); }
fn message() { says!(way + 1); }
fn undeclared() { nothing!(); }
fn out_of_scope() { hidden!(); }
fn by_path() { inner::hidden!(); }
fn later() { let v = vec![1, 2]; }
fn no_format() { let s = 1; println!(s); }
fn literal() { let s = 1; concat!("a", s); }
fn in_type() { let x: println!() = 1; }
fn main() { doubles!(1); }
