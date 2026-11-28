#include "haikan/error.hpp"
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

namespace eval {

namespace {

void OnNotImplemented(Interpreter::Execution& exec)
{
    auto& frame = exec.frame();
    exec.result() = lua::make_object(error("not implemented", keyword_to_str(frame.opcode())));
    exec.Next(&Interpreter::OnReturn);
}

} // namespace

template <> void OnEvaluate<Keyword::Sort>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Find>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::FindPtr>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::FindIdx>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Min>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Max>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Argmin>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Argmax>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Recur>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Unfold>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Op>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Bind>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Fn>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Link>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Get>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::EnvLoad>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::EnvStore>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Any>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::All>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Saturate>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Tuple>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Dbg>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Eval>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Try>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Kwrd>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Prms>(Interpreter::Execution& exec) { OnNotImplemented(exec); }
template <> void OnEvaluate<Keyword::Err>(Interpreter::Execution& exec) { OnNotImplemented(exec); }

} // namespace eval

} // namespace impl
} // namespace haikan
