// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/upload_budget.hpp"
#include "../engine/gpu_wait.hpp"
#include "../engine/first_use.hpp"
#include <cassert>
using namespace xc::ps5;
int main() {
    static_assert(use_parts(false,true,true,true));
    static_assert(!use_parts(true,true,true,true) && !use_parts(false,true,false,true));
    static_assert(!use_parts(false,false,true,true) && !use_parts(false,true,true,false));
    constexpr uint64_t known[]={1,2,3}, changed[]={1,2,0}, other[]={4,2,3}, single[]={1,0,0};
    static_assert(same_program(known,known) && !same_program(known,changed));
    static_assert(!same_program(known,other) && !same_program(single,single));
    constexpr auto reuse=part_budget(false), fresh=part_budget(true);
    static_assert(schedule_parts(100,60,3,reuse) && !schedule_parts(100,61,3,reuse));
    static_assert(schedule_parts(318,0,1,reuse) && !schedule_parts(318,1,1,reuse));
    static_assert(!schedule_parts(0,0,4,reuse) && !schedule_parts(0,0,4,fresh));
    static_assert(schedule_parts(321,124,3,fresh) && !schedule_parts(321,125,3,fresh));
    static_assert(schedule_parts(892,0,3,fresh) && !schedule_parts(893,0,3,fresh));
    static_assert(!schedule_parts(SIZE_MAX,0,0,fresh) && !schedule_parts(0,SIZE_MAX,0,fresh));
    assert(active_parts().parts==384 && active_parts().workers==1);
    new_shader_bundle=true;
    assert(active_parts().parts==1024 && active_parts().workers==2);
    new_shader_bundle=false;
    assert(active_parts().jobs==64);
    std::atomic<uint64_t> done{10};
    assert(publish_completed(done,12)==12);
    assert(publish_completed(done,11)==12 && done==12);
    pending_slot={&done,0,3500};
    assert(consume_slot(&done,1).index==-1 && consume_slot(&done,0).index==-1);
    pending_slot={&done,0,3500};
    {
        RenderSlotScope scope(consume_slot(&done,0));
        assert(rendering_slot.index==0 && rendering_slot.wait_us==3500);
        assert(consume_slot(&done,0).index==-1);
    }
    assert(rendering_slot.index==-1);
    const UploadRank small{1,0,false,false}, large{2,0,false,true}, draw{3,0,true,true};
    const UploadRank old{4,9,false,false}, same{5,0,true,true};
    assert(draw.before(large) && large.before(small) && old.before(draw));
    assert(draw.before(same) && !same.before(draw) && !draw.before(draw));
    UploadBudget a{3,4096};
    assert(a.take(3072) && !a.take(5463) && a.take(1024));
    assert(a.left==0 && !a.take(1));
    UploadBudget next{12,4096};
    assert(next.take(5463) && !next.take(1) && next.left==0);
    UploadBudget edge{1,UINT64_MAX};
    assert(!edge.take(0) && edge.take(1) && !edge.take(1));
}
