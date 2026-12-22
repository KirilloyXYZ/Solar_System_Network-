#pragma once
#include "../routing/Planner.hpp"

namespace solar {
struct StationAction
{
    std::size_t index;
    Hop hop;
    Choice choice;
};

// One controller algorithm serves stations with independent queues and observations.
class StationController
{
public:
    static std::optional<StationAction> Select(const Station& s,const PlanningContext& context,
                                              double now,const Policy& policy)
    {
        const auto& q=s.queue;
        std::size_t index=q.GetLength();
        auto priority=[&](const Job& j){return j.request.priority+floor((now-j.since)/600);};
        for (std::size_t i=0;i<q.GetLength();++i)
        {
            auto& j=q.Get(i);
            if (j.wake>now) continue;
            if (index==q.GetLength() || priority(j)>priority(q.Get(index)) ||
                (priority(j)==priority(q.Get(index)) && j.request.deadline<q.Get(index).request.deadline))
                index=i;
        }
        if (index==q.GetLength()) return {};
        StationAction action{index,{},{}};
        const auto& job=q.Get(index);
        if (!job.Local())
        {
            action.choice=Decide(context,job,s.id,now,policy);
            if (action.choice.selected>=0)
                action.hop=action.choice.alternatives.Get(action.choice.selected).hops.Get(0);
        }
        return action;
    }
};
}
