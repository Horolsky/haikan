#include "haikan/error.hpp"
#include "haikan/impl/keyword.hpp"
#include "haikan/impl/interpreter.hpp"

namespace haikan {
namespace impl {

namespace eval {

template <> void OnEvaluate<Keyword::Sort>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Find>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::FindPtr>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::FindIdx>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Min>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Max>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Argmin>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Argmax>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Recur>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Unfold>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Op>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Bind>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Fn>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Link>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Get>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::EnvLoad>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::EnvStore>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Any>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::All>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Saturate>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Tuple>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Dbg>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Eval>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Try>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Kwrd>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Prms>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }
template <> void OnEvaluate<Keyword::Err>(Interpreter::StepToken, Interpreter::Execution& exec) { exec.Next(&Interpreter::OnNotImplemented); }

} // namespace eval

} // namespace impl
} // namespace haikan
