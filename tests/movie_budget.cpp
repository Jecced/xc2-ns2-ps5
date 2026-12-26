// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/movie_budget.hpp"
#include <cassert>

int main() {
    using namespace xc::ps5;
    MovieBudget b;
    unsigned queries=0;
    uint64_t free=MovieBudget::threshold;
    auto tick=[&](uint64_t ms) {
        return b.hold(ms*1000000,large_movies.load()!=0,[&] { ++queries; return free; });
    };
    MovieSession a,bystander;
    bystander.open();
    assert(!tick(1) && !queries);
    a.large=true;
    a.open();
    a.open();
    assert(large_movies==1 && !tick(2) && queries==1);
    free=8u<<20;
    assert(!tick(201) && queries==1);
    assert(tick(202) && queries==2);
    free=1ull<<30;
    assert(tick(1000) && queries==2);
    {
        MovieSession second;
        second.large=true;
        second.open();
        a.close();
        a.close();
        assert(large_movies==1 && tick(2000));
    }
    assert(!large_movies && tick(2010));
    assert(tick(2759));
    a.open();
    assert(tick(2760));
    a.close();
    assert(tick(3000));
    assert(!tick(3750) && !b.held && queries==2);
    a.open();
    assert(!tick(4000) && queries==3);
    free=0;
    assert(tick(4300) && queries==4);
    a.close();
    assert(tick(4310) && !tick(5060));
}
