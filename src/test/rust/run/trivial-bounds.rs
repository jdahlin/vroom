/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* a `where` that names no parameter is taken at its word; a function whose
   `where` does not hold is never made */
#![feature(trivial_bounds)]
#![allow(trivial_bounds, dead_code)]

trait Named {
    type Name;
    fn name(&self) -> Self::Name;
}

struct Nameless;

struct Holder(<Nameless as Named>::Name)
where
    Nameless: Named;

struct Two(str, str)
where
    str: Sized;

fn never(n: Nameless) -> <Nameless as Named>::Name
where
    Nameless: Named,
{
    n.name()
}

fn copies(s: String) -> (String, String)
where
    String: Copy,
{
    (s, s)
}

trait Twin {
    fn twin(&self) -> Self
    where
        Self: Copy;
}

impl Twin for str {
    fn twin(&self) -> Self
    where
        Self: Copy,
    {
        *self
    }
}

impl Twin for u8 {
    fn twin(&self) -> u8 {
        *self + 1
    }
}

fn adds(a: u32) -> u32
where
    u32: std::ops::Add<Output = u32>,
{
    a + 1
}

fn main() {
    println!("{} {}", 6u8.twin(), adds(4));
}
