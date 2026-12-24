#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""仅在隔离的编译验证中扩展 Maxwell GLSL 发射器，不改变原仓库。"""
from pathlib import Path
import hashlib
import sys
raw=Path(sys.argv[1]).read_bytes()
if hashlib.sha256(raw).hexdigest()!="25ee940f28c27e4a261d0bf7c02021fcaa4b19f0fbf0fa26257abbf145d3c385":
    raise ValueError("未知 Maxwell 转换器版本")
text=raw.decode("utf-8")
def replace(marker,replacement):
    global text
    if text.count(marker)!=1:
        raise ValueError(marker)
    text=text.replace(marker,replacement)

replace('if (c->stage != STAGE_COMPUTE || !c->glsl) { fail(c, "%s outside',
        'if ((c->stage != STAGE_COMPUTE && !(c->stage==STAGE_FRAGMENT && (!strcmp(what,"suatom") || !strcmp(what,"suld.p") || !strcmp(what,"sust")))) || !c->glsl) { fail(c, "%s outside')
replace('    "#version 460\\n"',r'''    "#version 460\n"
    "#extension GL_KHR_shader_subgroup_ballot : require\n"
    "#extension GL_KHR_shader_subgroup_vote : require\n"
    "#extension GL_EXT_shader_image_load_formatted : enable\n"''')
replace('binding = %d) writeonly uniform %simage','binding = %d) uniform %simage')
marker='    } else if (OPM(0xeb18000000000000ull,'
replace(marker,r'''
    } else if (OPM(0xeb08000000000000ull,0xfff8000000000000ull)) {
        int type=su_type((int)bits(w,33,3)), mask=(int)bits(w,20,4);
        if(!su_check(c,w,"suld.p",type)) return;
        int slot=img_slot(c,(uint32_t)bits(w,36,13),type,IMGFMT_TYPED,false);
        if(c->fail) return;
        c->uses_rscale=true;
        char var[16];
        snprintf(var,sizeof var,"t%df",slot);
        su_coords(c,a,type,var,0);
        sp(&c->body,"      uvec4 v=uvec4(0u); if(inb) { float k=rscale[%d].z;\n",slot+1);
        sp(&c->body,"      if(k==1.0) v=imageLoad(t%du,sc); else if(k==2.0) v=uvec4(imageLoad(t%di,sc)); else v=floatBitsToUint(imageLoad(t%df,sc)); }\n",slot,slot,slot);
        for(int i=0,rd=d;i<4 && rd<RZ;i++) if(mask&(1<<i)) {
            c->reg_used[rd]=1;
            sp(&c->body,"      r%d=v[%d];\n",rd++,i);
        }
        sp(&c->body,"    }\n");
    } else if (OPM(0xed01000000000000ull,0xffff000000000000ull)) {
        if((c->stage!=STAGE_COMPUTE && c->stage!=STAGE_VERTEX) || !c->glsl || a>=254) {fail(c,"global atomic mode");return;}
        c->info->uses_gmem=true;
        c->uses_gmem_store=true;
        sp(&c->body,"    { ulong ga=((ulong(%s)<<32)|ulong(%s))+ulong(%lld)-0x%llxul;\n",
           R(a+1),R(a),(long long)sbits(w,28,20),(unsigned long long)maxwell_gmem_base);
        sp(&c->body,"    uint old=0u; if(ga < 0x%llxul && (ga & 3ul)==0ul){ uint wi=uint(ga>>2); uint v=%s;\n",
           (unsigned long long)maxwell_gmem_size,R((int)bits(w,20,8)));
        if(maxwell_gmem_split)
            sp(&c->body,"    if(wi<GSPLIT) old=atomicAdd(gmem_.w[wi],v); else old=atomicAdd(gmem2_.w[wi-GSPLIT],v);\n");
        else sp(&c->body,"    old=atomicAdd(gmem_.w[wi],v);\n");
        sp(&c->body,"    }\n");
        if(d!=RZ) {c->reg_used[d]=1; sp(&c->body,"    r%d=old;\n",d);}
        sp(&c->body,"    }\n");
    } else if (OPM(0xec00000000000000ull,0xff00000000000000ull)) {
        int op=(int)bits(w,52,4);
        if(!c->glsl || c->stage!=STAGE_COMPUTE || op>2 || bits(w,28,2)) { fail(c,"shared atomic mode"); return; }
        c->uses_shared=true;
        const char* names[]={"atomicAdd","atomicMin","atomicMax"};
        sp(&c->body,"    { uint prev=%s(smem[((%s >> 2) + %uu) & %uu], %s);\n",
           names[op],R(a),(unsigned)bits(w,30,22),c->smem_words-1,R((int)bits(w,20,8)));
        if(d!=RZ) {c->reg_used[d]=1; sp(&c->body,"    r%d=prev;\n",d);}
        sp(&c->body,"    }\n");
    } else if (OPM(0x50d8000000000000ull,0xfff8000000000000ull)) {
        int mode=(int)bits(w,48,2),pd=(int)bits(w,45,3);
        if(!c->glsl || mode>2) {fail(c,"vote mode");return;}
        const char* vote[]={"subgroupAll","subgroupAny","subgroupAllEqual"};
        sp(&c->body,"    { bool bit=%s;\n",P((int)bits(w,39,3),bits(w,42,1)));
        if(d!=RZ) {c->reg_used[d]=1; sp(&c->body,"    r%d=subgroupBallot(bit).x;\n",d);}
        if(pd!=PT) {c->pred_used[pd]=1; sp(&c->body,"    p%d=%s(bit);\n",pd,vote[mode]);}
        sp(&c->body,"    }\n");
'''+marker)
Path(sys.argv[2]).write_text(text,encoding="utf-8",newline="\n")
