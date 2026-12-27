/* Where the evaluation of a constant failed, not where the constant is. */
const fn half(of: u32) -> u32 {
    if of % 2 != 0 {
        panic!()
    }
    of / 2
}

const FIRST: u32 = {
    let a = half(8);
    a + half(
        a + 1,
    )
};

struct Of<const N: usize>;

impl<const N: usize> Of<N> {
    const PART: u8 = {
        let i = N;
        [1u8, 2]
            [i]
    };
}

const fn endless(of: u32) -> u32 {
    1 + endless(of + 1)
}

static DEPTH: u32 =
    endless(0);

static ITSELF: u32 = {
    let a = 1;
    a + ITSELF
};

fn main() {
    let _a = Of::<2>::PART;
}
