#include "../src/data/weekly_mutations.h"

#include <cassert>
#include <chrono>

int main() {
    using namespace std::chrono;
    using sc2::GetCurrentWeeklyMutationIndex;
    using sc2::GetUpcomingWeeklyMutationDate;

    const local_days monday{year{2026} / December / 7};
    const local_days sunday = monday - days{1};
    assert(sc2::kWeeklyMutations[GetCurrentWeeklyMutationIndex(sunday)].week_number == 135);
    assert(sc2::kWeeklyMutations[GetCurrentWeeklyMutationIndex(monday)].week_number == 136);
    assert(sc2::kWeeklyMutations[GetCurrentWeeklyMutationIndex(monday + days{6})].week_number == 136);
    assert(sc2::FormatUpcomingDate(135, sunday) == "2026-12-07");
    assert(sc2::FormatUpcomingDate(136, monday) == "2026-12-14");
    assert(GetUpcomingWeeklyMutationDate(134, monday) == sunday - days{6} + weeks{184});

    const auto reference = sc2::kWeeklyCycleRefDay;
    assert(GetCurrentWeeklyMutationIndex(reference - days{1}) == 130);
    assert(GetCurrentWeeklyMutationIndex(reference) == 131);
    const auto first_week = reference - weeks{131};
    assert(GetCurrentWeeklyMutationIndex(first_week - days{1}) == 183);
    assert(GetCurrentWeeklyMutationIndex(first_week) == 0);
    assert(GetCurrentWeeklyMutationIndex(first_week + weeks{184}) == 0);
    assert(GetUpcomingWeeklyMutationDate(0, first_week - days{1}) == first_week);
}
