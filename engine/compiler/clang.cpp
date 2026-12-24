// SPDX-License-Identifier: GPL-3.0-or-later
// 参考 Savage Wind ps5-v0.2.1 的进程内编译。输入仅限本程序生成的无外部包含 C 源码。
#include "clang.hpp"
#include <clang/CodeGen/CodeGenAction.h>
#include <clang/Frontend/CompilerInstance.h>
#include <clang/Frontend/TextDiagnosticPrinter.h>
#include <clang/Lex/PreprocessorOptions.h>
#include <llvm/Support/TargetSelect.h>
#include <llvm/Support/VirtualFileSystem.h>
#include <mutex>

namespace xc::compiler {
bool object(const std::string& code, std::vector<char>& out, std::string& why) {
    out.clear();
    why.clear();
    if (code.empty() || code.size()>32*1024*1024 || code.find('\0')!=code.npos) {
        why="invalid unit";
        return false;
    }
    static std::once_flag initialized;
    std::call_once(initialized, [] {
        LLVMInitializeX86TargetInfo();
        LLVMInitializeX86Target();
        LLVMInitializeX86TargetMC();
        LLVMInitializeX86AsmPrinter();
        LLVMInitializeX86AsmParser();
    });
    llvm::raw_string_ostream diagnostics(why);
    clang::CompilerInstance cc;
    cc.createDiagnostics(new clang::TextDiagnosticPrinter(diagnostics, new clang::DiagnosticOptions()));
    auto opts=std::make_shared<clang::CompilerInvocation>();
    const char* args[]={"-triple","x86_64-sie-ps5","-emit-obj","-target-cpu","x86-64-v3",
        "-mrelocation-model","pic","-pic-level","2","-ffunction-sections","-fdata-sections",
        "-fno-plt","-funwind-tables=2","-femulated-tls","-fvisibility=hidden",
        "-fdenormal-fp-math=ieee","-fgnuc-version=4.2.1","-fdeclspec","-std=gnu11",
        "-O1","-Wno-unused-label","-ferror-limit","5","-x","c","/xc/unit.c"};
    if (!clang::CompilerInvocation::CreateFromArgs(*opts,args,cc.getDiagnostics())) return false;
    opts->getFrontendOpts().DisableFree=false;
    opts->getCodeGenOpts().DisableFree=false;
    cc.setInvocation(opts);
    auto fs=llvm::makeIntrusiveRefCnt<llvm::vfs::InMemoryFileSystem>();
    if (!fs->addFile("/xc/unit.c",0,llvm::MemoryBuffer::getMemBufferCopy(code))) return false;
    cc.createFileManager(fs);
    llvm::SmallVector<char,0> bytes;
    cc.setOutputStream(std::make_unique<llvm::raw_svector_ostream>(bytes));
    clang::EmitObjAction action;
    if (!cc.ExecuteAction(action) || bytes.size()<64 ||
        std::memcmp(bytes.data(),"\x7f" "ELF\x02\x01",6) ||
        bytes[16]!=1 || bytes[17]!=0 || bytes[18]!=62 || bytes[19]!=0) return false;
    out.assign(bytes.begin(),bytes.end());
    return true;
}
}
