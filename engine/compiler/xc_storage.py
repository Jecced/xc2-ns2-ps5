# SPDX-License-Identifier: GPL-3.0-or-later
"""把 NVN2 的每个缓冲区描述符映射为单独的 Vulkan 存储缓冲区。"""
def storage(once,section):
    marker='static const char *cbuf_ref(Ctx *c, int idx, int64_t off, const char *dyn, char *buf) {'
    once(marker,r'''
static _Thread_local struct {
    unsigned begin,end,count,first,words[16];
} xc_storage;
void xc_storage_begin(unsigned begin,unsigned end,unsigned first) {
    xc_storage.begin=begin;
    xc_storage.end=end;
    xc_storage.first=first;
    xc_storage.count=0;
}
// 两个槽的置换也是逆置换。内部地址选择器不变，声明、访问和反射同时调整。
static unsigned xc_slot(unsigned i) {
    return xc_storage.count==2 && xc_storage.first==xc_storage.words[1] ? i^1u : i;
}
unsigned xc_storage_word(unsigned i) {
    return i<xc_storage.count?xc_storage.words[xc_slot(i)]:0;
}
'''+marker+r'''
    if(c->glsl && !idx && !dyn && off>=xc_storage.begin && off<xc_storage.end) {
        unsigned rel=(unsigned)off-xc_storage.begin;
        unsigned word=(xc_storage.begin+(rel&~15u))/4;
        unsigned i=0;
        while(i<xc_storage.count && xc_storage.words[i]!=word) ++i;
        if(i==16 || (rel&3) || (rel&15)>4) {
            fail(c,"invalid storage descriptor access");
            return "0u";
        }
        if(i==xc_storage.count) xc_storage.words[xc_storage.count++]=word;
        // 低字为相对字节地址，高字为独立槽号。计算地址时保留原来的 64 位加法。
        sprintf(buf,"%uu",(rel&4)?i+1:0);
        return buf;
    }
''')
    section('    if (info->uses_gmem) {\n        // The heap in one storage buffer,',
            '    bool tint=false;',r'''    if(info->uses_gmem) {
        for(unsigned i=0;i<xc_storage.count;++i)
            sp(&s,"layout(std430,set=1,binding=%u) %sbuffer XcStore%u{uint w[];} %s_s%u;\n",
               16*xc_stage+i,c->uses_gmem_store?"":"readonly ",i,xc_name,i);
        sp(&s,"uint xcLoad(uint tag,uint i){switch(tag){\n");
        for(unsigned i=0;i<xc_storage.count;++i)
            sp(&s,"case %uu:return i<uint(%s_s%u.w.length()) ? %s_s%u.w[i]:0u;\n",i+1,xc_name,xc_slot(i),xc_name,xc_slot(i));
        sp(&s,"default:return 0u;}}\n#define GLD(i) xcLoad(uint(ga>>32),i)\n");
        if(c->uses_gmem_store) {
            sp(&s,"void xcStore(uint tag,uint i,uint v){switch(tag){\n");
            for(unsigned i=0;i<xc_storage.count;++i)
                sp(&s,"case %uu:if(i<uint(%s_s%u.w.length())) %s_s%u.w[i]=v;break;\n",i+1,xc_name,xc_slot(i),xc_name,xc_slot(i));
            sp(&s,"default:break;}}\n#define GST(i,v) xcStore(uint(ga>>32),i,v)\n");
            sp(&s,"uint xcAtomic(uint tag,uint i,uint v){switch(tag){\n");
            for(unsigned i=0;i<xc_storage.count;++i)
                sp(&s,"case %uu:if(i<uint(%s_s%u.w.length())) return atomicAdd(%s_s%u.w[i],v);break;\n",
                   i+1,xc_name,xc_slot(i),xc_name,xc_slot(i));
            sp(&s,"default:break;}return 0u;}\n");
        }
    }
''')
    section('        sp(&c->body, "    { ulong ga = %s - 0x',
            '        static const char *const ld_small',r'''        if(!wide) {fail(c,"missing buffer selector");return;}
        sp(&c->body,"    { ulong ga=%s; bool ok=uint(ga>>32)>0u;\n",addr);
''')
    section('                if (size < 4)\n                    sp(&c->body, "      if (ok) { uint wi',
            '                else\n                    for (int k = 0; k < nw; k++)',
            '                if (size < 4) {fail(c,"sub-word storage write");return;}\n')
    section('        sp(&c->body,"    { ulong ga=((ulong(%s)<<32)',
            '        if(d!=RZ) {c->reg_used[d]=1;',r'''        sp(&c->body,"    { ulong ga=((ulong(%s)<<32)|ulong(%s))+ulong(%lld);\n",
           R(a+1),R(a),(long long)sbits(w,28,20));
        sp(&c->body,"    uint old=0u; if((ga&3ul)==0ul) old=xcAtomic(uint(ga>>32),uint(ga)>>2,%s);\n",
           R((int)bits(w,20,8)));
''')
    # 不能把高字的选择器位移到字下标中。
