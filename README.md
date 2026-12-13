# MA2357

用 C11 实现的 SMAF 合成与状态追踪工具。以原版 x86 软件音源为参考。运行合成器不需要原版 DLL、Python、Unicorn 或声卡。

[下载发布版](https://github.com/denjhang/MA2357/releases/latest) · [接口和状态布局](native/README.md) · [黑盒逆向实录](METHOD.md) · [版本记录](CHANGELOG.md)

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
cc -std=c11 -O3 ma2.c hps.c -lm -o ma2render
cc -std=c11 -O3 ma2.c ma_adpcm.c ma_ports.c test.c -o test
cc -std=c11 -O3 state_dump.c -o state_dump
cd ..
python3 smoke.py
```

## v0.2.0 验证范围

| 模型 | 已实现 | 已验证 |
|---|---|---|
| MA‑2 | 44.1 kHz FM、WT、PCM 和部分 HPS 和 Mobile Standard 调度 | 26 首逐通道指令，6 组整曲 PCM |
| MA‑3 | 48 kHz 合成核心、HPS 和部分 Mobile Standard 调度 | 26 首逐通道指令，8 组整曲 PCM |
| MA‑5 | ADPCM、环形缓存和部分端口 | 4096 次缓存检查、2048 对端口操作 |
| MA‑7 | ADPCM、部分寄存器和 FIFO | 4096 次解码检查、8192 次端口写入 |

查看 [MA‑2 指令](native/corpus.csv)、[MA‑3 指令](native/corpus3.csv) 与 [整曲 SHA‑256](native/wave_checks.csv)。支持范围以样本和接口为准。尚未完整实现所有 SMAF 格式、效果器、循环、控制器和 MA‑5/7 的整曲合成。MA‑3 的 HPS 结果不代表已支持所有原生 MA‑3 文件。

仓库不包含原始 DLL、反编译工程或曲库。native/tables.inc 包含从参考软件提取的波形、采样、音色及数值表。相关数据的权利归原权利人，仓库未授予第三方素材的再授权。项目与 Yamaha 无隶属关系。
