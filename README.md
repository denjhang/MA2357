# MA2357

用 C11 实现的 SMAF 合成与状态追踪工具。以原版 x86 软件音源为参考。运行合成器不需要原版 DLL、Python、Unicorn 或声卡。

[下载发布版](https://github.com/denjhang/MA2357/releases/latest) · [接口和状态布局](native/README.md) · [黑盒逆向实录](METHOD.md) · [版本记录](CHANGELOG.md)

**[按代查 ROM 与乐器](VOICES.md)**　[MA2](VOICES.md#ma2-软件预置) · [MA3](VOICES.md#ma3-早期预置与-vm3) · [MA5](VOICES.md#ma5-默认库-vm5) · [MA7](VOICES.md#ma7-采样区与原厂程序) · [FM 参数与 PCM 分支](SYNTHESIS.md)

**[MA1、MA2、MA3、MA5、MA7 特性与实现一览](FEATURES.md)** 汇总当前源码的功能、使用方法和验收边界。MA1 走 MA2 或 MA3 兼容路径。MA5 和 MA7 可用 `ma57render` 预览整曲，详见 [模块与跨平台验证](MA57.md)。

## 快速开始

Windows x64 用户解压发布包，在 native 目录用 PowerShell 执行。输入使用自己的HPS 或 Mobile Standard 文件，输出文件名必须未被占用。

```powershell
.\ma2render.exe song.mmf song.wav song.txt song.bin
.\state_dump.exe song.bin 0 | Set-Content -Encoding ascii channel0.csv
.\ma2render.exe --ma3 song.mmf song3.wav
```

源码构建可在仓库根目录运行以下命令。Windows 使用 MinGW GCC 和 ar。Python 测试只用标准库，会现场生成一份单音测试数据。

```powershell
.\native\build.ps1
python smoke.py
```

Linux 或其他 C11 环境可以直接编译。已验证的二进制平台为 Windows x64。

```sh
cd native
cc -std=c11 -O3 ma2.c ma_adpcm.c ma_ports.c hps.c -lm -o ma2render
cc -std=c11 -O3 -c ma1.c ma2.c ma_adpcm.c ma_ports.c ma5_voice.c ma5_fifo.c ma5_schedule.c ma5_hv.c ma_spatial.c ma7_fm.c ma_score.c ma57_tone.c
ar rcs libma2357.a ma1.o ma2.o ma_adpcm.o ma_ports.o ma5_voice.o ma5_fifo.o ma5_schedule.o ma5_hv.o ma_spatial.o ma7_fm.o ma_score.o ma57_tone.o
cc -std=c11 -O3 ma57render.c libma2357.a -lm -o ma57render
cc -std=c11 -O3 test.c libma2357.a -lm -o test
./test
cc -std=c11 -O3 state_dump.c -o state_dump
cd ..
python3 smoke.py
```

## v0.2.2 历史验证范围

新增 [3onjme 曲库清点、变体筛选与抽样回归](ARCHIVE.md)。MA‑1 旧格式用 MA‑2 和 MA‑3 两套原版播放路径对照。以下为原有回归集，曲库抽样单独统计。

| 模型 | 已实现 | 已验证 |
|---|---|---|
| MA‑2 | 44.1 kHz FM、WT、PCM 和部分 HPS 和 Mobile Standard 调度 | 26 首逐通道指令，6 组整曲 PCM |
| MA‑3 | 48 kHz 合成核心、HPS 和部分 Mobile Standard 调度 | 26 首逐通道指令，10 组整曲 PCM |
| MA‑5 | ADPCM、环形缓存和部分端口 | 4096 次缓存检查、2048 对端口操作 |
| MA‑7 | ADPCM、部分寄存器和 FIFO | 4096 次解码检查、8192 次端口写入 |

查看 [MA‑2 指令](native/corpus.csv)、[MA‑3 指令](native/corpus3.csv) 与 [整曲 SHA‑256](native/wave_checks.csv)。此表保留发布时的范围。后续 MA5 和 MA7 进展见[当前实现一览](FEATURES.md)。MA‑3 的 HPS 结果不代表已支持所有原生 MA‑3 文件。

仓库不包含原始 DLL、反编译工程或曲库。native/tables.inc 包含从参考软件提取的波形、采样、音色及数值表。相关数据的权利归原权利人，仓库未授予第三方素材的再授权。项目与 Yamaha 无隶属关系。

## MA‑3 验收曲

| 机型 | 曲目 | 时长 | 归一化 FM 指令 | FM 快照块 | 立体声帧 |
|---|---|---:|---:|---:|---:|
| Panasonic X300 | Reggae on the Mountain | 41.124 秒 | 5,362 | 4,434 | 1,973,952 |
| Sharp J-SH010 | Sekai Ni Hitotsu Dake No Hana | 91.836 秒 | 14,910 | 10,109 | 4,408,128 |

在项目根目录运行下面的命令，两个参数按表格顺序指向本地 MMF。曲目和原版 DLL 均未随包分发。

```powershell
python accept_ma3.py "01_Reggae on the Mountain.mmf" "22 Sekai Ni Hitotsu Dake No Hana.mmf"
```

默认检查 [验收清单](native/ma3_acceptance.csv) 中的输入版本、WAV、指令日志和逐块 FM 状态 SHA‑256。日志换行统一为 LF。准备好 [参考测试环境](native/README.md) 后，追加 `--live` 可在 Unicorn 中执行原版 x86 音源，重新对比每个块的 16 个 FM 声部、每个立体声帧及逐通道指令。WT 的输出参与混音，快照仅覆盖 FM。
