#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""在独立构建目录扩展 Maxwell GLSL 发射器，不改变原仓库。"""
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
# Ampere 的 LOP3、PLOP3 都会降为寄存器形式的 LOP3。RZ 只丢弃整数结果，
# 不能丢弃条件结果。若输入和输出重叠，两种输出必须使用同一次求值。
replace('''        sprintf(t, "(%s)", e);
        set_reg(c, d, t);''',r'''        sprintf(t, "(%s)", e);
        int pd = (w >> 56) == 0x5b ? (int)bits(w, 48, 3) : PT;
        if (pd == PT) {
            set_reg(c, d, t);
        } else {
            // 固定的降级器只会为有条件输出的指令发射非零判断。
            if (bits(w, 36, 2) != 3) { fail(c, "unsupported LOP3 predicate"); return; }
            c->pred_used[pd] = 1;
            sp(&c->body, "    { uint logic_result = %s;\n", t);
            if (d != RZ) {
                c->reg_used[d] = 1;
                sp(&c->body, "      r%d = logic_result;\n", d);
            }
            sp(&c->body, "      p%d = (logic_result != 0u); }\n", pd);
        }''')
# 仅在矩阵程序中引入助手。按 32 路分组，复现原有的两次半精度舍入。
replace('    bool glsl; ', '    bool xc_matrix;\n    bool glsl; ')
replace('case 0x00: set_reg(c, d, "0u"); break;',
        'case 0x00: set_reg(c, d, c->glsl && c->stage==STAGE_COMPUTE ? "(gl_SubgroupInvocationID & 31u)" : "0u"); break;')
marker='    } else if (OPM(0xef10000000000000ull,'
replace(marker,r'''
    } else if (OPM(0xfc91000000000000ull,0xfffffff000000000ull)) {
        int b=bits(w,20,8), acc=bits(w,28,8);
        if(!c->glsl || c->stage!=STAGE_COMPUTE || a>242 || b>244 || d>244 ||
           (acc!=255 && acc>244)) { fail(c,"invalid packed matrix");return; }
        c->xc_matrix=true;
        c->reg_used[d]=c->reg_used[d+1]=1;
        sp(&c->body,"    { uvec2 z=xcMma(uvec4(%s,%s,%s,%s),uvec2(%s,%s),uvec2(%s,%s)); r%d=z.x; r%d=z.y; }\n",
           R(a),R(a+1),R(a+2),R(a+3),R(b),R(b+1),R(acc),R(acc==255?255:acc+1),d,d+1);
'''+marker)
marker='    sp(&s, "void main() {\\n");'
replace(marker,r'''    if(c->xc_matrix) sp(&s,
        "uvec2 xcMma(uvec4 a, uvec2 b, uvec2 acc) {\n"
        "  uint tid=gl_SubgroupInvocationID, col=(tid & ~31u)+8u*(tid & 3u);\n"
        "  for(uint i=0u;i<4u;i++) for(uint k=0u;k<2u;k++) {\n"
        "    vec2 l=unpackHalf2x16(subgroupShuffle(b[k],col+i));\n"
        "    vec2 h=unpackHalf2x16(subgroupShuffle(b[k],col+4u+i));\n"
        "    for(uint row=0u;row<2u;row++) {\n"
        "      vec2 p=unpackHalf2x16(subgroupShuffle(a[2u*k+row],(tid & ~3u)+i));\n"
        "      uint t=packHalf2x16(fma(vec2(p.x),vec2(l.x,h.x),unpackHalf2x16(acc[row])));\n"
        "      acc[row]=packHalf2x16(fma(vec2(p.y),vec2(l.y,h.y),unpackHalf2x16(t)));\n"
        "    }\n"
        "  }\n"
        "  return acc;\n"
        "}\n");
'''+marker)
# 仅接收已经核验的几何阶段布局。输入位置的索引可能与目标寄存器重叠。
replace('if (c->glsl && c->stage != STAGE_VERTEX) {  // no vertex outputs',
        'if (c->glsl && c->stage != STAGE_VERTEX && c->stage != STAGE_GEOMETRY) {  // no vertex outputs')
