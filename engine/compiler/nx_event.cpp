// SPDX-License-Identifier: GPL-3.0-or-later
// 每个运行来宾的宿主线程视为一颗处理器。事件只保留一位，多次 SEVL 合并。
extern "C" bool xc_local_event(bool set) {
    static thread_local bool pending=false;
    const bool old=pending;
    pending=set;
    return old;
}
