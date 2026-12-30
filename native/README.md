# MA2357 独立 C11 模型

## v0.3.0 公开构建

Windows x64 版本在仓库根目录构建，使用 MinGW GCC、GNU ar、Git 和 Python 3.10 或更高版本。下列命令适用于新检出的源码，输出文件应尚不存在。构建脚本在临时目录应用修复，保留单独的基准渲染器。公开版只在明确给出 `--ssc FILE` 时从外部读取 MA1 音色。

```powershell
.\native\build.ps1
python -B native/build_ma123.py --public --output native/ma123.exe
python -B native/build_ma1track.py --public --output native/ma1track.exe
python -B smoke_ma123.py
python -B smoke.py
```

在 Windows 发布包根目录运行以下命令。MA1 输出 48 kHz 单声道，MA2 输出 44.1 kHz 双声道，MA3 输出 48 kHz 双声道。WAV 目标只能是新文件。

```powershell
.\native\ma123.exe --ma1 --check input.mmf
.\native\ma123.exe --ma1 --ssc "SscMA1_121.exe" input.mmf new.wav
.\native\ma123.exe --ma2 input.mmf song.wav
.\native\ma123.exe --ma3 --check phrase.spf
.\native\ma1track.exe --ssc "SscMA1_121.exe" --check numbered.mmf
```

`ma123.exe` 的 `--check` 模式在标准输出报告结果。`--pcm` 向二进制管道发送交错的有符号 16 位小端 PCM，状态送到标准错误。两种模式都可以用 `-` 从标准输入读入一个完整文件，上限 16 MiB。显式 `--unchecked` 会关闭 MA2、MA3 乐句校验，不用于严格验收。

| 退出值 | ma123 检查或 PCM 模式 | ma1track |
|---|---|---|
| 0 | 有声且无跳过 | 有声且无省略警告 |
| 1 | 输入、载入或渲染失败 | 文件、音色、转换或渲染失败 |
| 2 | 参数错误 | 参数错误 |
| 3 | 有声但有跳过 | 有音高省略警告 |
| 4 | 静音 | 静音 |

`ma1track.exe` 仅用于编号为 MTR01 的单轨，必须提供 `--ssc FILE`。可传入本地 SSC-MA1 1.21 或对应的 1,664 字节音色表。运行时只读取数据，不执行转换器。去掉 `--check` 并在输入文件后追加新 WAV 路径即可导出。

`ma123.exe` 的 WAV 模式保留独立渲染器的退出行为。判断跳过或静音应使用 `--check`。独立渲染器及静态库保留原验收版本，统一播放器另含 HPS 空槽、同刻关音和 MA1 掉电保护修复。

## 使用

在 native 目录运行。已有 Windows x64 可执行文件和 MinGW 静态库。重新构建只需 gcc 和 ar，PowerShell 脚本 build.ps1 会构建并运行 test.c。也可以直接使用以下命令。

```
gcc -O3 -std=c11 ma2.c ma_adpcm.c ma_ports.c hps.c -lm -o ma2render
ma2render.exe ..\samples\deflemask.mmf demo.wav demo.txt demo.bin
ma2render.exe --ma3 ..\samples\Beauty.mmf demo3.wav
```

输出文件必须使用新名字。WAV 为有符号 16 位立体声。MA‑2 输出 44100 Hz，MA‑3 输出 48000 Hz。事件日志和二进制状态文件可省略。渲染无需 Python、Unicorn 或雅马哈 DLL。波形、增益曲线、音色及部分采样来自原 DLL，已放入 tables.inc。

## 集成

包含 ma2.h，创建 ma2 实例并调用 ma2_init。MA‑3 复用同一状态和控制接口，使用 ma3_mix 或 ma3_render。每个实例独立。波表和 PCM 输入由调用者保留至播放结束或替换。下例生成一小段 48 kHz 立体声。

```c
ma2 m;
int16_t stereo[2048];
ma2_init(&m);
ma2_voice(&m.fm[0], ma2_preset(0), 81);
ma2_pitch(&m.fm[0], 4, 682, 65536);
ma2_pan(&m.fm[0], 64);
ma2_volume(&m.fm[0], 0);
ma2_key(&m.fm[0], 1);
ma3_render(&m, stereo, 1024);
```

ma2_mix 和 ma3_mix 向两个 int32_t 缓冲累加，调用者负责清零。render 输出限幅后的交错采样。HPS 的 waveOut 另有总增益，参见 hps.c 的 ma2_output 调用。单次处理以 64 帧为上限分块，LFO 在块边界更新。要求逐位一致时应保持相同的命令和分块边界。

