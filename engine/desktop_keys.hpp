// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// PS5 的控制器经过平台输入层。仅禁用可选的桌面键鼠快捷键。
enum { VK_LBUTTON=1, VK_RETURN=13, VK_SHIFT=16, VK_CONTROL, VK_MENU,
       VK_ESCAPE=27, VK_SPACE=32, VK_PRIOR, VK_NEXT, VK_HOME=36, VK_INSERT=45,
       VK_ADD=107, VK_SUBTRACT=109, VK_F3=114, VK_F4, VK_F5, VK_F6, VK_F7, VK_F8, VK_F9,
       VK_F11=122, VK_F12, VK_OEM_PLUS=187, VK_OEM_MINUS=189, VK_OEM_4=219, VK_OEM_6=221 };
inline short GetAsyncKeyState(int) { return 0; }
