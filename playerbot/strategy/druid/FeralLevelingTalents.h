#pragma once

#include "playerbot/Talentspec.h"

namespace ai::druid
{
    // The link specifies ranks, not learning order. Only take points from
    // that link and validate each prefix against the server's talent data.
    inline std::vector<TalentSpec> BuildFeralLevelingTalents(TalentSpec& base, const std::string& link,
                                                              std::ostringstream& errors)
    {
        if (std::count(link.begin(), link.end(), '-') != 2 || !base.CheckTalentLink(link, &errors))
            return {};
        TalentSpec plan(&base, link);
        if (plan.GetTalentPoints() != 51 || plan.highestTree() != 1 ||
            plan.GetTalentLink() != link || !plan.CheckTalents(51, &errors))
            return {};

        // Use first-rank spell IDs so row or column offsets are never guessed.
        // Prioritize Faerie Fire at 30 and Leader of the Pack at 40. Defer
        // the second Improved Shred point until after both other trees.
        struct Priority { uint32 spell; int rank; };
        static constexpr Priority order[] = {
            {16934, 5}, {16947, 5}, {17002, 2}, {16979, 1}, {16942, 3}, // 10-25
            {16972, 3}, {16958, 1}, {16857, 1},                       // 26-30
            {16998, 2}, {16958, 2}, {16966, 1}, {17003, 5}, {17007, 1} // 31-40
        };
        std::vector<TalentSpec> byPoints;
        byPoints.reserve(52);
        byPoints.push_back(base);
        auto advance = [&](size_t index, int limit)
        {
            int const target = std::min(plan.talents[index].rank, limit);
            while (byPoints.back().talents[index].rank < target)
            {
                byPoints.push_back(byPoints.back());
                TalentSpec& next = byPoints.back();
                ++next.talents[index].rank;
                ++next.points;
                if (!next.CheckTalents(next.points, &errors))
                    return false;
            }
            return true;
        };
        for (auto const& step : order)
            for (size_t i = 0; i < plan.talents.size(); ++i)
                if (plan.talents[i].talentInfo->RankID[0] == step.spell && !advance(i, step.rank))
                    return {};

        for (int page : {0, 2, 1})
            for (size_t i = 0; i < plan.talents.size(); ++i)
                if (plan.talents[i].tabPage() == page && !advance(i, plan.talents[i].rank))
                    return {};
        return byPoints;
    }
}
