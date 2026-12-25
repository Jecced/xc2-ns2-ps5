# SPDX-License-Identifier: GPL-3.0-or-later
"""在构建目录生成 XC2 专用布局，按 nvn_shaders.cpp 的 derive_meaning 对齐。"""
def apply(text):
    def once(a,b):
        nonlocal text
        if text.count(a)!=1:
            raise ValueError(a)
        text=text.replace(a,b)

    def section(begin,end,code):
        i=text.index(begin)
        j=text.index(end,i)
        once(text[i:j],code)

    # NVN2 的 24 号常量库暂存于 Maxwell 的 17 号。此布局只用于 3.0.1。
    once("    int set = stage == STAGE_FRAGMENT ? 1 : 0;",r'''
    const int xc_stage=stage==STAGE_FRAGMENT?1:stage==STAGE_GEOMETRY?2:0;
    const char* xc_name=stage==STAGE_VERTEX?"vp":stage==STAGE_FRAGMENT?"fp":stage==STAGE_COMPUTE?"cp":"gp";
    int set=1;''')
    section('        sp(&s, "layout(std140, set = %d, binding = %d) uniform CB',
            '    }\n    info->writes_gmem',r'''        int bank=i==17?24:i;
        int binding=bank<18?xc_stage*18+1+bank:91+xc_stage*14+bank-18;
        sp(&s,"layout(std140,set=0,binding=%d) uniform CB%d {uvec4 values[%u];} %s_c%d;\n"
              "#define cb%d %s_c%d.values\n",binding,i,n,xc_name,bank,i,xc_name,bank);
''')
    # 原来的调色仅由 Savage Wind 的宿主写入。分辨率数据使用 XC2 的 0x570 字节布局。
    section('    if (c->uses_rscale) {  // (vertex shaders too:',
            '        // size of level l as',r'''    bool tint=false;
    int nt=0,ni=0;
    int slots[32]={0};
    for(int i=0;i<info->ntex;i++)
        slots[i]=info->tex[i].is_image?ni++:nt++;
    if(c->uses_rscale) {
        sp(&s,"layout(std140,set=0,binding=0) uniform XcSupport {"
              " ivec4 alpha; ivec4 bgra[8]; vec4 inv; vec4 viewport;"
              " ivec4 count; vec4 scale[73]; ivec4 tfe; ivec4 vertices; } support_buffer;\n"
              "vec4 xcScale(int i){int p=0; switch(i){\n");
        for(int i=0;i<info->ntex;i++) {
            if(info->tex[i].is_image) continue;
            sp(&s,"case %d:p=%d%s;break;\n",i+1,slots[i]+1,
               stage==STAGE_VERTEX?"+support_buffer.count.x":"");
        }
        sp(&s,"default:break;} float f=support_buffer.scale[clamp(p,0,72)].x;"
              "return vec4(f,f,0.0,0.0);}\n");
        info->uses_rscale=true;
    }
    for(int i=0;i<info->ntex;i++){
        ShaderTexture *t=&info->tex[i];
        int image=t->is_image;
        int binding=xc_stage*(image?32:128)+slots[i];
        const char* suffix=image && t->image_format==IMGFMT_TYPED?"f":"";
        sp(&s,"#define t%d%s %s_%s_%s_%X\n",i,suffix,xc_name,image?"i":"t",
           stage==STAGE_COMPUTE?"cb0":"tcb",t->handle_offset/4);
        if(image) {glsl_image_decl(&s,3,binding,i,t);continue;}
        sp(&s,"layout(set=2,binding=%d) uniform %s t%d;\n",binding,glsl_sampler_type(t),i);
''')
    once("static void glsl_image_decl(Str *s, int set, int i,", "static void glsl_image_decl(Str *s, int set, int binding, int i,")
    # 已核对的格式化图像使用浮点视图。原子操作仍按各自的有符号或无符号格式声明。
    section('        static const char *const kinds[3][2]', '        return;\n    }\n    static const char *const fmt[]',
            r'''        sp(s,"layout(set=%d,binding=%d) uniform image%s t%df;\n",set,binding,dim,i);
''')
    once('set, 32 + i, fmt[t->image_format]', 'set, binding, fmt[t->image_format]')
    section('    sp(&c->body, "      if (inb) { uvec4 v = uvec4(', '\n}',r'''    sp(&c->body, "      if(inb) imageStore(t%df, sc, uintBitsToFloat(uvec4(%s,%s,%s,%s)));\n    }\n",
       slot,D[0],D[1],D[2],D[3]);''')
    section('        sp(&c->body,"      uvec4 v=uvec4(0u); if(inb)', '        for(int i=0,rd=d;',r'''        sp(&c->body,"      uvec4 v=inb?floatBitsToUint(imageLoad(t%df,sc)):uvec4(0u);\n",slot);
''')
    # NVN 的一维采样用二维视图，补出的第二个坐标必须为零。
    once('    int type = t->type;\n    bool cube = type == TEXTYPE_CUBE || type == TEXTYPE_CUBE_ARRAY;\n    int n = (type == TEXTYPE_1D',
         '''    int type = t->type;
    const char* padded[2]={co[0],"0.0"};
    if(type==TEXTYPE_1D) { type=TEXTYPE_2D; co=padded; }
    bool cube = type == TEXTYPE_CUBE || type == TEXTYPE_CUBE_ARRAY;
    int n = (type == TEXTYPE_1D''')
    once('        if(image) {glsl_image_decl(&s,3,binding,i,t);continue;}',
         '''        if(image) {glsl_image_decl(&s,3,binding,i,t);continue;}
        if(t->type==TEXTYPE_1D) t->type=TEXTYPE_2D;''')
    from xc_storage import storage
    storage(once,section)
    return (text.replace("rscale[%d]", "xcScale(%d)").replace("rscale[0]", "xcScale(0)")
                .replace("uint(ga >> 2)", "(uint(ga) >> 2)"))
