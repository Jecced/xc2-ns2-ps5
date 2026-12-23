// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/upload_budget.hpp"
#include <cassert>
using namespace xc::ps5;
int main() {
    UploadBudget a{3,4096};
    assert(a.take(3072) && !a.take(5463) && a.take(1024));
    assert(a.left==0 && !a.take(1));
    UploadBudget next{12,4096};
    assert(next.take(5463) && !next.take(1) && next.left==0);
    UploadBudget edge{1,UINT64_MAX};
    assert(!edge.take(0) && edge.take(1) && !edge.take(1));
}
