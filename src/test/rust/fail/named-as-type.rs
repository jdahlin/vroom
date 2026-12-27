/* What is named where a type is expected is something else */
mod module {}
enum Fruit {
    Apple,
}
const LIMIT: u8 = 1;
static SHARED: u8 = 1;
fn function() {}

fn a() -> Fruit::Apple {}
fn b(x: LIMIT) {}
fn c(x: Any<SHARED>) {}
impl function {}
impl module {}
fn d() -> Missing {}

struct Any<T>(T);
struct Of<const F: u8>;
fn e(x: Of<{ LIMIT }>, y: Of<{ 1 }>, z: Of<Fruit::Apple>) {}

fn main() {}
