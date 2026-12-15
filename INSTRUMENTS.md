# 四代默认乐器对照

[五代技术手册](FEATURES.md) · [分代库存与 ROM 地址](VOICES.md) · [旋律](#旋律) · [鼓组](#鼓组)

按从零开始的 PC 查旋律，按键号查鼓。MA2 取软件预置，MA3 取早期预置和 VM3 标准组，MA5 取 VM5 标准组，MA7 取 ATS 默认工程。这里列出默认选音，曲内定义可以改变结果。

**先看三个容易误判的例子**

- 钢琴和独奏小提琴在前三代都用 FM。MA7 标准组的大钢琴用四个音区的录音，独奏小提琴仍用 FM。弦乐合奏另有三段采样。
- 尼龙吉他和钢弦吉他在四代标准组都用 FM。试听吉他出现失谐时，应先查实际选中的音色、弯音及叠奏声部。
- 拍手在前三代用 FM，MA7 标准鼓组读 ROM 138。MA7 的响板随工程提供。两者都走 WT，只有前者计入 ROM。

**读表**　ROM 后是波形号，工程 P 后是工程采样号。多个编号表示分区引用，不表示同时叠加。前三代重复的 FM 列仅说明发声方式，具体算法见[逐项参数](VOICES.md#旋律程序表)。MA7 的 R0 对应 ROM 128，参见[采样名与音高](VOICES.md#ma7-采样名称表)。

## 旋律

MA3、MA5 的 MSB 124 各组均为 FM。MA7 的 LSB 9 全部为 FM，表中单列其余各组。

### PC 0–7　钢琴

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 0 | 大钢琴 | FM | FM | FM | ROM 150、ROM 151、ROM 152、ROM 153 | FM | ROM 150、工程 P81、ROM 152、ROM 153 |
| 1 | 明亮钢琴 | FM | FM | FM | ROM 150、ROM 151、ROM 152、ROM 153 | ROM 150、ROM 151、ROM 152、ROM 153 | FM |
| 2 | 电声三角钢琴 | FM | FM | FM | FM | FM | FM |
| 3 | 酒吧钢琴 | FM | FM | FM | FM | FM | FM |
| 4 | 电钢琴1 | FM | FM | FM | FM | FM | FM |
| 5 | 电钢琴2 | FM | FM | FM | FM | FM | FM |
| 6 | 羽管键琴 | FM | FM | FM | FM | FM | FM |
| 7 | 击弦古钢琴 | FM | FM | FM | FM | FM | FM |

### PC 8–15　色彩打击乐

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 8 | 钢片琴 | FM | FM | FM | FM | FM | FM |
| 9 | 钟琴 | FM | FM | FM | FM | FM | FM |
| 10 | 八音盒 | FM | FM | FM | FM | FM | FM |
| 11 | 颤音琴 | FM | FM | FM | FM | FM | FM |
| 12 | 马林巴 | FM | FM | FM | FM | FM | FM |
| 13 | 木琴 | FM | FM | FM | FM | FM | FM |
| 14 | 管钟 | FM | FM | FM | FM | FM | FM |
| 15 | 扬琴 | FM | FM | FM | FM | FM | FM |

### PC 16–23　风琴

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 16 | 拉杆风琴 | FM | FM | FM | FM | FM | FM |
| 17 | 打击风琴 | FM | FM | FM | FM | FM | FM |
| 18 | 摇滚风琴 | FM | FM | FM | FM | FM | FM |
| 19 | 教堂管风琴 | FM | FM | FM | FM | FM | FM |
| 20 | 簧风琴 | FM | FM | FM | FM | FM | FM |
| 21 | 手风琴 | FM | FM | FM | FM | FM | FM |
| 22 | 口琴 | FM | FM | FM | FM | FM | FM |
| 23 | 班多钮琴 | FM | FM | FM | FM | FM | FM |

### PC 24–31　吉他

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 24 | 尼龙弦吉他 | FM | FM | FM | FM | FM | FM |
| 25 | 钢弦吉他 | FM | FM | FM | FM | FM | FM |
| 26 | 爵士电吉他 | FM | FM | FM | FM | FM | FM |
| 27 | 清音电吉他 | FM | FM | FM | FM | FM | FM |
| 28 | 闷音电吉他 | FM | FM | FM | FM | FM | FM |
| 29 | 过载吉他 | FM | FM | FM | FM | FM | FM |
| 30 | 失真吉他 | FM | FM | FM | FM | FM | FM |
| 31 | 吉他泛音 | FM | FM | FM | FM | FM | FM |

### PC 32–39　贝司

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 32 | 原声贝司 | FM | FM | FM | FM | FM | FM |
| 33 | 指弹贝司 | FM | FM | FM | FM | FM | FM |
| 34 | 拨片贝司 | FM | FM | FM | FM | FM | FM |
| 35 | 无品贝司 | FM | FM | FM | FM | FM | FM |
| 36 | 击弦贝司1 | FM | FM | FM | FM | FM | FM |
| 37 | 击弦贝司2 | FM | FM | FM | FM | FM | FM |
| 38 | 合成贝司1 | FM | FM | FM | FM | FM | FM |
| 39 | 合成贝司2 | FM | FM | FM | FM | FM | FM |

### PC 40–47　弓弦与拨弦

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 40 | 小提琴 | FM | FM | FM | FM | FM | FM |
| 41 | 中提琴 | FM | FM | FM | FM | FM | FM |
| 42 | 大提琴 | FM | FM | FM | FM | FM | FM |
| 43 | 低音提琴 | FM | FM | FM | FM | FM | FM |
| 44 | 弦乐颤弓 | FM | FM | FM | ROM 154、ROM 155、ROM 156 | ROM 154、ROM 155、ROM 156 | FM |
| 45 | 弦乐拨奏 | FM | FM | FM | 工程 P125、工程 P124、工程 P123 | 工程 P125、工程 P124、工程 P123 | FM |
| 46 | 竖琴 | FM | FM | FM | FM | FM | FM |
| 47 | 定音鼓 | FM | FM | FM | 工程 P122 | 工程 P83 | FM |

### PC 48–55　合奏与人声

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 48 | 弦乐合奏1 | FM | FM | FM | ROM 154、ROM 155、ROM 156 | ROM 154、ROM 155、ROM 156 | ROM 154、ROM 155、ROM 156 |
| 49 | 弦乐合奏2 | FM | FM | FM | ROM 154、ROM 155、ROM 156 | ROM 154、ROM 155、ROM 156 | ROM 154、ROM 155、ROM 156 |
| 50 | 合成弦乐1 | FM | FM | FM | FM | FM | FM |
| 51 | 合成弦乐2 | FM | FM | FM | FM | FM | FM |
| 52 | 啊声合唱 | FM | FM | FM | FM | FM | 工程 P80、工程 P79、工程 P78 |
| 53 | 哦声人声 | FM | FM | FM | FM | FM | 工程 P77、工程 P76 |
| 54 | 合成人声 | FM | FM | FM | FM | FM | 工程 P75、工程 P74、工程 P73 |
| 55 | 乐队齐奏重击 | FM | FM | FM | 工程 P121 | 工程 P72 | FM |

### PC 56–63　铜管

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 56 | 小号 | FM | FM | FM | FM | FM | FM |
| 57 | 长号 | FM | FM | FM | FM | FM | FM |
| 58 | 大号 | FM | FM | FM | FM | FM | FM |
| 59 | 弱音小号 | FM | FM | FM | FM | FM | FM |
| 60 | 圆号 | FM | FM | FM | FM | FM | FM |
| 61 | 铜管合奏 | FM | FM | FM | FM | FM | FM |
| 62 | 合成铜管1 | FM | FM | FM | FM | FM | FM |
| 63 | 合成铜管2 | FM | FM | FM | FM | FM | FM |

### PC 64–71　簧管

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 64 | 高音萨克斯 | FM | FM | FM | FM | FM | FM |
| 65 | 中音萨克斯 | FM | FM | FM | FM | FM | FM |
| 66 | 次中音萨克斯 | FM | FM | FM | FM | FM | FM |
| 67 | 上低音萨克斯 | FM | FM | FM | FM | FM | FM |
| 68 | 双簧管 | FM | FM | FM | FM | FM | FM |
| 69 | 英国管 | FM | FM | FM | FM | FM | FM |
| 70 | 巴松 | FM | FM | FM | FM | FM | FM |
| 71 | 单簧管 | FM | FM | FM | FM | FM | FM |

### PC 72–79　笛管

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 72 | 短笛 | FM | FM | FM | FM | FM | FM |
| 73 | 长笛 | FM | FM | FM | FM | FM | FM |
| 74 | 竖笛 | FM | FM | FM | FM | FM | FM |
| 75 | 排笛 | FM | FM | FM | FM | FM | FM |
| 76 | 吹瓶 | FM | FM | FM | FM | FM | FM |
| 77 | 尺八 | FM | FM | FM | FM | FM | FM |
| 78 | 口哨 | FM | FM | FM | FM | FM | FM |
| 79 | 陶笛 | FM | FM | FM | FM | FM | FM |

### PC 80–87　合成主音

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 80 | 方波主音 | FM | FM | FM | FM | FM | FM |
| 81 | 锯齿波主音 | FM | FM | FM | FM | FM | FM |
| 82 | 汽笛风琴主音 | FM | FM | FM | FM | FM | FM |
| 83 | 吹气主音 | FM | FM | FM | FM | FM | FM |
| 84 | 查朗琴主音 | FM | FM | FM | FM | FM | FM |
| 85 | 人声主音 | FM | FM | FM | FM | FM | 工程 P71、工程 P70、工程 P69 |
| 86 | 五度主音 | FM | FM | FM | FM | FM | FM |
| 87 | 贝司与主音 | FM | FM | FM | FM | FM | FM |

### PC 88–95　合成铺底

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 88 | 新时代铺底 | FM | FM | FM | FM | FM | FM |
| 89 | 温暖铺底 | FM | FM | FM | FM | FM | FM |
| 90 | 复音合成铺底 | FM | FM | FM | FM | FM | FM |
| 91 | 合唱铺底 | FM | FM | FM | FM | FM | 工程 P68、工程 P67、另一区待核 |
| 92 | 弓弦铺底 | FM | FM | FM | FM | FM | FM |
| 93 | 金属铺底 | FM | FM | FM | FM | FM | FM |
| 94 | 光环铺底 | FM | FM | FM | FM | FM | FM |
| 95 | 扫频铺底 | FM | FM | FM | FM | FM | FM |

### PC 96–103　合成音效

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 96 | 雨声 | FM | FM | FM | FM | FM | FM |
| 97 | 电影配乐 | FM | FM | FM | FM | FM | FM |
| 98 | 水晶 | FM | FM | FM | FM | FM | FM |
| 99 | 氛围 | FM | FM | FM | FM | FM | FM |
| 100 | 明亮音效 | FM | FM | FM | FM | FM | FM |
| 101 | 小妖精 | FM | FM | FM | FM | FM | FM |
| 102 | 回声 | FM | FM | FM | FM | FM | FM |
| 103 | 科幻音效 | FM | FM | FM | FM | FM | FM |

### PC 104–111　民族乐器

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 104 | 西塔琴 | FM | FM | FM | FM | FM | FM |
| 105 | 班卓琴 | FM | FM | FM | FM | FM | FM |
| 106 | 三味线 | FM | FM | FM | FM | FM | FM |
| 107 | 筝 | FM | FM | FM | FM | FM | FM |
| 108 | 拇指琴 | FM | FM | FM | FM | FM | FM |
| 109 | 风笛 | FM | FM | FM | FM | FM | FM |
| 110 | 民间提琴 | FM | FM | FM | FM | FM | FM |
| 111 | 印度唢呐 | FM | FM | FM | FM | FM | FM |

### PC 112–119　打击乐音色

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 112 | 铃声 | FM | FM | FM | FM | FM | FM |
| 113 | 双音钟 | FM | FM | FM | FM | FM | FM |
| 114 | 钢鼓 | FM | FM | FM | FM | FM | FM |
| 115 | 木鱼 | FM | FM | FM | 工程 P126 | 工程 P126 | FM |
| 116 | 太鼓 | FM | FM | FM | FM | FM | 工程 P66 |
| 117 | 旋律通鼓 | FM | FM | FM | ROM 130 | ROM 130 | ROM 130 |
| 118 | 合成鼓 | FM | FM | FM | 工程 P120 | 工程 P120 | FM |
| 119 | 反向镲 | FM | FM | FM | FM | FM | FM |

### PC 120–127　环境与效果

| PC | 乐器 | MA2 | MA3 | MA5 | MA7 组 0–6 | MA7 组 7 | MA7 组 8 |
|---:|---|---|---|---|---|---|---|
| 120 | 吉他换把声 | FM | FM | FM | FM | FM | FM |
| 121 | 呼吸声 | FM | FM | FM | FM | FM | FM |
| 122 | 海浪 | FM | FM | FM | WT 来源待核 | WT 来源待核 | WT 来源待核 |
| 123 | 鸟鸣 | FM | FM | FM | FM | FM | FM |
| 124 | 电话铃 | FM | FM | FM | FM | FM | FM |
| 125 | 直升机 | FM | FM | FM | WT 来源待核 | WT 来源待核 | WT 来源待核 |
| 126 | 掌声 | FM | FM | FM | WT 来源待核 | WT 来源待核 | WT 来源待核 |
| 127 | 枪声 | FM | FM | FM | FM | FM | FM |

## 鼓组

以下取 PC 0。VM3 和 VM5 的 PC 1 将全部 61 键改为 FM。MA7 其他鼓组见[按组逐键表](MA7_BANKS.md#鼓组)。乐器名取 MA7 标准组，前三代名称见[鼓键索引](VOICES.md#打击乐键位表)。

| 键 | 乐器 | MA2 | MA3 | MA5 | MA7 |
|---:|---|---|---|---|---|
| 24 | Seq Click H | FM | FM | FM | FM |
| 25 | Brush Tap | FM | FM | FM | FM |
| 26 | Brush Swirl | FM | FM | FM | FM |
| 27 | Brush Slap | FM | FM | FM | FM |
| 28 | BrushTapSwirl | FM | FM | FM | FM |
| 29 | Snare Roll | FM | FM | FM | ROM 137 |
| 30 | Castanet | FM | FM | FM | 工程 P127 |
| 31 | Snare L | ROM 129 | ROM 129 | ROM 129 | ROM 129 |
| 32 | Sticks | FM | FM | FM | FM |
| 33 | Bass Drum L | ROM 128 | ROM 128 | ROM 128 | ROM 128 |
| 34 | Open Rim Shot | FM | FM | FM | ROM 135 |
| 35 | Bass Drum M | ROM 128 | ROM 128 | ROM 128 | ROM 128 |
| 36 | Bass Drum H | ROM 128 | ROM 128 | ROM 128 | ROM 128 |
| 37 | ClosedRimShot | FM | FM | FM | ROM 136 |
| 38 | Snare M | ROM 129 | ROM 129 | ROM 129 | ROM 129 |
| 39 | Hand Clap | FM | FM | FM | ROM 138 |
| 40 | Snare H | ROM 129 | ROM 129 | ROM 129 | ROM 129 |
| 41 | Floor Tom L | ROM 130 | ROM 130 | ROM 130 | ROM 130 |
| 42 | Hi-Hat Closed | ROM 131 | ROM 131 | ROM 131 | ROM 131 |
| 43 | Floor Tom H | ROM 130 | ROM 130 | ROM 130 | ROM 130 |
| 44 | Hi-Hat Pedal | ROM 131 | ROM 131 | ROM 131 | ROM 131 |
| 45 | Low Tom | ROM 130 | ROM 130 | ROM 130 | ROM 130 |
| 46 | Hi-Hat Open | ROM 132 | ROM 132 | ROM 132 | ROM 132 |
| 47 | Mid Tom L | ROM 130 | ROM 130 | ROM 130 | ROM 130 |
| 48 | Mid Tom H | ROM 130 | ROM 130 | ROM 130 | ROM 130 |
| 49 | Crash Cymbal 1 | ROM 134 | ROM 134 | ROM 134 | ROM 134 |
| 50 | High Tom | ROM 130 | ROM 130 | ROM 130 | ROM 130 |
| 51 | Ride Cymbal 1 | ROM 133 | ROM 133 | ROM 133 | ROM 133 |
| 52 | Chinese Cymbal | ROM 134 | ROM 134 | ROM 134 | ROM 134 |
| 53 | Ride Cymbal Cup | FM | FM | FM | FM |
| 54 | Tambourine | FM | FM | FM | ROM 139 |
| 55 | Splash Cymbal | ROM 134 | ROM 134 | ROM 134 | ROM 134 |
| 56 | Cowbell | FM | FM | FM | ROM 140 |
| 57 | Crash Cymbal 2 | ROM 134 | ROM 134 | ROM 134 | ROM 134 |
| 58 | Vibraslap | FM | FM | FM | ROM 141 |
| 59 | Ride Cymbal 2 | ROM 133 | ROM 133 | ROM 133 | ROM 133 |
| 60 | Bongo H | FM | FM | FM | ROM 142 |
| 61 | Bongo L | FM | FM | FM | ROM 142 |
| 62 | Conga H Mute | FM | FM | FM | ROM 143 |
| 63 | Conga H Open | FM | FM | FM | ROM 144 |
| 64 | Conga L | FM | FM | FM | ROM 144 |
| 65 | Timbale H | FM | FM | FM | ROM 145 |
| 66 | Timbale L | FM | FM | FM | ROM 145 |
| 67 | Agogo H | FM | FM | FM | FM |
| 68 | Agogo L | FM | FM | FM | FM |
| 69 | Cabasa | FM | FM | FM | FM |
| 70 | Maracas | FM | FM | FM | ROM 149 |
| 71 | Samba Whistle H | FM | FM | FM | FM |
| 72 | Samba Whistle L | FM | FM | FM | FM |
| 73 | Guiro Short | FM | FM | FM | ROM 146 |
| 74 | Guiro Long | FM | FM | FM | ROM 146 |
| 75 | Claves | FM | FM | FM | FM |
| 76 | Wood Block H | FM | FM | FM | 工程 P126 |
| 77 | Wood Block L | FM | FM | FM | 工程 P126 |
| 78 | Cuica Mute | FM | FM | FM | ROM 147 |
| 79 | Cuica Open | FM | FM | FM | ROM 148 |
| 80 | Triangle Mute | FM | FM | FM | FM |
| 81 | Triangle Open | FM | FM | FM | FM |
| 82 | Shaker | FM | FM | FM | ROM 149 |
| 83 | Jingle Bells | FM | FM | FM | FM |
| 84 | Bell Tree | FM | FM | FM | FM |
