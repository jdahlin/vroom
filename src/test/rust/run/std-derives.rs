/* rust-run-needs: std */
// derive(Default) and derive(Hash): hashes are those of rustc's
use std::collections::{BTreeMap, HashMap, HashSet};
#[derive(Default, Debug, Clone, PartialEq, Eq, Hash, PartialOrd, Ord)]
struct P {
    x: i32,
    y: Option<String>,
    r#type: Vec<u8>,
}
#[derive(Default, Debug, Hash, PartialEq, Eq, Clone, Copy)]
struct T(u8, bool);
#[derive(Default, Debug, Hash, PartialEq, Eq, Clone, Copy)]
struct U;
#[derive(Default, Debug, Hash, PartialEq, Eq, Clone, Copy)]
enum Colour {
    Red,
    #[default]
    Green,
    Blue,
}
#[derive(Debug, Hash, PartialEq, Eq, Clone)]
enum Shape {
    Dot,
    Circle(u32),
    Rect { w: u32, h: u32 },
    Named(String, Colour),
}
#[derive(Default, Debug, Hash, PartialEq, Eq)]
struct G<T, const N: usize>
where
    T: Copy,
{
    v: Option<T>,
    n: std::marker::PhantomData<[T; N]>,
}
#[derive(Hash, PartialEq, Eq)]
struct R<'a, T: ?Sized>(&'a T);
#[derive(Hash, PartialEq, Eq)]
enum Never {}
#[derive(Hash, PartialEq, Eq)]
enum One<A> {
    Only(A, A),
}
fn hash<T: std::hash::Hash>(t: &T) -> u64 {
    use std::hash::Hasher;
    let mut h = std::collections::hash_map::DefaultHasher::new();
    t.hash(&mut h);
    h.finish()
}
fn main() {
    println!(
        "{:?} {:?} {:?} {:?}",
        P::default(),
        T::default(),
        U::default(),
        Colour::default()
    );
    println!("{:?}", G::<u8, 3>::default().v);
    println!(
        "{:x} {:x} {:x}",
        hash(&P {
            x: 3,
            y: Some("a".to_string()),
            r#type: vec![1]
        }),
        hash(&T(1, true)),
        hash(&U)
    );
    for s in [
        Shape::Dot,
        Shape::Circle(3),
        Shape::Rect { w: 1, h: 2 },
        Shape::Named("n".into(), Colour::Blue),
    ] {
        println!("{:?} {:x}", s, hash(&s));
    }
    println!(
        "{:x} {:x} {:x}",
        hash(&R("abc")),
        hash(&One::Only(1u8, 2)),
        hash(&Colour::Red)
    );
    let mut m: HashMap<Shape, i32> = HashMap::new();
    *m.entry(Shape::Circle(1)).or_insert(0) += 5;
    *m.entry(Shape::Circle(1)).or_insert(0) += 5;
    m.insert(Shape::Dot, 1);
    println!(
        "{:?} {:?} {}",
        m.get(&Shape::Circle(1)),
        m.get(&Shape::Circle(2)),
        m.len()
    );
    let s: HashSet<Colour> = [Colour::Red, Colour::Red, Colour::Blue]
        .iter()
        .copied()
        .collect();
    println!("{}", s.len());
    let b: BTreeMap<P, u8> = vec![
        (P::default(), 1),
        (
            P {
                x: -1,
                ..Default::default()
            },
            2,
        ),
    ]
    .into_iter()
    .collect();
    println!("{:?}", b);
}
