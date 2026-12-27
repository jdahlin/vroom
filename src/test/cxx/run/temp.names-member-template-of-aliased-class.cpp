/* [temp.names]/2, [basic.lookup.unqual]: in a member function defined after an
   alias that the parser cannot look into, a name that is found nowhere else and
   that a class declares as a member class template is that one (Boost.MSM's
   BOOST_MSM_BACK_GENERATE_PROCESS_EVENT); and a member type of a class whose
   base is its template's argument is a type before `&>` in a template too */
namespace machine
{
template <class Base> struct State : Base {
    int process(int);
    template <class Self, class Other = int> struct make_table {
        typedef Other type;
    };
};
template <class T> struct same {
    typedef T type;
};
} // namespace machine

template <template <class> class Back> struct Front {
    struct Definition {
    };
    typedef Back<Definition> Machine;
};
using Aliased = Front<machine::State>::Machine;

namespace machine
{
template <> int Aliased::process(int value)
{
    typedef char table;
    typedef same<make_table<Aliased, table>::type>::type nested;
    typedef make_table<Aliased, short>::type direct;
    make_table<Aliased> whole;
    return sizeof(nested) == 1 && sizeof(direct) == 2 && sizeof(whole) ? value
                                                                       : -1;
}
} // namespace machine

struct Player {
    struct Playing_ {
        struct Song {
            int entered;
        };
        template <class T> T get()
        {
            static Song song;
            return song;
        }
    };
    typedef machine::State<Playing_> Playing;
    template <class T> T get()
    {
        static Playing playing;
        return playing;
    }
};

template <class Machine> int enter(Machine &m)
{
    m.template get<Player::Playing &>()
        .template get<Player::Playing::Song &>()
        .entered = 5;
    return m.template get<Player::Playing &>()
        .template get<Player::Playing::Song &>()
        .entered;
}

int main()
{
    Player player;
    if (Aliased().process(7) != 7)
        return 1;
    if (enter(player) != 5)
        return 2;
    return 0;
}