- ma2.c 实现 32 个 FM 槽、8 种算法、8 个 WT 槽和 2 路 PCM。MA‑3 的音高倍率、失谐、包络、LFO 步长和 WT 速率换算有独立分支。
- hps.c 支持未压缩 HPS、最多 4 条 MTR 和一条 4 或 8 kHz 单声道 ATR。支持 VMA 自定义 FM 音色、部分寄存器扩展和起播标记。未完整覆盖其他 SMAF 变体、效果、循环及所有控制器。skipped 只统计明确跳过的部分，不能作为兼容性证明。
- ma_adpcm.h 提供四代共享的逐半字节解码。ma_adpcm.c 实现 MA‑5 单声道、双声道 256 样本环形缓存与 16384 样本流缓存。短缓存跨步重复使用给定源半字节，长缓存逐个读取。
- ma_ports.c 支持 MA‑5 的地址选择及数据端口 0、1，MA‑7 的 0、1、4 至 9、11 至 14。未实现的端口返回 0。整曲预览由 ma57render.c 和 ma_score.c 提供，端口测试与整曲对照的覆盖范围见[五代特性与实现一览](../FEATURES.md)。

## 状态追踪

事件文本每行用空格分隔。首列 0 表示输出块，第二列是帧数。其他行第二列是通道号，首列 1 至 6 依次为按键、衰减、声像、颤音、音高、音色，8 表示延音。按键值 1、0、255 对应开音、释放、强制停止。

Mobile Standard 支持单条 MTR 的压缩和未压缩序列、部分自定义 FM 和 WT 音色、弯音及控制器。Mtsp 单声道 ADPCM 支持仍属实验性，采样映射和增益尚未全面验证。以输出的 fm_slots 为准，32 槽时用 state_dump.exe song.bin 0 32，每块 13696 字节。

HPS 每条输出块记录对应 bin 中连续 6848 字节，为混音后 16 个 HPS FM 通道的快照。块号和槽号都从 0 计，字节位置为 (块号 × 16 + 槽号) × 428。多字节字段按小端读取。

| 通道内字节偏移 | 内容 |
|---|---|
| 0、4、9、10 | 待处理标志、算子数、算法、按键模式 |
| 11、12、16、24 | 八度、F 数、Q16 比率、重触发清零开关 |
| 28 + 84 × 算子号 | 算子记录起点 |
| 算子内 20、28、32、68 | 包络阶段、相位增量、相位、包络电平 |
| 算子内 76、80 | 调幅后的增益与调频后的相位增量 |
| 396、404、408、412 | 基础相位增量、LFO 相位、左右增益 |

快照中的波形地址与算法入口是比较用的 32 位标识，不作为宿主指针使用。MA‑3 比对会归一化这些地址。WT 也归一化样本指针。

## 实测边界

corpus.csv 与 corpus3.csv 分别列出 26 首 DefleMask YMU759 文件，每代 253702 条归一化 FM 指令。逐通道比较毫秒时间、参数与顺序，固定比率 65536 合并到音高命令中。未比较不同通道之间的全局顺序。

wave_checks.csv 记录 16 组整曲验证和 SHA‑256，其中 MA‑2 有 6 组，MA‑3 有 10 组。参考端在 Unicorn 中执行原版 MMF 解析、事件调度与 waveOut 回调，使用模拟的系统接口和与 C 端相同的输出分块。逐字节比对的是双声道 PCM 数据。输出块末另用原版指令驱动 C 镜像核对 FM 状态。MA‑2 的 Brilliant Snow 还额外核对了独立 C 调度器导出的全部 FM 快照。

## 在工作区根目录复现

仅参考测试依赖 Python、pefile、Unicorn 及归档的 x86 DLL。使用启用断言的 Python，输出路径使用未占用的名字。测试桥只参与对照。

```
gcc -O2 -std=c11 -shared native/ma2.c native/ma_adpcm.c native/test_bridge.c -o native/ma2_test.dll
gcc -O2 -std=c11 -shared native/ma_ports.c -o native/ports_test.dll
python verify_native.py
python verify_ma3.py
python verify_family.py
python verify_ports.py
native\ma2render.exe samples/deflemask.mmf native/check.wav native/check.txt native/check.bin
python score_oracle.py samples/deflemask.mmf check_ native/check.wav native/check.bin
python compare_score.py check_score_commands.txt native/check.txt
```

MA‑3 验证时在渲染器和 score_oracle.py 的首个参数位置加 --ma3，compare_score.py 则在末尾加 --ma3。corpus.py 接收曲库目录与可选的 --ma3。快照可能很大，普通渲染可省略。
