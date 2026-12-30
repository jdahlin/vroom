/*
 * suspended.h: what a question has open while a function is checked, or a
 * constant evaluated, that it needs the answer of.
 */
#ifndef RUST_SUSPENDED_H
#define RUST_SUSPENDED_H

#include "program.h"

namespace rust
{

/* what the state of a check or an evaluation is while another is made */
class Program::Suspended
{
  public:
    explicit Suspended(Program &of)
        : program(of), scope(of.scope), projections(std::move(of.projections)),
          open_constants(std::move(of.open_constants)), depth(of.depth),
          uses_parameter(of.uses_parameter),
          /* (a value is what it is, whatever another crate may have one day) */
          coherent_in(std::exchange(of.coherent_in, nullptr)),
          question_depth(std::exchange(of.question_depth, 0)),
          matching(std::exchange(of.matching, 0)),
          takes_concrete(std::exchange(of.takes_concrete, false)),
          prefers_single(std::exchange(of.prefers_single, false)),
          names_missing(std::exchange(of.names_missing, false)),
          converted_bound(std::exchange(of.converted_bound, nullptr)),
          has_open_constants(std::exchange(of.has_open_constants, false))
    {
        program.scope = nullptr;
        program.depth = 0;
    }
    ~Suspended()
    {
        program.scope = scope;
        program.projections = std::move(projections);
        program.open_constants = std::move(open_constants);
        program.depth = depth;
        program.uses_parameter = uses_parameter;
        program.coherent_in = coherent_in;
        program.question_depth = question_depth;
        program.matching = matching;
        program.takes_concrete = takes_concrete;
        program.prefers_single = prefers_single;
        program.names_missing = names_missing;
        program.converted_bound = converted_bound;
        program.has_open_constants = has_open_constants;
    }
    Suspended(const Suspended &) = delete;
    Suspended &operator=(const Suspended &) = delete;

  private:
    Program &program;
    GenericScope *scope;
    OwnedArray<Projection> projections;
    OwnedArray<OpenConstant> open_constants;
    uint32_t depth;
    bool uses_parameter;
    const Module *coherent_in;
    uint32_t question_depth, matching;
    bool takes_concrete, prefers_single, names_missing;
    const ConvertedBound *converted_bound;
    bool has_open_constants;
};

} // namespace rust

#endif
