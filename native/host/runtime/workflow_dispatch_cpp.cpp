#include "workflow_cpp_common.hpp"
#include <limits>

namespace okww::rust {

extern "C" int32_t okww_cpp_workflow_dispatch(const WorkflowHost *host, int32_t method,
                                              const double *args, size_t count, double *out) {
    if (!host || !out || (count > 0 && !args)) return cpp_wf::kHostError;
    size_t expectedCount = std::numeric_limits<size_t>::max();
    switch (WorkflowMethod(method)) {
#define OKWW_WORKFLOW_OP(name, id)
#define OKWW_WORKFLOW_METHOD(name, id, cnt)                                                        \
    case WorkflowMethod::name:                                                                     \
        expectedCount = cnt;                                                                       \
        break;
#include "workflow.def"
#undef OKWW_WORKFLOW_METHOD
#undef OKWW_WORKFLOW_OP
    default:
        return cpp_wf::kInvalidAction;
    }
    if (count != expectedCount) return cpp_wf::kInvalidAction;

    try {
        cpp_wf::WorkflowRunner runner{*host};
        std::array<double, 3> result{};
        if (cpp_wf::runNavigation(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runDomain(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runInstance(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runEcho(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runWorld(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runDaily(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runDailyActions(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runStamina(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runAccounts(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runNightmare(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runGarden(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runApplication(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runTeamsAndNotifications(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runVisionServices(runner, WorkflowMethod(method), args, count, result) ||
            cpp_wf::runPlatformServices(runner, WorkflowMethod(method), args, count, result)) {
            out[0] = result[0];
            out[1] = result[1];
            out[2] = result[2];
            return 1;
        }
        return cpp_wf::kUnmigrated;
    } catch (const cpp_wf::HostError &e) {
        return e.code;
    }
}

} // namespace okww::rust
