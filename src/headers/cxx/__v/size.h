// std::size_t, once: what a header declares again, a unit would seem to have from that header.
#pragma once

namespace std
{
using size_t = decltype(sizeof(0));
} // namespace std
