# SPDX-License-Identifier: GPL-3.0-or-later
"""在游戏完成视频绘制后记录窗口，统一修正普通输出和帧生成的输入范围。"""


def apply(path, s, once):
    if path.name == "nvn_replay.cpp":
        key = "void trace_snap_after_draw() {"
        s = once(s, key, key + """
    if (S.ncolor==1 && S.color_level[0]==0 && S.color_layer[0]==0 &&
        S.stage[kFragment] && S.stage[kVertex] &&
        xc::movie_crop::movie_pass(S.stage[kVertex]->hash,S.stage[kFragment]->hash) &&
        xc::movie_crop::full_window(S.vp[0],S.sc[0])) {
        auto* target=S.color_tex[0].get();
        if (target && hudless_is_window_texture(target))
            xc::movie_crop::window.draw(target,target->id,counters().presents.load(std::memory_order_relaxed),
                nxrt::media::media_film_active(),nxrt::media::media_film_video_pts());
    }""")
        s = '#include <cstdint>\nnamespace nxrt::media { bool media_film_active(); int64_t media_film_video_pts(); }\n' + s
    elif path.name == "nvn_present.cpp":
        key = "    }\n    pp->set_flip_y(window_origin_mode() == NVN_WINDOW_ORIGIN_MODE_LOWER_LEFT);"
        s = once(s, key, """        const bool movie=xc::movie_crop::window.present(t,t->id,
            counters().presents.load(std::memory_order_relaxed),again);
        const int before_w=crop[2], before_h=crop[3];
        const bool fixed=xc::movie_crop::resolve(movie,e.width,e.height,gvi.base_w,gvi.base_h,
            gvi.render_w,gvi.render_h,crop);
        static int previous=-1;
        const int mode=movie+2*fixed;
        if (previous!=mode) {
            previous=mode;
            XC_DETAIL_I("xc2.crop","movie=%d fixed=%d window=%ux%u before=%dx%d source=%dx%d",
                    int(movie),int(fixed),e.width,e.height,before_w,before_h,crop[2],crop[3]);
        }
""" + key)
    else:
        return s
    return '#include "detail_log.hpp"\n#include "movie_crop.hpp"\n' + s
