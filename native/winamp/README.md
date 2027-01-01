# XMPlay 的 MA2357 输入插件

用 XMPlay 4 或兼容 Winamp 2 Unicode 输入接口的 32 位宿主打开本地 SMAF 曲目。插件注册 `.mmf`、`.spf` 和 `.m3f`，只接收具有 MMMD 文件头的输入。标题默认取自文件名。为避免播放器导入目录时批量解码，时长在打开播放后提供。

| 音源 | PCM 输出 | 当前范围 |
| --- | --- | --- |
| MA1 | 48 kHz 单声道 | 本机 SSC 音色和 DP 播放 |
| MA2 | 44.1 kHz 双声道 | Music、Phrase |
| MA3 | 48 kHz 双声道 | Music、Phrase |
| MA5 | 48 kHz 双声道 | g1021 混音实现 |
| MA7 | 48 kHz 双声道 | 使用本机 ROM 预览，部分事件和音色仍待还原 |

默认从 CNTI、MTR 和 ATR 判断机型。同一文件可能兼容多代。自动选择遇到拒绝时，会在适用的早期或 MA5 解码器间尝试回退。MA7 独立处理。可在播放器的输入插件列表选择 **MA2357 SMAF Decoder**，打开配置菜单指定机型，然后重新打开曲目。配置保存在插件旁的 `in_ma2357.ini`。也可在其中的 `[SMAF]` 节设置 `Model=0` 恢复自动识别，或填入 1、2、3、5、7 固定音源。固定模式只尝试指定机型。

### 混合曲 PCM 音量

在 **MA2357 SMAF Decoder** 配置里选择 **MA2/3 混合曲 PCM 音量**，重新打开曲目后生效。默认 50%（约 −6 dB），100% 恢复原采样声部增益。也可在 `in_ma2357.ini` 的 `[SMAF]` 节中写入 `PCMPercent=50`，范围 0 到 100。

该设置仅影响同时含 MTR 和 ATR 的 HPS 曲目。FM 与纯录音曲目保留各自的声部增益。MA2/3 Music 最终输出采用双声道联动限幅，避免高峰在转为 16 位 PCM 前被截断。插件与原始对照程序的输出可能不同。

## 构建与本机安装

需要 64 位 Windows、Python、Git、带 x86 编译器和 Windows SDK 的 Visual Studio，以及 PATH 中的 x64 MinGW-w64 GCC。使用 `python -B native/winamp/build.py --public` 可在空目录 `tmp/xmp_public` 生成公开版插件和两个解码器。将该目录的内容复制到 XMPlay 的 `Plugins` 目录。MA2、MA3 可直接使用。MA1 可选用自备 `ssc.bin`，MA5 需自备 `def.vm5`、`user.vm5`、`ws15.bin`、`hv.bin`，MA7 需自备 `rom7.bin`。资源放在两个解码器所在的 `Plugins\MA2357` 目录。

以下本机构建需要已校验的 SSC 表、静态库、音色表、波形和 ROM。含本机音色的程序、ROM 和个人测试资料不得放入公开包。

在仓库根目录执行下列命令。将两个环境变量设为本机 XMPlay 目录和一首有声 MMF 的完整路径。

```powershell
python -B native/winamp/build.py
& .\tmp\xmp_build\test_host.exe "$PWD\tmp\xmp_build\in_ma2357.dll" "$env:SMAF_SAMPLE"
python -B native/winamp/build.py --step install --xmplay "$env:XMPDIR"
```

`--step frontend` 只构建 DLL 和测试宿主。安装器逐文件检查内容，遇到不同版本会保留原件并停止。安装后重新打开 XMPlay。卸载时先退出播放器，然后移走 `Plugins\in_ma2357.dll`、专用的 `Plugins\MA2357\` 目录及可选的 `Plugins\in_ma2357.ini`。无需修改系统文件关联。

## 实现与验证

- 32 位 DLL 通过 Winamp 输出回调传递 16 位 PCM。两个独立的 64 位程序接收已打开的输入和临时文件句柄。子进程限额为 384 MiB，单曲各次尝试共用约 60 秒。输入上限为 16 MiB，缓存上限为 691,200,044 字节。
- 解码器和播放线程通过独立文件句柄并行工作。通常在约 100 毫秒的音频数据就绪后开始输出。早期曲目先确认有非零数据。前跳到尚未渲染的位置时会等待解码。MA5 的尾音可能使最终时长有所修正。停止、切歌或退出时关闭子进程并自动删除缓存。
- 在静音测试宿主的参数末尾加 `--bench`，可测量从调用播放到首次音频写入的时间、完整解码时间和接收帧数。加 `--cancel` 可测量首次写入后立即停止的行为。
- 静音测试宿主检查暂停、定位、重播、非零 PCM、时长、输出缓冲不足、写入重试、DSP 帧数、尾帧补零、曲终通知和无效文件。通过这些测试只说明播放通路可用。音色和时序精度须与独立原版或原机录音另行核对。
- 仅在测试时给宿主设置环境变量 `MA2357_WINAMP_LOG` 指向可写日志，可记录机型、采样率、声道、帧数与事件。默认关闭。日志不包含曲名或音频。
- 接口参考 [Winamp IN2.H](https://github.com/vgmrips/vgmplay-legacy/blob/8262c68570d65bf2f41aee11b833552c388d149a/in_vgm/Winamp/IN2.H)、[OUT.H](https://github.com/vgmrips/vgmplay-legacy/blob/8262c68570d65bf2f41aee11b833552c388d149a/in_vgm/Winamp/OUT.H) 和 [in_vgm](https://github.com/vgmrips/vgmplay-legacy/blob/8262c68570d65bf2f41aee11b833552c388d149a/in_vgm/in_vgm.c)。
