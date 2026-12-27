/* rust-run-needs: newer */
/* rust-run-edition: 2021 */
/* ${...} and $$ in a macro_rules! of a program (RFC 3086), and the rules of
   macros that are attributes and derives (RFC 3697, RFC 3698). */
#![feature(macro_metavar_expr, macro_metavar_expr_concat, macro_attr, macro_derive)]

macro_rules! counts {
    ($( [ $( $x:ident ),* ] ),*) => {
        [${count($x)}, ${count($x, 1)}, $( ${count($x)} + 100 * ${index()} + 1000 * ${len()} ),*]
    };
}
macro_rules! places {
    ($( [ $( $x:ident ),* ] ),*) => {
        [$( $( ${ignore($x)} (${index()}, ${index(1)}, ${len(0)}, ${len(1)}) ),* ),*]
    };
}
macro_rules! define {
    ($name:ident, $($field:ident : $value:literal),*) => {
        #[derive(Debug)]
        #[allow(non_camel_case_types)]
        struct $name { $( ${concat(the_, $field)}: i32 ),* }
        fn ${concat(make_, $name, _, "it")}() -> $name {
            $name { $( ${concat(the_, $field)}: $value ),* }
        }
    };
}
macro_rules! made {
    ($name:ident, $first:literal) => {
        macro_rules! $name {
            ($$($$x:literal),*) => { $first $$(+ $$x)* };
        }
    };
}
define!(pair, a: 1, b: 2);
made!(sum, 10);

macro_rules! twice {
    attr($prefix:ident) { $(#[$m:meta])* fn $name:ident() -> $t:ty $body:block } => {
        $(#[$m])* fn $name() -> $t $body
        fn ${concat($prefix, _, $name)}() -> $t { $name() * 2 }
    };
    attr() ($($t:tt)*) => { $($t)* };
    (call) => { "called" };
}
macro_rules! Named {
    derive() { $(#[$m:meta])* $v:vis struct $name:ident $($rest:tt)* } => {
        impl Name for $name { const NAME: &'static str = stringify!($name); }
    };
}
mod inner {
    macro_rules! Fields {
        derive() { $(#[$m:meta])* struct $name:ident { $($field:ident : $t:ty),* $(,)? } } => {
            impl $name { fn fields() -> &'static [&'static str] { &[$(stringify!($field)),*] } }
        };
    }
    pub(crate) use Fields;
}
trait Name { const NAME: &'static str; }

#[twice(double)]
#[inline]
fn seven() -> i32 { 7 }

#[derive(Clone, Named)]
#[allow(dead_code)]
struct Tree(i32);
#[derive(inner::Fields, Named)]
#[allow(dead_code)]
struct Point { x: i32, y: i32 }

fn main() {
    println!("{:?}", counts!([a, b, c], [], [d]));
    println!("{:?}", places!([a, b], [c]));
    println!("{:?}", make_pair_it());
    println!("{}", sum!(1, 2, 3));
    println!("{} {} {}", seven(), double_seven(), twice!(call));
    println!("{} {} {:?}", Tree::NAME, Point::NAME, Point::fields());
    println!("{}", Tree(3).clone().0);
    #[twice(local)]
    fn five() -> i32 { 5 }
    #[derive(Named)]
    struct Inside;
    println!("{} {} {}", five(), local_five(), Inside::NAME);
}
