// a type's constant and a discriminant see no generic parameter, not even a lifetime
const fn size<'a>(_: &'a u8) -> usize {
    1
}

struct Holds<'a> {
    of: &'a u8,
    bytes: [u8; {
        let _: &'a u8;
        3
    }],
    /* what it declares itself, and a loop's label */
    fine: [u8; {
        let f: for<'b> fn(&'b u8) -> usize = size;
        let s: &'static u8 = &1;
        'a: loop {
            break 'a f(s);
        }
    }],
}

fn body<'a>(x: &'a u8) {
    let _ = [0u8; {
        let _: Option<&'a u8> = None;
        2
    }];
    let _: &'missing u8 = x;
}

#[repr(isize)]
enum Numbered<'a, T, const N: isize> {
    A(&'a T) = {
        let _: &'a u8;
        1
    },
    B = N,
    C = core::mem::size_of::<T>() as isize,
    D = 9,
}

fn main() {}

struct Bytes<const N: usize>([u8; { N }], [u8; { { N } }]);
