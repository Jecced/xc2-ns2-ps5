"""保护已决定的事务。恢复失败时不清除工作文件。"""


def volume(s, once):
    s = once(s, '        recover(root);', '''        if (ec) return;
        recover(root);
        if (stdfs::exists(stdfs::path(s.root.string()+".commit"),ec) || ec) return;''')
    s = once(s, '    if (!p_ || !p_->journal) return;', '    if (!p_ || !p_->journal || !p_->ok) return;')
    s = once(s, 'if (!stdfs::exists(p_->marker, ec))', 'if (!stdfs::exists(p_->marker, ec) && !ec)')
    s = once(s, '        const int n = apply_marker(marker);', '''        const int n = apply_marker(marker);
        if (n<0) { NXLOG_E("fs","unfinished transaction retained"); return; }''')
    s = once(s, '    // Work folders and journals', '    if (ec) return;\n    // Work folders and journals')
    s = once(s, '    if (s.tomb.empty() && !stdfs::exists(s.work, ec)) return 0;', '''    if (!s.ok || stdfs::exists(s.marker,ec) || ec) return rc::kGenericFailure;
    if (s.tomb.empty() && !stdfs::exists(s.work, ec)) return ec ? rc::kGenericFailure : 0;''')
    s = once(s, '        std::string g = rel;', '        if (ec) return rc::kGenericFailure;\n        std::string g = rel;')
    s = once(s, '    for (const std::string& d : dirs) body', '    if (ec) return rc::kGenericFailure;\n    for (const std::string& d : dirs) body')
    for indent in (' '*12, ' '*8):
        old = 'if (h != INVALID_HANDLE_VALUE) {\n'+indent+'    FlushFileBuffers(h);\n'+indent+'    CloseHandle(h);\n'+indent+'}'
        new = 'if (h == INVALID_HANDLE_VALUE) return rc::kGenericFailure;\n'+indent+'const BOOL synced=FlushFileBuffers(h);\n'+indent+'CloseHandle(h);\n'+indent+'if (!synced) return rc::kGenericFailure;'
        s = once(s, old, new)
    s = once(s, '            stdfs::remove_all(root / u8(arg), ec);','            stdfs::remove_all(root / u8(arg), ec);\n            if (ec) return -1;')
    s = once(s, '            stdfs::create_directories(root / u8(arg), ec);','            stdfs::create_directories(root / u8(arg), ec);\n            if (ec) return -1;')
    s = once(s, '            if (stdfs::exists(a, ec)) {', '''            const bool source=stdfs::exists(a,ec);
            if (ec || (!source && !stdfs::is_regular_file(b,ec))) return -1;
            if (source) {''')
    s = once(s, '    in.close();\n    stdfs::remove(marker, ec);\n    return n;', '''    if (!in.eof() || in.bad() || root.empty() || work.empty()) return -1;
    in.close();
    stdfs::remove(marker, ec);
    return ec ? -1 : n;''')
    return s
