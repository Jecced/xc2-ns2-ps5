// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/vamm_commit.hpp"
#include <cassert>
#include <map>
struct Unit { int64_t phys; uint16_t mask; };
int main() {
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
