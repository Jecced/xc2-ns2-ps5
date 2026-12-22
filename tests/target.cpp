// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/target.hpp"
#include <cassert>
using namespace xc::ps5;
int main() {
    assert(display_rank(3840,2160,59940)>display_rank(1920,1080,120000));
    assert(display_rank(3840,2160,60000)>display_rank(3840,2160,120000));
    assert(display_rank(3840,2160,30000)<display_rank(2560,1440,60000));
    assert(target_rate(119.88)==59.94 && target_rate(120)==60 && target_rate(50)==50 && target_rate(0)==60);
    Rumble motor;
    motor.request(0,65535,0,250);
    assert(motor.value(1,100).low==255 && motor.value(2,50).low==128);
    assert(motor.value(3,0)==Motors{} && motor.value(250000000,100)==Motors{});
    assert(motor.value(300000000,100,true).high>0 && motor.value(480000000,100)==Motors{});
}
