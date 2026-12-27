/* rust-run-needs: core */
// maps, sets, heaps, Cow, Arc, Rc of what has no size, collect, formatting
use std::borrow::Cow;
use std::collections::{BTreeMap, BTreeSet, BinaryHeap, LinkedList};
use std::rc::Rc;
use std::sync::Arc;
fn cow(s: &str) -> Cow<str> {
    if s.contains(' ') {
        Cow::Owned(s.replace(' ', "_"))
    } else {
        Cow::Borrowed(s)
    }
}
fn main() {
    let mut m = BTreeMap::new();
    for w in "a b a c b a".split_whitespace() {
        *m.entry(w.to_string()).or_insert(0) += 1;
    }
    println!("{:?} {:?}", m, m.get("a"));
    for (k, v) in &m {
        print!("{k}={v} ");
    }
    println!();
    m.remove("b");
    println!("{:?}", m.keys().collect::<Vec<_>>());
    let s: BTreeSet<i32> = [3, 1, 2, 3].iter().cloned().collect();
    println!("{:?} {}", s, s.contains(&2));
    println!("{:?}", s.range(2..).collect::<Vec<_>>());
    let mut h = BinaryHeap::new();
    h.push(3);
    h.push(9);
    h.push(4);
    println!("{:?} {:?}", h.pop(), h.into_sorted_vec());
    let mut l = LinkedList::new();
    l.push_back(1);
    l.push_front(0);
    println!("{:?}", l);
    println!("{} {}", cow("a b"), cow("ab"));
    let a = Arc::new(5);
    let b = Arc::clone(&a);
    println!("{} {}", *b + 1, Arc::strong_count(&a));
    let r: Rc<str> = Rc::from("shared");
    println!("{} {}", r, r.len());
    let rd: Rc<dyn std::fmt::Debug> = Rc::new(vec![1]);
    println!("{:?}", rd);
    let rs: Rc<[i32]> = Rc::from(vec![1, 2]);
    println!("{:?}", rs);
    let r: Result<Vec<i32>, std::num::ParseIntError> =
        "1,2,x".split(',').map(|s| s.parse::<i32>()).collect();
    println!("{:?}", r);
    let o: Option<Vec<i32>> = vec![Some(1), Some(2)].into_iter().collect();
    println!("{:?}", o);
    let (e, od): (Vec<i32>, Vec<i32>) = (1..10).partition(|x| x % 2 == 0);
    println!("{:?} {:?}", e, od);
    let z: Vec<(i32, char)> = e.iter().copied().zip("abcd".chars()).collect();
    println!("{:?}", z);
    let g = vec![vec![1, 2], vec![3]];
    println!(
        "{:?} {:?}",
        g.concat(),
        g.iter().flatten().rev().collect::<Vec<_>>()
    );
    let mut g2 = g.clone();
    g2[0].push(7);
    println!("{:?} {}", g2, g == g2);
    println!("{:?}", g2.iter().map(|r| r.len()).max());
    println!(
        "{:>8}|{:<8}|{:^8}|{:?}",
        "ab".to_string(),
        String::from("cd"),
        "ef",
        "q\"\n".to_string()
    );
    println!("{:#?}", vec![(1, "a".to_string())]);
    let c = "a=1;b=2"
        .split(';')
        .map(|p| {
            let mut i = p.split('=');
            (i.next().unwrap(), i.next().unwrap().parse().unwrap())
        })
        .collect::<BTreeMap<&str, i32>>();
    println!("{:?}", c);
    let mut st = String::from("héllo wörld");
    println!(
        "{:?} {:?} {}",
        st.pop(),
        st.char_indices().nth(2),
        st.to_uppercase()
    );
    st.truncate(3);
    st.retain(|c| c != 'h');
    println!(
        "{} {:?} {:?}",
        st,
        st.bytes().collect::<Vec<u8>>(),
        String::from_utf8(vec![104, 105])
    );
    println!("{}", String::from_utf8_lossy(&[104, 255]));
    let x = vec![1u8; 3].into_boxed_slice();
    println!("{:?} {}", x, x.len());
    let y: Box<str> = "boxed".into();
    println!("{y}");
    println!(
        "{:?}",
        "one two"
            .split(' ')
            .map(str::to_owned)
            .collect::<Vec<String>>()
    );
    println!("{}", ["x", "y"].join("/"));
    println!("{}", "ab".repeat(3));
}
