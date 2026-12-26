/* rust-run-needs: std */
/* Derives of generic types whose fields are of associated types, or have the
   trait whatever T is; and indices that an impl says */
use std::marker::PhantomData;
use std::ops::Index;

trait Has {
    type Of;
}
impl Has for u8 {
    type Of = u16;
}

#[derive(Clone, Copy, PartialEq, Debug)]
struct Projected<T: Has>(T::Of, PhantomData<T>);

#[derive(Clone, PartialEq, Debug)]
struct Boxed<'a, T, const N: usize> {
    shared: &'a T,
    many: [u8; N],
}

#[derive(Clone, PartialEq, Eq, PartialOrd, Ord, Debug)]
enum Tree<T> {
    Leaf(T),
    Two(Box<Tree<T>>, Box<Tree<T>>),
}

struct Row(Vec<i32>);
#[derive(Clone, Copy)]
struct At<T>(T);
impl<T: Into<usize>> Index<At<T>> for Row {
    type Output = i32;
    fn index(&self, at: At<T>) -> &i32 {
        &self.0[at.0.into()]
    }
}

fn main() {
    let one = Projected::<u8>(7, PhantomData);
    let two = one;
    println!("{} {}", two.0, one == two);
    let boxed = Boxed { shared: &"text", many: [1, 2] };
    println!("{:?} {}", boxed.clone(), boxed == boxed.clone());
    let leaf = Tree::Leaf(1);
    let tree = Tree::Two(Box::new(leaf.clone()), Box::new(Tree::Leaf(2)));
    println!("{:?} {}", tree, leaf < tree);
    let row = Row(vec![1, 2, 3]);
    println!("{} {}", row[At(1u8)], row[At(2u16)]);
    let bytes = vec![1u8, 2, 3];
    println!("{} {:?} {:?}", bytes[1], &bytes[1..], &bytes[..=1]);
}
