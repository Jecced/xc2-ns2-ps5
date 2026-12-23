# XC2Pack 分块格式和复测

## 生成与切换

使用 Python 3.14 或更高版本。只处理本地自备的增强版 3.0.1 单文件 NUP。输入从头到尾只读，无需提前解包。输出目录需要至少能容纳一个新包，文件系统需支持单个 31 GB 文件和同目录硬链接。

```powershell
python -B -X utf8 tools/xc2pack.py D:\games\input.nup D:\games\input.xc2pack
python -B -X utf8 tests/xc2pack.py
```

转换器先写独立的 `.partial` 文件，回读通过后才发布。已有输出或临时文件时直接停止，不覆盖同名文件。主归档数据与原包目录中的 SHA-256 核对，主归档之外的数据区按原字节比对。校验检测传输和存储错误，不能证明未知来源可信。转换结果含原始游戏内容，只作本机自用，禁止提交。

退出应用后，将完整文件作为 `/data/xc2-ns2-ps5/input.xc2pack` 放入可写根目录。也可只保留旧版 `input.nup`。新程序优先打开分块包，文件存在但损坏时不会改用原包。回退时先退出应用，把分块包移出这个文件名，再保留或恢复 `input.nup`。配置、存档与着色器目录独立。启动日志中的 `XC2Pack direct` 或 `NUP direct` 标明实际使用的输入。

分块包与原包各自使用同名后缀的按键识别缓存和启动缓存。主归档通过块表直接定位，不再建立整条 Zstd 流的定位表，也不写入启动读取缓存。其他压缩文件沿用原包逻辑。分块模式下主归档的 `indexed_mib=0` 属于预期。

## 磁盘布局

所有多字节整数为小端。版本 1 的前四个字节为 `58 43 50 01`。保留原包目录层次及内容标识，更新目录摘要、总长度和主归档之后的条目偏移，头部偏移 96 写入目录 CRC32。仅本体根目录的 `bf2.ard` 使用编码 2，其余条目保留原编码。该格式由本项目读取，不能直接改名为 NUP。

主归档起点有 32 字节头，紧接按原始块号排列的索引，再接连续的数据区。

| 偏移 | 类型 | 含义 |
|---|---|---|
| 0 | 4 字节 | `XCB1` |
| 4 | u32 | 未压缩块大小 262144 |
| 8 | u32 | 块数，原始长度除以块大小向上取整 |
| 12 | u32 | 整张块索引的 CRC32 |
| 16 | u64 | 原始长度 |
| 24 | u64 | 包含头、表和数据的总长度 |

每块索引 16 字节，依次为相对主归档起点的偏移 u64、存储长度 u32、展开后 CRC32 u32。末块按剩余字节截短。存储长度等于展开长度时按原文读取，更短时解码单个独立 Zstd 帧。块表必须从索引末端连续排列，最后一块必须刚好结束于归档末端。

每个请求由前台处理首块，后台线程在跨块或读到块尾时提前取后续块，待处理队列最多四项。重复请求共享同一份未完成的数据。缓存最多 256 项，完整块数据约 64 MiB，另有在途任务、解码临时空间及索引。数据通过 CRC 后才能复制到来宾缓冲区。启动日志中的 `chunk_requests` 是完成的请求数，`chunk_hits` 包括等待已有任务的访问，`chunk_failed` 统计解码、读取或校验失败。平均和最大耗时以微秒计，包括等待和复制。

## 在 Linux 环境复测

先按现有引擎构建流程准备工作目录和 PS5 SDK。下列验证使用仓库外的私有根目录，里面同时有原包、分块包和旧目录版。只有本地逐字节对照及延迟比较需要旧目录。将 `run` 设为尚未使用的编号。

```bash
set -eu
run=162
bash tools/package-probe.sh "$work" "$private/input.xc2pack" "$run"
out="$work/probe-$run"
lib="$work/port/ps5base/third_party/zstd/lib"
for test in seek read_latency; do
  c++ -std=c++20 -O3 -DZSTD_DISABLE_ASM -pthread -Iengine -I"$lib" \
      "tests/$test.cpp" engine/pack.cpp engine/seek.cpp "$out/zstd.a" -o "$out/$test"
done
XC_TEST_FULL_CHUNKS=1 "$out/seek" "$private" "$out/temp.seek" "$private/input.xc2pack"
"$out/read_latency" "$private" "$out/temp.seek" "$private/input.xc2pack"
"$out/read_latency" "$private" "$out/temp.seek"
```

不要给分块测试设置 `XC_TEST_SPARSE`。该选项只适用于原包。延迟测试使用固定的请求顺序并交替读取目录版与被测包，不会清空操作系统文件缓存。
