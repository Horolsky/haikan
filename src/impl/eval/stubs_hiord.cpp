#include "haikan/error.hpp"
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

namespace eval {

namespace {

void NotImplemented(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.result() = lua::make_object(error("not implemented", keyword_to_str(frame.expr.opcode())));
    frame.continuation = &Interpreter::OnReturn;
}

} // namespace

template <> void Evaluate<Keyword::Sort>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Find>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::FindPtr>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::FindIdx>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Min>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Max>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Argmin>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Argmax>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Recur>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Unfold>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Op>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Bind>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Fn>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Link>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Get>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::EnvLoad>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::EnvStore>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Any>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::All>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Saturate>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Tuple>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Dbg>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Eval>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Try>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Kwrd>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Prms>(Interpreter::Execution& exec) { NotImplemented(exec); }
template <> void Evaluate<Keyword::Err>(Interpreter::Execution& exec) { NotImplemented(exec); }

} // namespace eval

} // namespace impl
} // namespace haikan
