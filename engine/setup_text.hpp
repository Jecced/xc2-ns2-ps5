// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
#include <cstdint>
#include <string_view>
#ifdef __PROSPERO__
extern "C" int32_t sceSystemServiceParamGetInt(int32_t,int32_t*);
#endif

namespace xc::loading {
enum class Step : unsigned { index, startup, audio, buttons, art, shaders, program, graphics, pipelines, parts, forecast, count };
constexpr bool chinese_system(int result,int language) {
    return result==0 && (language==10 || language==11);
}
inline bool use_chinese() {
#ifdef __PROSPERO__
    int32_t language=-1;
    const auto rc=sceSystemServiceParamGetInt(1,&language);
    return chinese_system(rc,language);
#else
    return false;
#endif
}
inline const char* stage_title(Step step,bool zh) {
    switch(step) {
        case Step::parts: return zh?"正在编译着色器":"Compiling shaders";
        case Step::forecast: return zh?"正在准备材质组合":"Preparing material variants";
        case Step::pipelines: return zh?"正在准备场景管线":"Preparing scene pipelines";
        case Step::program: return zh?"正在准备游戏程序":"Preparing game code";
        case Step::graphics: return zh?"正在准备着色器":"Preparing shaders";
        case Step::index: return zh?"正在建立资源索引":"Indexing game files";
        case Step::startup: return zh?"正在准备启动缓存":"Preparing startup data";
        case Step::audio: return zh?"正在准备音频缓存":"Preparing audio";
        case Step::buttons: return zh?"正在识别按键图标":"Identifying button icons";
        case Step::shaders: return zh?"正在整理着色器组合":"Indexing shader combinations";
        case Step::art: return zh?"正在生成图标和背景":"Preparing home screen artwork";
        default: return zh?"准备完成":"Ready to play";
    }
}
inline const char* index_label(std::string_view label,bool zh) {
    if (label=="主世界") return zh?"主世界":"World";
    if (label=="追加内容") return zh?"追加内容":"Additional content";
    if (label=="角色语音") return zh?"角色语音":"Voices";
    if (label=="背景音乐") return zh?"背景音乐":"Music";
    if (label=="环境音效") return zh?"环境音效":"Sound effects";
    return zh?"游戏资源":"Game files";
}
}
