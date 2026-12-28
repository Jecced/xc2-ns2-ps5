// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/vamm_commit.hpp"
#include "../engine/temporal.hpp"
#include <cassert>
#include <map>
struct Unit { int64_t phys; uint16_t mask; };
int main() {
    using xc::ps5::guest_page_hint;
    constexpr int64_t gib=1ll<<30;
    constexpr uint64_t unit=65536, span=xc::ps5::guest_span;
    static_assert(guest_page_hint(12*gib,gib,11*gib,unit)==12*gib-span);
    static_assert(guest_page_hint(12*gib,gib,span+unit+123,unit)==gib+unit);
    static_assert(!guest_page_hint(12*gib,-1,span+unit,unit));
    static_assert(!guest_page_hint(12*gib,gib,span,unit));
    static_assert(!guest_page_hint(12*gib,gib,UINT64_MAX,unit));
    static_assert(!guest_page_hint(12*gib,gib,11*gib,0));
    static_assert(!guest_page_hint(12*gib,gib,11*gib,3));
    xc::ps5::IdleFsr policy;
    for(int i=0;i<600;++i) assert(!policy.release(1,5887,0));
    assert(policy.release(1,5888,0));
    assert(!policy.release(1,6500,0));
    for(int i=0;i<600;++i) assert(!policy.release(2,6500,0));
    for(int i=0;i<179;++i) assert(!policy.release(0,6271,0));
    assert(policy.release(1,6000,0));
    assert(!policy.release(1,6500,0));
    assert(!policy.release(2,6500,0));
    assert(policy.release(0,6272,0));
    assert(!policy.release(2,6500,1));
    assert(policy.release(0,4000,1));
    xc::ps5::track_commit(6300);
    xc::ps5::track_commit(5000);
    assert(xc::ps5::vamm_mib==5000 && xc::ps5::vamm_peak_mib==6300);
    for (int fail : {0, 2, 3, 5}) {
        std::map<uint64_t,Unit> units{{1,{41,4}},{4,{42,8}}};
        int outstanding=0;
        auto run=[&](int stop) {
            return xc::ps5::commit_units(units,0,6,1,[&](uint64_t u) {
                if (int(u)==stop) return false;
                units.emplace(u,Unit{int64_t(u+10),0});
                ++outstanding;
                return true;
            },[&](uint64_t u,int64_t phys) {
                assert(phys==int64_t(u+10));
                --outstanding;
                return true;
            },[](uint64_t) {return 2;});
        };
        for(int retry=0;retry<3;++retry) {
            assert(!run(fail));
            assert(!outstanding && units.size()==2);
            assert(units.at(1).mask==4 && units.at(4).mask==8);
        }
        assert(run(-1) && run(-1));
        assert(outstanding==4 && units.size()==6);
        assert(units.at(1).mask==6 && units.at(4).mask==10);
        assert(units.at(5).mask==2);
    }
}
