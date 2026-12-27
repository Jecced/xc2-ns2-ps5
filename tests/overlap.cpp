// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/overlap.hpp"
#include <cassert>
using namespace xc::flow;
static void samples() {
    Sample s{1,100,720,14000,5100};
    for (unsigned i=0;i<29;++i) {assert(!collect(s,8000));++s.serial;}
    s.extent=1440;
    for (unsigned i=0;i<30;++i) {assert(collect(s,16000)==(i==29));++s.serial;}
    assert(latest.first==30 && latest.last==59 && latest.gpu==480000);
    assert(!collect(s,0) && !history.n);
    assert(!collect(s,12000) && !collect(s,12000) && history.n==1);
    s.draws=12;
    assert(!collect(s,7000) && !history.n);
}
int main() { samples(); }
