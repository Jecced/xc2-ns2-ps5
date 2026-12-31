# SPDX-License-Identifier: GPL-3.0-or-later
"""仅在 ArbitrateUnlock 已完成锁交接后，将宿主通知移到内核锁外。"""


def apply(s, once):
    s = once(s, "SRWLOCK g_k = SRWLOCK_INIT;", """SRWLOCK g_k = SRWLOCK_INIT;
static void publish_wake(KThread& t, uint32_t result);""")
    s = once(s, "void wake_thread(KThread& t, uint32_t result) {",
             "static void publish_wake(KThread& t, uint32_t result) {")
    s = once(s, "    WakeConditionVariable(thread_cv(t));", """}

void wake_thread(KThread& t, uint32_t result) {
    publish_wake(t, result);
    WakeConditionVariable(thread_cv(t));""")
    s = once(s, "void unlock_mutex(uint64_t addr) {",
             "void unlock_mutex(uint64_t addr, std::shared_ptr<KThread>* pending = nullptr) {")
    s = once(s, "    wake_thread(*next);", """    // 等待线程可能因超时或自旋先行返回，通知前持有其强引用。
    if (pending && (*pending = next->self.lock())) publish_wake(*next, 0);
    else wake_thread(*next);""")
    return once(s, "    Guard g;\n    unlock_mutex(addr);", """    std::shared_ptr<KThread> pending;
    {
        Guard g;
        unlock_mutex(addr, &pending);
    }
    // 仅发出通知。唤醒标志、互斥字、队列和返回值均已在 g_k 内更新。
    // 条件变量路径仍在锁内通知，避免等到自身睡眠后才唤醒对方。
    if (pending) WakeConditionVariable(thread_cv(*pending));""")
