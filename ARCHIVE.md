# 3onjme 曲库验收

以本地 retro_tones 为验收母集。保留所有路径及重复项，按 SHA‑256 复用相同输入的解析结果。未解压的备份 ZIP、软件和音色库不在统计中。仓库只发布脚本、计数和回归样本摘要，不发布铃声、原版 DLL 或私人目录。

## 四层检查

1. 文件清点。以文件头区分 MMMD、melo、mfmp 和 ma3a。MMMD 的 CNTI 类型和轨道结构分别记录，原始字节标记只用于检索。机型目录与扩展名都不能单独证明芯片型号。
2. 读谱。C 解析器对每个独立 MMMD 输入只运行一次。parsed 表示读取完成，skipped 表示解析阶段主动跳过的项目数。播放时还可能遇到其他不支持的事件。损坏文件、故意构造的错误测试和超出支持范围的变体均保留。
3. 指令。对照原版 x86 音源逐通道核对归一化 FM 指令。波表和 PCM 声部不在这份指令日志里。纯采样曲可能只有 FM 初始化指令。
4. 整曲。针对标记为 pcm+fm 的用例，在相同分块边界逐块比较 FM 状态，再逐帧比较左右声道 PCM。命令行播放器生成的 WAV 摘要可在无原版 DLL 的环境下回归。只有 commands 标记的行，其 WAV 哈希只记录当前实现的基线。

## 复现

使用 Python 3.10 以上，在仓库根目录运行。将 $archive 设置为含 retro_tones 的目录。以下输出文件和筛选目录应使用新名字。

```powershell
python inventory_smaf.py $archive catalog.csv
python filter_variants.py catalog.csv filters
gcc -std=c11 -O3 -DSMAF_ARCHIVE_CHECK -shared native/hps.c native/ma2.c -lm -o native/archive_parser.dll
python archive_parse.py $archive catalog.csv native/archive_parser.dll coverage.csv
python archive_replay.py $archive catalog.csv
```

安装 [参考对照环境](native/README.md) 后可运行 `python archive_replay.py $archive catalog.csv --live`。脚本按 [固定清单](native/archive_checks.csv) 查找本地同哈希文件并重新比较。缺曲、哈希变动、原版执行失败和状态不一致都会使测试失败。

## 首轮样本

从 unzipped_index.csv 按机型、扩展名各抽最多四首，加入雅马哈示例，再按 CNTI、轨道类型、附加块和厂商分散选曲。先抽取 49 款机型的 49 首，覆盖 33 个品牌。29 首早期格式分别测 MA‑2 和 MA‑3，另 20 首测 MA‑3。补充 Yamaha MA‑3 middleware test audio 下 MA‑1 目录全部 8 首，各测两种模型。这个集合侧重格式覆盖，不估算全库成功率。

94 组均通过指令对照，共 145,998 条。选取较短样本、独立音频轨和部分初测失败样本进行整曲对照，含 MA‑1 测试曲的全部 16 组。前期 53 组通过。第 102 批把仅有指令对照的 7 组 MA2、8 组 MA3 提升到整曲对照，第 103 批又完成 4 组 MA2、7 组 MA3，第 107 批补入 3 组 MA2 和 4 组 MA3，第 110 批增加 4 组 MA3。第 111 批各增加 1 组 MA2 和 MA3。第 112 批补齐最后 2 组 MA3。固定集 94 组整曲均通过，覆盖 57 份不同输入、54,582,081 帧。Ubiquam U105 的 Sound_34.mmf 仍报告跳过一项，已验证该曲输出一致。MA‑1 结果衡量 MA‑2/3 的旧格式兼容性，尚未用独立的 MA‑1 芯片或音源对照。

## MLD 线索

只读取 melo 头部的 supt 字段判定制作工具，忽略音频数据里偶然出现的 MA3 字符。两份 NEC N703iD 文件带有 WMC-MA3 Ver.1.0.0，标题为 se_changepiece 和 se_select。两者均被原版 MA‑3 SMAF 入口拒绝。另有 16 份同结构候选。筛选要求 trac 内存在 FF FF、合法的两字节长度和 11 01 F0 07 00 01 前缀，后续两字节按大端读取为候选采样率。这里只核对消息边界，未完整解释 MFi 事件和音色。不能据此断言使用了某款芯片。

71 个 ma3a 容器带 info、init、sequ 等块，部分有 strm。它们与 melo 和 MMMD 分开跟踪。变体清单同时保留 mfmp、扩展名不符的 MMMD 和缺少 MMMD 签名的 .mmf 文件。

## 本地快照统计

清点 166,759 个文件，无读取失败。按文件头统计，MMMD 75,812 份、melo 1,345 份、mfmp 805 份、ma3a 71 份。154 个 .spf 和一个 .mid 有 MMMD 签名。

| MMMD 统计方式 | 输入 | 解析完成 | 其中解析阶段无跳过项 | 拒绝 |
|---|---:|---:|---:|---:|
| 按路径 | 75,812 | 73,936 | 35,825 | 1,876 |
| 按内容去重 | 29,233 | 27,786 | 10,431 | 1,447 |

主要阻塞为 1,005 份 0x39 / MTR03 和 251 份 0xF0 类型的独立输入。后续按类型扩大参考对照，保留失败和跳过项。现有数据不足以宣称全库播放兼容。

## 第 112 批 MA3 波表关音

现代 H-MP520 的 12-Music.mmf 在 13,344 ms 出现首个影响后续分配的关音差异。第 651,840 帧（13,580 ms）重触发时，原版复用 WT 0，旧模型选了 WT 4，左右声道各差 3。

原版跟踪的是每个通道与原始音符的触发记录，关音时先取最近的一条。抢占鼓组物理槽时，查找用的是槽里保存的基准音高。基准音高和原始音符不一致时，旧记录可能保留到槽被其他音符复用之后。纯 C 实现按这个规则分开处理定时关音、逻辑音符和物理槽。

新输出与原版的 2,285,760 帧逐字节一致，FM 快照与原有指令记录保持不变。仅此曲更新 WAV 摘要。94 组固定曲目回归及 X300、J-SH010 专项均通过。固定集覆盖范围不代表全库。
