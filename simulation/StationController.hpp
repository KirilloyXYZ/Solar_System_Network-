#pragma once
#include "../routing/Planner.hpp"

namespace solar
{
struct StationAction
{
    std::size_t index;
    Hop hop;
    Choice choice;
    double wake = 0;
};

// One controller algorithm serves stations with independent queues and observations.
class StationController
{
  public:
    static constexpr double AgingInterval = 600, RetryInterval = 300, OfflineInterval = 120;
    static double RetryAt(const PlanningContext& context, double now)
    {
        return std::min(now + RetryInterval, context.NextChange(now));
    }
    static void WaitOffline(Station& station, const PlanningContext& context, double now)
    {
        station.last = {};
        station.decision = "Станция недоступна";
        auto wake = std::min(now + OfflineInterval, context.NextChange(now));
        for (auto& job : station.queue)
            if (job.wake <= now) job.wake = wake;
    }
    static std::optional<StationAction> Select(const Station& station, const PlanningContext& context,
                                               double now, const Policy& policy)
    {
        const auto& queue = station.queue;
        std::size_t index = queue.GetLength();
        double bestPriority = -INFINITY;
        for (std::size_t i = 0; i < queue.GetLength(); ++i)
        {
            const auto& candidate = queue.Get(i);
            if (candidate.wake > now) { continue; }
            double priority = candidate.request.priority + std::floor((now - candidate.since) / AgingInterval);
            if (index == queue.GetLength() || priority > bestPriority ||
                (priority == bestPriority && candidate.request.deadline < queue.Get(index).request.deadline))
            {
                bestPriority = priority;
                index = i;
            }
        }
        if (index == queue.GetLength()) { return {}; }
        StationAction action{index, {}, {}};
        const auto& job = queue.Get(index);
        if (!job.Local())
        {
            action.choice = Decide(context, job, station.id, now, policy);
            if (action.choice.selected >= 0)
            {
                action.hop = action.choice.alternatives.Get(action.choice.selected).hops.Get(0);
                action.wake = action.hop.tx.begin;
            }
            else
            {
                action.wake = action.choice.status == PlanningStatus::DeadlineExceeded ? job.request.expires
                                                                                       : RetryAt(context, now);
            }
        }
        return action;
    }
};
} // namespace solar
