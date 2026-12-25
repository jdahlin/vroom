/* rust-run-needs: newer std */
/* rust-run-edition: 2015 */
/* What the first edition had: `async`, `await` and `dyn` as names, a trait's
   parameters without names, a trait's name as the type of its objects. */
#![allow(bare_trait_objects, anonymous_parameters, keyword_idents, non_camel_case_types)]

mod dyn { pub struct dyn(pub i32); }
trait Adds { fn adds(&self, i32, &i32) -> i32; }
struct Three;
impl Adds for Three { fn adds(&self, a: i32, b: &i32) -> i32 { 3 + a + *b } }
fn by_reference(of: &Adds) -> i32 { of.adds(1, &2) }
fn boxed(of: Box<Adds + Send>) -> i32 { of.adds(10, &20) }
fn dynamic(of: &dyn Adds) -> i32 { of.adds(100, &200) }
macro_rules! object { ($d:tt) => { & $d Adds }; }
fn by_macro(of: object!(dyn)) -> i32 { of.adds(0, &0) }
fn async(await: i32) -> i32 { await + 1 }

fn main() {
    println!("{} {} {} {}", by_reference(&Three), boxed(Box::new(Three)), dynamic(&Three), by_macro(&Three));
    println!("{} {}", async(4), dyn::dyn(5).0);
}
