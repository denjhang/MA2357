# v0.3.0

新增 Windows x64 统一播放器 `native/ma123.exe`，可将 MA1、MA2、MA3 曲目写入 WAV，用 `--check` 完整渲染并检查状态，或用 `--pcm` 输出 16 位小端 PCM。MA2、MA3 支持普通音乐和带校验的乐句。统一入口修正 HPS 空音色槽、Mobile 同刻关音和 MA1 掉电时的寄存器写入，支持 Unicode 路径。

新增 `native/ma1track.exe` 用于可选的 MA1 单条 MTR01 试听。公开版不内嵌 SSC 音色表。该程序及缺少内嵌音色的 MA1 文件需要用 `--ssc FILE` 指定本地 SSC-MA1 1.21 或对应的 1,664 字节音色表。程序只读取数据。

原版对照中，MA2、MA3 普通音乐和已校验乐句合计 135,076/137,133 条路径严格通过，1,943 条含跳过、114 条静音。此统计沿用分机型基准，重复路径可复用同内容对照。MA1 尚缺原机整曲 PCM。压缩包不包含曲库、原版 DLL 或本地验收清单。

# v0.2.2

加入 MA‑1 双操作器音色解析，修正默认鼓通道和 PCM 触发、关音顺序及音频轨默认增益。加入曲库清点、MLD 候选筛选、批量读谱和回归脚本。94 组抽样指令对照通过，其中 53 组还通过整曲状态和 PCM 对照。详见 ARCHIVE.md。MLD 尚未实现整曲播放。

# v0.2.1

将松下 X300 的 Reggae on the Mountain 与夏普 J-SH010 的 Sekai Ni Hitotsu Dake No Hana 纳入 MA‑3 验收。两首共 6,382,080 帧，14,543 个 FM 状态块，20,272 条归一化 FM 指令。原有 14 组回归保持一致。

修正 CNTI 声部配置、单音连奏、同音重叠关音、回调分块、WT 音高和 ADPCM 端点处理。增加 accept_ma3.py 和不依赖曲库的合成测试。尚未完整覆盖其他厂商的采样布局、所有控制器和多轨组合。

# v0.2.0

MA‑2 和 MA‑3 增加部分 Mobile Standard 支持，覆盖压缩和未压缩序列、自定义 FM 和 WT 音色、力度、弯音和动态声部分配。支持读取 16 或 32 槽的 FM 快照。新增无外部曲库的压缩测试。

共 14 组整曲回归，31,660,821 个立体声帧。MA‑2 共 6 组，MA‑3 共 8 组。详见 native/wave_checks.csv。Mtsp 采样播放和 32 槽调度仍在验证，My Happiness 未计入通过数。MA‑5 和 MA‑7 仍是部分实现。

# v0.1.0

首个 MA‑2 HPS 发布版。包含 C11 合成器、Windows x64 命令行渲染器、静态库、状态导出器和无需原始 DLL 的回归测试。另附 MA‑3 兼容路径及 MA‑5/7 的部分研究实现。

MA‑2 的 Brilliant Snow、Beauty、MedivoJJ、Microsoft Crazy、Dot Beat 和 MA‑3 的 Brilliant Snow、Beauty 共计 17,372,300 个立体声帧通过参考回调 PCM 比对。Brilliant Snow 与 Dot Beat 的 MA‑2 独立状态文件也通过直接比对。详见 native/wave_checks.csv。
