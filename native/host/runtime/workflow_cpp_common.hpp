#pragma once
#include "workflow_types.hpp"
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace okww::rust::cpp_wf {

constexpr int32_t kHostError = -1;
constexpr int32_t kInvalidWait = -2;
constexpr int32_t kInvalidAction = -3;
constexpr int32_t kUnmigrated = 2;

struct HostError {
    int32_t code = kHostError;
};

struct WorkflowRunner {
    const WorkflowHost &host;

    std::array<double, 3> call(WorkflowOp op, std::initializer_list<double> args = {}) const {
        std::array<double, 3> out{};
        if (host.invoke(host.context, int32_t(op), args.size() ? args.begin() : nullptr,
                        args.size(), out.data()) != 1) {
            throw HostError{kHostError};
        }
        return out;
    }

    double scalar(WorkflowOp op, std::initializer_list<double> args = {}) const {
        return call(op, args)[0];
    }

    bool flag(WorkflowOp op, std::initializer_list<double> args = {}) const {
        return scalar(op, args) != 0.;
    }

    void action(WorkflowOp op, std::initializer_list<double> args = {}) const {
        (void)call(op, args);
    }

    double now() const { return scalar(WorkflowOp::Now); }

    [[noreturn]] void fail(double reason) const {
        action(WorkflowOp::Throw, {reason});
        throw HostError{kHostError};
    }

    template <class Pred>
    bool waitForInterval(Pred &&pred, double timeout, double interval) const {
        if (!std::isfinite(timeout) || timeout < 0. || !(interval > 0.)) {
            action(WorkflowOp::InvalidCondition);
            throw HostError{kInvalidWait};
        }
        const double deadline = now() + timeout;
        for (;;) {
            action(WorkflowOp::Checkpoint);
            action(WorkflowOp::Refresh);
            if (pred()) return true;
            const double current = now();
            if (current >= deadline) return false;
            const double remaining = deadline - current;
            action(WorkflowOp::ExecutionWait, {remaining < interval ? remaining : interval});
        }
    }

    template <class Pred> bool waitFor(Pred &&pred, double timeout) const {
        return waitForInterval(pred, timeout, 0.05);
    }

    template <class Pred>
    bool observe(Pred &&pred, double timeout, double settle) const {
        double stable = -1.;
        return waitFor(
            [&] {
                if (!pred()) {
                    stable = -1.;
                    return false;
                }
                if (settle <= 0.) return true;
                if (stable < 0.) stable = now();
                return now() - stable >= settle;
            },
            timeout);
    }
};

// Module dispatchers return true if handled, false if not yet migrated.
bool runNavigation(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                   std::array<double, 3> &out);
bool runDomain(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
               std::array<double, 3> &out);
bool runInstance(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                 std::array<double, 3> &out);
bool runEcho(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
             std::array<double, 3> &out);
bool runWorld(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
              std::array<double, 3> &out);
bool runDaily(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
              std::array<double, 3> &out);
bool runDailyActions(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                     std::array<double, 3> &out);
bool runStamina(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                std::array<double, 3> &out);
bool runAccounts(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                 std::array<double, 3> &out);
bool runNightmare(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                  std::array<double, 3> &out);
bool runGarden(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
               std::array<double, 3> &out);
bool runApplication(const WorkflowRunner &r, WorkflowMethod method, const double *a, size_t count,
                    std::array<double, 3> &out);
bool runTeamsAndNotifications(const WorkflowRunner &r, WorkflowMethod method, const double *a,
                              size_t count, std::array<double, 3> &out);
bool runVisionServices(const WorkflowRunner &r, WorkflowMethod method, const double *a,
                       size_t count, std::array<double, 3> &out);
bool runPlatformServices(const WorkflowRunner &r, WorkflowMethod method, const double *a,
                         size_t count, std::array<double, 3> &out);

} // namespace okww::rust::cpp_wf
