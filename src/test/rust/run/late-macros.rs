/* rust-run-edition: 2021 */
/* a call by a path among the items, of a macro that comes later */
made::constants! { FIRST 1, SECOND 2 }
const THIRD: u8 = made::sum!(FIRST, SECOND);
static FOURTH: [u8; 2] = [made::sum!(THIRD, 1), 0];
struct Holder;
impl Holder { const FIFTH: u8 = made::sum!(FOURTH_VALUE, 1); }
trait Counted { const COUNT: u8 = made::sum!(1, 1); }
impl Counted for Holder {}
const FOURTH_VALUE: u8 = 4;
made::functions!(sixth);
pub mod other { crate::made::constants! { INNER 9 } }
mod made {
    macro_rules! constants { ($($name:ident $value:expr),*) => { $(pub const $name: u8 = $value;)* } }
    macro_rules! sum { ($a:expr, $b:expr) => { $a + $b } }
    macro_rules! functions { ($name:ident) => { fn $name() -> u8 { $crate::made::sum!(5, 1) } } }
    pub(crate) use {constants, sum, functions};
}
fn main() {
    println!("{} {} {} {} {} {} {} {}", FIRST, SECOND, THIRD, FOURTH[0], Holder::FIFTH, sixth(), other::INNER, Holder::COUNT);
}
