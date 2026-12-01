/* [temp.arg.nontype]/2, [over.over]/1: a member function template
   specialization selected by target type as a pointer-to-member non-type
   template argument. */

struct Reg {
    int id;
};

struct Assembler {
    int log = 0;

    void emit_imul(Reg a, Reg b, int size) { log = log * 100 + a.id * 10 + b.id + size; }
    void emit_mov(Reg a, Reg b, int size) { log = log * 100 + a.id * 10 + b.id + size; }

    template <typename... Ps>
    void imull(Ps... ps)
    {
        emit_imul(ps..., 4);
    }

    template <typename... Ps>
    void movl(Ps... ps)
    {
        emit_mov(ps..., 4);
    }

    void movl(Reg a) { log = a.id; }
};

struct LiftoffAssembler : Assembler {};

template <void (Assembler::*op)(Reg, Reg), void (Assembler::*mov)(Reg, Reg)>
void emit_commutative(LiftoffAssembler *assm, Reg dst, Reg lhs, Reg rhs)
{
    if (dst.id == rhs.id) {
        (assm->*op)(dst, lhs);
    } else {
        if (dst.id != lhs.id)
            (assm->*mov)(dst, lhs);
        (assm->*op)(dst, rhs);
    }
}

int main()
{
    LiftoffAssembler a;
    emit_commutative<&Assembler::imull, &Assembler::movl>(&a, Reg{1}, Reg{2},
                                                          Reg{3});
    /* movl(1, 2) -> 12+4 = 16; imull(1, 3) -> 1600 + 13+4 = 1617 */
    if (a.log != 1617)
        return 1;

    a.log = 0;
    emit_commutative<&Assembler::imull, &Assembler::movl>(&a, Reg{3}, Reg{2},
                                                          Reg{3});
    /* imull(3, 2) -> 32+4 = 36 */
    if (a.log != 36)
        return 2;

    return 0;
}