replace('        for (int i = 0; i < n; i++) attr_load(c, d + i, addr + 4 * i, NULL);',r'''
        if(c->stage==STAGE_GEOMETRY) {
            if(addr!=0x70 || n!=4 || d>251) { fail(c,"geometry input"); return; }
            sp(&c->body,"    { vec4 xcPos=gl_in[%s].gl_Position;\n",R((int)bits(w,39,8)));
            for(int i=0;i<4;i++) {
                c->reg_used[d+i]=1;
                sp(&c->body,"      r%d=floatBitsToUint(xcPos[%d]);\n",d+i,i);
            }
            sp(&c->body,"    }\n");
        } else for (int i=0;i<n;i++) attr_load(c,d+i,addr+4*i,NULL);''')
marker='    } else if (OPM(0xeff0000000000000ull,'
replace(marker,r'''
    } else if (OPM(0xfbe0000000000000ull,0xfff8000000000000ull)) {
        if(c->stage!=STAGE_GEOMETRY || bits(w,20,8)!=255) {fail(c,"geometry stream");return;}
        if(bits(w,39,1)) sp(&c->body,"    EmitVertex();\n");
        if(bits(w,40,1)) sp(&c->body,"    EndPrimitive();\n");
        if(d!=RZ) set_reg(c,d,R(a));
'''+marker)
marker='        case 0x12: set_reg(c, d, "0xbf800000u");'
replace(marker,'        case 0x1d: if(c->stage!=STAGE_GEOMETRY) {fail(c,"geometry invocation"); return;} set_reg(c,d,"uint(gl_InvocationID)"); break;\n'+marker)
marker='        sp(&s, "layout(local_size_x_id = 0,'
replace('    } else {\n'+marker,r'''    } else if (stage == STAGE_GEOMETRY) {
        sp(&s,"layout(triangles, invocations=1) in;\nlayout(triangle_strip,max_vertices=4) out;\n");
        for(int i=0;i<32;i++)
            if(c->out_attr_mask & (1u<<i)) sp(&s,"layout(location=%d) out vec4 v%d;\n",i,i);
    } else {
'''+marker)
# 每个转换线程只携带当前程序的 CB1 地址。不能让旧目标进入下个程序。
marker='static const char *cbuf_ref(Ctx *c, int idx, int64_t off, const char *dyn, char *buf) {'
replace(marker,r'''
static _Thread_local struct {
    uint32_t count,pairs[128];
} xc_brx;
void xc_branch_begin(const uint32_t* pairs,unsigned count) {
    xc_brx.count=count<=64?count:0;
    if(xc_brx.count) memcpy(xc_brx.pairs,pairs,2*count*sizeof(*pairs));
}
'''+marker)
replace('            memset(label, 1, end);',r'''            for(unsigned k=0;k<xc_brx.count;k++) {
                size_t dst=xc_brx.pairs[k*2+1]/8;
                if(dst>=end || !(dst%4)) fail(c,"invalid indirect branch label");
                else label[dst]=1;
            }''')
replace(r'''        sp(&c->body, "    { uint t = %uu + %s + 0x%08xu; if (((t >> 3) & 3u) == 0u) t += 8u; pc = t; continue; }\n", pc + 8, R(a),
           (uint32_t)sbits(w, 20, 24));''',r'''        if(!xc_brx.count) {fail(c,"missing indirect branch table");return;}
        sp(&c->body,"    { uint t=%s; pc=0u;\n",R(a));
        for(unsigned k=0;k<xc_brx.count;k++)
            sp(&c->body,"      if(t==%uu) pc=%uu;\n",xc_brx.pairs[2*k],xc_brx.pairs[2*k+1]);
        sp(&c->body,"      continue; }\n");''')
from xc_layout import apply
Path(sys.argv[2]).write_text(apply(text),encoding="utf-8",newline="\n")
