/* A lifetime that a `for<'a>` in a parameter names is none that the result
   may have when it is left out */
trait Over<'a, 'b> { fn n(&self) -> u32; }
trait Under<'a, 'b>: Over<'a, 'b> {}
impl Over<'_, '_> for u32 { fn n(&self) -> u32 { *self } }
impl Under<'_, '_> for u32 {}
fn same(x: &dyn for<'a, 'b> Under<'a, 'b>) -> &dyn for<'a, 'b> Under<'a, 'b> { x }
fn second<'t>(f: for<'a> fn(&'a u32) -> &'a u32, x: &'t u32) -> &'t u32 { f(x) }
struct One<T>(T);
fn main() {
    /* (`>>` and `>=`, neither of which is one) */
    let of: One<One<One<u8>>>=One(One(One(6)));
    let (a, b): (One<One<u8>>, One<u8>)=(One(One(7)), One(8));
    println!("{} {} {}", of.0.0.0, a.0.0, b.0);
    println!("{} {}", same(&4).n(), second(|x| x, &5));
}

fn shortest<'a, T: 'a>(value: &'a T) -> &'a T {
    value
}

/* (its type is found, and only the lifetime is said) */
#[allow(dead_code)]
fn says_lifetime<'a>(value: &'a u8) -> &'a u8 {
    shortest::<'a>(value)
}
