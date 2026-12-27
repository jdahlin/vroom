/* rust-run-needs: newer std */
/* rust-run-edition: 2021 */
/* Associated types with parameters of their own
   (reference.items.associated.type.generics), and those of an impl without a
   trait (inherent_associated_types). */
#![feature(inherent_associated_types)]
#![allow(incomplete_features, dead_code)]
use std::collections::HashMap;
use std::fmt::Debug;
use std::ops::Deref;
use std::rc::Rc;
use std::sync::Arc;

trait Family {
    type Pointer<T>: Deref<Target = T> + Clone;
    fn new<T>(value: T) -> Self::Pointer<T>;
}
struct Local;
struct Shared;
impl Family for Local {
    type Pointer<T> = Rc<T>;
    fn new<T>(value: T) -> Rc<T> { Rc::new(value) }
}
impl Family for Shared {
    type Pointer<T> = Arc<T>;
    fn new<T>(value: T) -> Self::Pointer<T> { Arc::new(value) }
}
struct Tree<F: Family, T> { value: F::Pointer<T>, name: F::Pointer<String> }
fn tree<F: Family, T: Debug>(value: T) -> Tree<F, T> {
    Tree { value: F::new(value), name: F::new(String::from("tree")) }
}
impl<F: Family, T: Debug> Tree<F, T> {
    fn say(&self) -> String {
        let again: F::Pointer<T> = self.value.clone();
        format!("{:?} {} {}", *again, self.name.len(), std::any::type_name::<F::Pointer<T>>().len() > 4)
    }
}

/* a functor: the parameter is the result's */
trait Container {
    type Item;
    type Of<U>: Container<Item = U>;
    fn mapped<U>(self, f: impl FnMut(Self::Item) -> U) -> Self::Of<U>;
    fn count(&self) -> usize;
}
impl<T> Container for Vec<T> {
    type Item = T;
    type Of<U> = Vec<U>;
    fn mapped<U>(self, f: impl FnMut(T) -> U) -> Vec<U> { self.into_iter().map(f).collect() }
    fn count(&self) -> usize { self.len() }
}
impl<T> Container for Option<T> {
    type Item = T;
    type Of<U> = Option<U>;
    fn mapped<U>(self, f: impl FnMut(T) -> U) -> Option<U> { self.map(f) }
    fn count(&self) -> usize { self.is_some() as usize }
}
fn twice<C: Container>(c: C, f: impl FnMut(C::Item) -> i32) -> usize {
    let once: C::Of<i32> = c.mapped(f);
    once.count()
}

trait Lends {
    type Lent<'a, const N: usize> where Self: 'a;
    fn lend<const N: usize>(&mut self) -> Option<Self::Lent<'_, N>>;
}
struct Windows { data: Vec<i32>, at: usize }
impl Lends for Windows {
    type Lent<'a, const N: usize> = &'a mut [i32; N];
    fn lend<const N: usize>(&mut self) -> Option<&mut [i32; N]> {
        let from = self.at;
        self.at += 1;
        self.data.get_mut(from..from + N)?.try_into().ok()
    }
}

/* a bound may say what one of them is */
trait Maps { type Map<V>; fn map<V>(&self) -> Self::Map<V>; }
struct Hashed;
impl Maps for Hashed { type Map<V> = HashMap<u32, V>; fn map<V>(&self) -> HashMap<u32, V> { HashMap::new() } }
fn filled<M: Maps<Map<char> = HashMap<u32, char>>>(m: M) -> Option<char> {
    let mut made = m.map::<char>();
    made.insert(1, 'x');
    made.get(&1).copied()
}

struct Grid<T>(Vec<T>);
impl<T> Grid<T> {
    type Row = Vec<T>;
    pub type Pair<U> = (T, U);
    fn row(self) -> Self::Row { self.0 }
}
impl Grid<bool> { type Name = &'static str; }
impl Grid<char> { type Name = char; }
fn first<T, U>(g: Grid<T>, other: U) -> Grid<T>::Pair<U> { (g.row().remove(0), other) }

fn main() {
    println!("{} | {}", tree::<Local, _>(vec![1, 2]).say(), tree::<Shared, _>('c').say());
    println!("{:?} {:?}", vec![1, 2, 3].mapped(|n| n as f32 / 2.0), Some("a").mapped(str::len));
    println!("{} {}", twice(vec!["a", "b"], |s| s.len() as i32), twice(None::<i32>, |n| n));
    let mut w = Windows { data: vec![1, 2, 3, 4], at: 0 };
    while let Some([a, _, b]) = w.lend::<3>() { *b += *a; }
    println!("{:?}", w.data);
    println!("{:?}", filled(Hashed));
    let name: Grid<bool>::Name = "bool";
    let letter: Grid<char>::Name = 'g';
    println!("{:?} {name} {letter}", first(Grid(vec![7]), "seven"));
}
