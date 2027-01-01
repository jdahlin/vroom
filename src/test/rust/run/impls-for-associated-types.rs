/* An associated type in what an impl is for, of a parameter that is not known
   yet: that impl is not chosen, or is, and either is no error. */
/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
trait Kind { type Item; }
#[derive(Clone, Copy)] struct A;
impl Kind for A { type Item = u8; }
struct Holds<T, K>(T, K);
struct Set<T>(Vec<T>);
type ItemOf<K> = <K as Kind>::Item;
trait Name { fn name(&self) -> &'static str; }
impl<K: Kind> Name for Holds<ItemOf<K>, K> { fn name(&self) -> &'static str { "holds" } }
impl<K: Kind> Name for Holds<Set<ItemOf<K>>, (K,)> { fn name(&self) -> &'static str { "set" } }
impl<K: Kind> Name for Holds<[ItemOf<K>; 1], [K; 1]> { fn name(&self) -> &'static str { "array" } }
fn main() {
    println!("{}", Holds(1u8, A).name());
    println!("{}", Holds(Set(vec![1u8]), (A,)).name());
    println!("{}", Holds([1u8], [A]).name());
    let mut v = Vec::new();
    if v.is_empty() { println!("{}", Holds(Set(Vec::new()), (A,)).name()); }
    v.push(3);
}
