// SPDX-License-Identifier: GPL-3.0-or-later
#include "../engine/pipeline.hpp"
#include <cassert>
#include <filesystem>
#include <fstream>
#include <unistd.h>

int main() {
    namespace fs=std::filesystem;
    using namespace xc::ps5;
    SnapshotSchedule schedule;
    assert(schedule.due(false,false,1));
    assert(!schedule.due(true,false,1));
    assert(schedule.due(true,true,1));
    assert(!schedule.due(true,false,32));
    assert(schedule.due(true,false,33));
    for (int i=0;i<4;i++) assert(!schedule.due(true,false,34));
    assert(schedule.due(true,false,34));
    assert(schedule.due(false,false,34));
    auto root=fs::temp_directory_path()/("xc-pipe-"+std::to_string(getpid()));
    assert(fs::create_directory(root));
    auto path=root/"pipeline";
    auto file=path.c_str();
    PipelineKey key{{32,1,100,200,{1,2}},300};
    std::array<uint8_t,64> bytes{};
    std::memcpy(bytes.data(),&key.header,sizeof key.header);
    std::unique_ptr<uint8_t[]> storage;
    assert(key.restore(file,storage).empty());
    assert(key.persist(file,bytes)!=xc::WriteResult::failed);
    assert(key.restore(file,storage).size()==bytes.size());
    auto other=key;
    other.schema++;
    assert(other.restore(file,storage).empty() && !storage);
    bool supplement=true;
    assert(other.restore_parts(file,storage,0,supplement).empty() && !supplement);
    assert(other.restore_parts(file,storage,key.schema-1,supplement).empty() && !supplement);
    assert(other.restore_parts(file,storage,key.schema,supplement).size()==bytes.size() && supplement);
    auto newer=root/"upgraded";
    assert(other.persist(newer.c_str(),bytes)!=xc::WriteResult::failed);
    assert(other.restore_parts(newer.c_str(),storage,key.schema,supplement).size()==bytes.size() && !supplement);
    auto wrong=other;
    wrong.driver++;
    assert(wrong.restore_parts(file,storage,key.schema,supplement).empty() && !supplement);
    wrong=other;
    wrong.header.uuid.back()++;
    assert(wrong.restore_parts(file,storage,key.schema,supplement).empty() && !supplement);
    other=key;
    other.driver++;
    assert(other.restore(file,storage).empty() && !storage);
    other=key;
    other.header.uuid.back()++;
    assert(other.restore(file,storage).empty() && !storage);
    assert(other.persist(file,bytes)==xc::WriteResult::failed);
    std::ofstream(path.string()+".writing")<<"old";
    bytes.back()=7;
    assert(key.persist(file,bytes)!=xc::WriteResult::failed);
    assert(fs::file_size(path.string()+".writing")==3 && key.restore(file,storage).back()==7);
    assert(key.restore(file,storage).size()==bytes.size());
    std::fstream(path,std::ios::binary|std::ios::in|std::ios::out).seekp(-1,std::ios::end).put(1);
    assert(key.restore(file,storage).empty());
    other=key;
    ++other.schema;
    assert(other.restore_parts(file,storage,key.schema,supplement).empty() && !supplement);
    fs::resize_file(path,xc::cache_header_size+sizeof(PipelineHeader)-1);
    assert(key.restore(file,storage).empty());
    fs::resize_file(path,cache_limit+xc::cache_header_size+1);
    assert(key.restore(file,storage).empty() && !storage);
    fs::remove_all(root);
}
