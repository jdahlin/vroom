/* a pattern that borrows by itself says nothing of how: edition 2024 */
#![allow(unused)]

enum One<T> {
    Some(T),
    None,
}

fn main() {
    let (mut a, _) = &(1, 2);
    let (ref a, _) = &(1, 2);
    let (ref mut a, _) = &mut (1, 2);
    let (&a, _) = &(&1, 2);
    let (&mut a, _) = &mut (&mut 1, 2);
    let [&(mut a), ref b] = &[&1, &2];
    let One::Some(mut a) = &mut One::Some(1) else {
        return;
    };
    let (a, &(_, mut b)) = &(1, &(1, 2));
    let &(mut a, ref b) = &(1, 2);
}
