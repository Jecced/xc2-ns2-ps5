// SPDX-License-Identifier: GPL-3.0-or-later
#include "nxrt/movie.h"
#include "play/play_vpad.h"

namespace nxrt::media {
// 上游 movie_mf.cpp 对 Switch 2 跳过 Windows MF 接管，保留 nn::movie 与 nn::codec。
bool install_movie_hle() { return false; }
MovieStats movie_stats() { return {}; }
}
namespace nxrt::play {
// PS5 使用平台层的手柄，不启动桌面虚拟手柄服务。
void vpad_shutdown() {}
}
