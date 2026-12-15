# MA7 默认工程逐项选音表

[四代库存](VOICES.md#按代查库存) · [旋律](#旋律) · [鼓组](#鼓组) · [工程采样](#工程采样)

来自 ATS-MA7 的 default.m7p。每格按原名列出音色和声源。FM 表示合成参数，R 是[采样 ROM](VOICES.md#ma7-采样名称表)的零基索引（加 128 查表），P 是下方工程采样编号。多个编号表示不同分区引用过的素材，重复编号合并。WT? 表示选中 WT 路径但没有可判读的采样范围，不能读成底鼓。

这里按工程记录推断默认分配。工程可以修改，尚未用原版逐键回放验证分区、噪声及混合模式。

## 旋律

| PC | LSB 0、1、2、3、4、5、6 | LSB 7 | LSB 8 |
|---|---|---|---|
| 0 | GrandPno R22/R23/R24/R25 | GrandPno2 FM | GrandPnoDX R22/P81/R24/R25 |
| 1 | BritePno R22/R23/R24/R25 | BritePno R22/R23/R24/R25 | BritePno2 FM |
| 2 | E.GrandP FM | E.GrandP FM | E.GrandP FM |
| 3 | HnkyTonk FM | HnkyTonk FM | HnkyTonk2 FM |
| 4 | E.Piano1 FM | E.Piano4 FM | E.Piano3 FM |
| 5 | E.Piano2 FM | E.Piano6 FM | E.Piano5 FM |
| 6 | Harpsi. FM | Harpsi. FM | Harpsi. FM |
| 7 | Clavi. FM | Clavi. FM | Clavi. FM |
| 8 | Celesta FM | Celesta FM | Celesta FM |
| 9 | Glocken FM | Glocken FM | Glocken FM |
| 10 | MusicBox FM | MusicBox FM | MusicBox FM |
| 11 | Vibes FM | Vibes FM | Vibes FM |
| 12 | Marimba FM | Marimba FM | Marimba FM |
| 13 | Xylophon FM | Xylophon FM | Xylophon FM |
| 14 | TubulBel FM | TubulBel FM | TubulBel FM |
| 15 | Dulcimer FM | Dulcimer FM | Dulcimer FM |
| 16 | DrawOrgn FM | DrawOrgn FM | DrawOrgn FM |
| 17 | PercOrgn FM | PercOrgn FM | PercOrgn FM |
| 18 | RockOrgn FM | RockOrgn FM | RockOrgn2 FM |
| 19 | ChrchOrg FM | ChrchOrg FM | ChrchOrg FM |
| 20 | ReedOrgn FM | ReedOrgn FM | ReedOrgn FM |
| 21 | Acordion FM | Acordion FM | Acordion FM |
| 22 | Harmnica FM | Harmnica FM | Harmnica FM |
| 23 | TangoAcd FM | TangoAcd FM | TangoAcd FM |
| 24 | NylonGtr FM | NylonGtr FM | NylonGtr FM |
| 25 | SteelGtr FM | SteelGtr FM | SteelGtr FM |
| 26 | Jazz Gtr FM | Jazz Gtr FM | Jazz Gtr FM |
| 27 | CleanGtr FM | CleanGtr FM | CleanGtr2 FM |
| 28 | Mute.Gtr FM | Mute.Gtr FM | Mute.Gtr2 FM |
| 29 | Ovrdrive FM | Ovrdrive FM | Ovrdrive FM |
| 30 | Dist.Gtr FM | Dist.Gtr FM | Dist.Gtr FM |
| 31 | GtrHarmo FM | GtrHarmo FM | GtrHarmo FM |
| 32 | Aco.Bass FM | Aco.Bass FM | Aco.Bass2 FM |
| 33 | FngrBass FM | FngrBass FM | FngrBass FM |
| 34 | PickBass FM | PickBass FM | PickBass FM |
| 35 | Fretless FM | Fretless FM | Fretless FM |
| 36 | SlapBas1 FM | SlapBas3 FM | ThumBass FM |
| 37 | SlapBas2 FM | SlapBas2 FM | SlapBas2 FM |
| 38 | SynBass1 FM | SynBass1 FM | SynBass3 FM |
| 39 | SynBass2 FM | SynBass2 FM | SynBass2 FM |
| 40 | Violin FM | Violin FM | Violin FM |
| 41 | Viola FM | Viola FM | Viola FM |
| 42 | Cello FM | Cello FM | Cello FM |
| 43 | ContraBs FM | ContraBs FM | ContraBs FM |
| 44 | Trem.Str R26/R27/R28 | Trem.Str R26/R27/R28 | Trem.Str2 FM |
| 45 | Pizz.Str P125/P124/P123 | Pizz.Str P125/P124/P123 | Pizz.Str2 FM |
| 46 | Harp FM | Harp FM | Harp FM |
| 47 | Timpani P122 | Timpani3 P83 | Timpani2 FM |
| 48 | Strings1 R26/R27/R28 | Strings1 R26/R27/R28 | Strings1 R26/R27/R28 |
| 49 | Strings2 R26/R27/R28 | Strings2 R26/R27/R28 | Strings2 R26/R27/R28 |
| 50 | Syn.Str1 FM | Syn.Str1 FM | Syn.Str1 FM |
| 51 | Syn.Str2 FM | Syn.Str2 FM | Syn.Str3 FM |
| 52 | ChoirAah FM | ChoirAah3 FM | ChoirAah2 P80/P79/P78 |
| 53 | VoiceOoh FM | VoiceOoh3 FM | VoiceOoh2 P77/P76 |
| 54 | SynVoice FM | SynVoice FM | SynVoice2 P75/P74/P73 |
| 55 | Orch.Hit P121 | Orch.Hit3 P72 | Orch.Hit2 FM |
| 56 | Trumpet FM | Trumpet FM | Trumpet FM |
| 57 | Trombone FM | Trombone FM | Trombone FM |
| 58 | Tuba FM | Tuba FM | Tuba FM |
| 59 | Mute.Trp FM | Mute.Trp FM | Mute.Trp FM |
| 60 | Fr.Horn FM | Fr.Horn FM | Fr.Horn2 FM |
| 61 | BrasSect FM | BrasSect FM | BrasSect2 FM |
| 62 | SynBras1 FM | SynBras1 FM | SynBras1Oct FM |
| 63 | SynBras2 FM | SynBras2 FM | SynBras2 FM |
| 64 | SprnoSax FM | SprnoSax FM | SprnoSax FM |
| 65 | Alto Sax FM | Alto Sax FM | Alto Sax FM |
| 66 | TenorSax FM | TenorSax FM | TenorSax FM |
| 67 | Bari.Sax FM | Bari.Sax FM | Bari.Sax FM |
| 68 | Oboe FM | Oboe FM | Oboe FM |
| 69 | Eng.Horn FM | Eng.Horn FM | Eng.Horn FM |
| 70 | Bassoon FM | Bassoon FM | Bassoon FM |
| 71 | Clarinet FM | Clarinet FM | Clarinet FM |
| 72 | Piccolo FM | Piccolo FM | Piccolo FM |
| 73 | Flute FM | Flute FM | Flute FM |
| 74 | Recorder FM | Recorder FM | Recorder FM |
| 75 | PanFlute FM | PanFlute FM | PanFlute FM |
| 76 | Bottle FM | Bottle FM | Bottle FM |
| 77 | Shakhchi FM | Shakhchi FM | Shakhchi FM |
| 78 | Whistle FM | Whistle FM | Whistle FM |
| 79 | Ocarina FM | Ocarina FM | Ocarina FM |
| 80 | SquareLd FM | SquareLd FM | SquareLd2 FM |
| 81 | Saw.Lead FM | Saw.Lead FM | Saw.Lead FM |
| 82 | CaliopLd FM | CaliopLd FM | CaliopLd FM |
| 83 | ChiffLd FM | ChiffLd FM | ChiffLd FM |
| 84 | CharanLd FM | CharanLd FM | CharanLd FM |
| 85 | Voice Ld FM | Voice Ld FM | Voice Ld2 P71/P70/P69 |
| 86 | Fifth Ld FM | Fifth Ld FM | Fifth Ld FM |
| 87 | Bass &Ld FM | Bass &Ld FM | Bass &Ld FM |
| 88 | NewAgePd FM | NewAgePd FM | NewAgePd FM |
| 89 | Warm Pad FM | Warm Pad FM | Warm Pad2 FM |
| 90 | PolySyPd FM | PolySyPd FM | PolySyPd FM |
| 91 | ChoirPad FM | ChoirPad FM | ChoirPad2 P68/P67/待核(0) |
| 92 | BowedPad FM | BowedPad FM | BowedPad FM |
| 93 | MetalPad FM | MetalPad FM | MetalPad FM |
| 94 | Halo Pad FM | Halo Pad FM | Halo Pad FM |
| 95 | SweepPad FM | SweepPad FM | SweepPad2 FM |
| 96 | Rain FM | Rain FM | Rain FM |
| 97 | SoundTrk FM | SoundTrk FM | SoundTrk FM |
| 98 | Crystal FM | Crystal FM | Crystal FM |
| 99 | Atmosphr FM | Atmosphr FM | Atmosphr2 FM |
| 100 | Bright FM | Bright FM | Bright FM |
| 101 | Goblins FM | Goblins FM | Goblins FM |
| 102 | Echoes FM | Echoes FM | Echoes FM |
| 103 | Sci-Fi FM | Sci-Fi FM | Sci-Fi FM |
| 104 | Sitar FM | Sitar FM | Sitar FM |
| 105 | Banjo FM | Banjo FM | Banjo FM |
| 106 | Shamisen FM | Shamisen FM | Shamisen FM |
| 107 | Koto FM | Koto FM | Koto FM |
| 108 | Kalimba FM | Kalimba FM | Kalimba FM |
| 109 | Bagpipe FM | Bagpipe FM | Bagpipe FM |
| 110 | Fiddle FM | Fiddle FM | Fiddle FM |
| 111 | Shanai FM | Shanai FM | Shanai FM |
| 112 | TnklBell FM | TnklBell FM | TnklBell FM |
| 113 | Agogo FM | Agogo FM | Agogo FM |
| 114 | SteelDrm FM | SteelDrm FM | SteelDrm FM |
| 115 | WoodBlok P126 | WoodBlok P126 | WoodBlok2 FM |
| 116 | TaikoDrm FM | TaikoDrm FM | TaikoDrm2 P66 |
| 117 | MelodTom R2 | MelodTom R2 | MelodTom R2 |
| 118 | Syn.Drum P120 | Syn.Drum P120 | Syn.Drum2 FM |
| 119 | RevCymbl FM | RevCymbl FM | RevCymbl FM |
| 120 | FretNoiz FM | FretNoiz FM | FretNoiz FM |
| 121 | BrthNoiz FM | BrthNoiz FM | BrthNoiz FM |
| 122 | Seashore WT? | Seashore WT? | Seashore WT? |
| 123 | Tweet FM | Tweet FM | Tweet FM |
| 124 | Telphone FM | Telphone FM | Telphone FM |
| 125 | Helicptr WT? | Helicptr WT? | Helicptr WT? |
| 126 | Applause WT? | Applause WT? | Applause WT? |
| 127 | Gunshot FM | Gunshot FM | Gunshot FM |

| PC | LSB 9 |
|---|---|
| 0 | 5-GrandPno FM |
| 1 | 5-BritePno FM |
| 2 | 5-E.GrandP FM |
| 3 | 5-HnkyTonk FM |
| 4 | 5-E.Piano1 FM |
| 5 | 5-E.Piano2 FM |
| 6 | 5-Harpsi. FM |
| 7 | 5-Clavi. FM |
| 8 | 5-Celesta FM |
| 9 | 5-Glocken FM |
| 10 | 5-MusicBox FM |
| 11 | 5-Vibes FM |
| 12 | 5-Marimba FM |
| 13 | 5-Xylophon FM |
| 14 | 5-TubulBel FM |
| 15 | 5-Dulcimer FM |
| 16 | 5-DrawOrgn FM |
| 17 | 5-PercOrgn FM |
| 18 | 5-RockOrgn FM |
| 19 | 5-ChrchOrg FM |
| 20 | 5-ReedOrgn FM |
| 21 | 5-Acordion FM |
| 22 | 5-Harmnica FM |
| 23 | 5-TangoAcd FM |
| 24 | 5-NylonGtr FM |
| 25 | 5-SteelGtr FM |
| 26 | 5-Jazz Gtr FM |
| 27 | 5-CleanGtr FM |
| 28 | 5-Mute.Gtr FM |
| 29 | 5-Ovrdrive FM |
| 30 | 5-Dist.Gtr FM |
| 31 | 5-GtrHarmo FM |
| 32 | 5-Aco.Bass FM |
| 33 | 5-FngrBass FM |
| 34 | 5-PickBass FM |
| 35 | 5-Fretless FM |
| 36 | 5-SlapBas1 FM |
| 37 | 5-SlapBas2 FM |
| 38 | 5-SynBass1 FM |
| 39 | 5-SynBass2 FM |
| 40 | 5-Violin FM |
| 41 | 5-Viola FM |
| 42 | 5-Cello FM |
| 43 | 5-ContraBs FM |
| 44 | 5-Trem.Str FM |
| 45 | 5-Pizz.Str FM |
| 46 | 5-Harp FM |
| 47 | 5-Timpani FM |
| 48 | 5-Strings1 FM |
| 49 | 5-Strings2 FM |
| 50 | 5-Syn.Str1 FM |
| 51 | 5-Syn.Str2 FM |
| 52 | 5-ChoirAah FM |
| 53 | 5-VoiceOoh FM |
| 54 | 5-SynVoice FM |
| 55 | 5-Orch.Hit FM |
| 56 | 5-Trumpet FM |
| 57 | 5-Trombone FM |
| 58 | 5-Tuba FM |
| 59 | 5-Mute.Trp FM |
| 60 | 5-Fr.Horn FM |
| 61 | 5-BrasSect FM |
| 62 | 5-SynBras1 FM |
| 63 | 5-SynBras2 FM |
| 64 | 5-SprnoSax FM |
| 65 | 5-Alto Sax FM |
| 66 | 5-TenorSax FM |
| 67 | 5-Bari.Sax FM |
| 68 | 5-Oboe FM |
| 69 | 5-Eng.Horn FM |
| 70 | 5-Bassoon FM |
| 71 | 5-Clarinet FM |
| 72 | 5-Piccolo FM |
| 73 | 5-Flute FM |
| 74 | 5-Recorder FM |
| 75 | 5-PanFlute FM |
| 76 | 5-Bottle FM |
| 77 | 5-Shakhchi FM |
| 78 | 5-Whistle FM |
| 79 | 5-Ocarina FM |
| 80 | 5-SquareLd FM |
| 81 | 5-Saw.Lead FM |
| 82 | 5-CaliopLd FM |
| 83 | 5-ChiffLd FM |
| 84 | 5-CharanLd FM |
| 85 | 5-Voice Ld FM |
| 86 | 5-Fifth Ld FM |
| 87 | 5-Bass &Ld FM |
| 88 | 5-NewAgePd FM |
| 89 | 5-Warm Pad FM |
| 90 | 5-PolySyPd FM |
| 91 | 5-ChoirPad FM |
| 92 | 5-BowedPad FM |
| 93 | 5-MetalPad FM |
| 94 | 5-Halo Pad FM |
| 95 | 5-SweepPad FM |
| 96 | 5-Rain FM |
| 97 | 5-SoundTrk FM |
| 98 | 5-Crystal FM |
| 99 | 5-Atmosphr FM |
| 100 | 5-Bright FM |
| 101 | 5-Goblins FM |
| 102 | 5-Echoes FM |
| 103 | 5-Sci-Fi FM |
| 104 | 5-Sitar FM |
| 105 | 5-Banjo FM |
| 106 | 5-Shamisen FM |
| 107 | 5-Koto FM |
| 108 | 5-Kalimba FM |
| 109 | 5-Bagpipe FM |
| 110 | 5-Fiddle FM |
| 111 | 5-Shanai FM |
| 112 | 5-TnklBell FM |
| 113 | 5-Agogo FM |
| 114 | 5-SteelDrm FM |
| 115 | 5-WoodBlok FM |
| 116 | 5-TaikoDrm FM |
| 117 | 5-MelodTom FM |
| 118 | 5-Syn.Drum FM |
| 119 | 5-RevCymbl FM |
| 120 | 5-FretNoiz FM |
| 121 | 5-BrthNoiz FM |
| 122 | 5-Seashore FM |
| 123 | 5-Tweet FM |
| 124 | 5-Telphone FM |
| 125 | 5-Helicptr FM |
| 126 | 5-Applause FM |
| 127 | 5-Gunshot FM |

## 鼓组

| 键 | 鼓组 PC 0、1 | 鼓组 PC 2 | 鼓组 PC 3 |
|---|---|---|---|
| 24 | Seq Click H FM | Seq Click H FM | Seq Click H FM |
| 25 | Brush Tap FM | Brush Tap FM | Brush Tap FM |
| 26 | Brush Swirl FM | Brush Swirl FM | Brush Swirl FM |
| 27 | Brush Slap FM | Brush Slap FM | Brush Slap FM |
| 28 | BrushTapSwirl FM | BrushTapSwirl FM | BrushTapSwirl FM |
| 29 | Snare Roll R9 | Snare Roll R9 | Snare Roll R9 |
| 30 | Castanet P127 | Castanet 2 R12 | Castanet 2 R12 |
| 31 | Snare L R1 | Snare Dry P119 | Snare Rock 2 P113 |
| 32 | Sticks FM | Sticks FM | Sticks FM |
| 33 | Bass Drum L R0 | BD Room L P117 | BD Rock L P112 |
| 34 | Open Rim Shot R7 | Open Rim Shot R7 | Open Rim Shot R7 |
| 35 | Bass Drum M R0 | BD DarkRoom P118 | BD Rock M P112 |
| 36 | Bass Drum H R0 | BD Room H P117 | BD Power P111 |
| 37 | ClosedRimShot R8 | ClosedRimShot R8 | ClosedRimShot R8 |
| 38 | Snare M R1 | Snare Snappy P116 | Snare Rock P110 |
| 39 | Hand Clap R10 | Hand Clap R10 | Hand Clap R10 |
| 40 | Snare H R1 | Snare Room P115 | Snare Power P109 |
| 41 | Floor Tom L R2 | Tom Room 1 P114 | Tom Power 1 P108 |
| 42 | Hi-Hat Closed R3 | Hi-Hat Closed R3 | Hi-Hat Closed R3 |
| 43 | Floor Tom H R2 | Tom Room 2 P114 | Tom Power 2 P108 |
| 44 | Hi-Hat Pedal R3 | Hi-Hat Pedal R3 | Hi-Hat Pedal R3 |
| 45 | Low Tom R2 | Tom Room 3 P114 | Tom Power 3 P108 |
| 46 | Hi-Hat Open R4 | Hi-Hat Open R4 | Hi-Hat Open R4 |
| 47 | Mid Tom L R2 | Tom Room 4 P114 | Tom Power 4 P108 |
| 48 | Mid Tom H R2 | Tom Room 5 P114 | Tom Power 5 P108 |
| 49 | Crash Cymbal 1 R6 | Crash Cymbal 1 R6 | Crash Cymbal 1 R6 |
| 50 | High Tom R2 | Tom Room 6 P114 | Tom Power 6 P108 |
| 51 | Ride Cymbal 1 R5 | Ride Cymbal 1 R5 | Ride Cymbal 1 R5 |
| 52 | Chinese Cymbal R6 | Chinese Cymbal R6 | Chinese Cymbal R6 |
| 53 | Ride Cymbal Cup FM | Ride Cymbal Cup FM | Ride Cymbal Cup FM |
| 54 | Tambourine R11 | Tambourine R11 | Tambourine R11 |
| 55 | Splash Cymbal R6 | Splash Cymbal R6 | Splash Cymbal R6 |
| 56 | Cowbell R12 | Cowbell R12 | Cowbell R12 |
| 57 | Crash Cymbal 2 R6 | Crash Cymbal 2 R6 | Crash Cymbal 2 R6 |
| 58 | Vibraslap R13 | Vibraslap R13 | Vibraslap R13 |
| 59 | Ride Cymbal 2 R5 | Ride Cymbal 2 R5 | Ride Cymbal 2 R5 |
| 60 | Bongo H R14 | Bongo H R14 | Bongo H R14 |
| 61 | Bongo L R14 | Bongo L R14 | Bongo L R14 |
| 62 | Conga H Mute R15 | Conga H Mute R15 | Conga H Mute R15 |
| 63 | Conga H Open R16 | Conga H Open R16 | Conga H Open R16 |
| 64 | Conga L R16 | Conga L R16 | Conga L R16 |
| 65 | Timbale H R17 | Timbale H R17 | Timbale H R17 |
| 66 | Timbale L R17 | Timbale L R17 | Timbale L R17 |
| 67 | Agogo H FM | Agogo H FM | Agogo H FM |
| 68 | Agogo L FM | Agogo L FM | Agogo L FM |
| 69 | Cabasa FM | Cabasa FM | Cabasa FM |
| 70 | Maracas R21 | Maracas R21 | Maracas R21 |
| 71 | Samba Whistle H FM | Samba Whistle H FM | Samba Whistle H FM |
| 72 | Samba Whistle L FM | Samba Whistle L FM | Samba Whistle L FM |
| 73 | Guiro Short R18 | Guiro Short R18 | Guiro Short R18 |
| 74 | Guiro Long R18 | Guiro Long R18 | Guiro Long R18 |
| 75 | Claves FM | Claves FM | Claves FM |
| 76 | Wood Block H P126 | Wood Block H P126 | Wood Block H P126 |
| 77 | Wood Block L P126 | Wood Block L P126 | Wood Block L P126 |
| 78 | Cuica Mute R19 | Cuica Mute R19 | Cuica Mute R19 |
| 79 | Cuica Open R20 | Cuica Open R20 | Cuica Open R20 |
| 80 | Triangle Mute FM | Triangle Mute FM | Triangle Mute FM |
| 81 | Triangle Open FM | Triangle Open FM | Triangle Open FM |
| 82 | Shaker R21 | Shaker R21 | Shaker R21 |
| 83 | Jingle Bells FM | Jingle Bells FM | Jingle Bells FM |
| 84 | Bell Tree FM | Bell Tree FM | Bell Tree FM |

| 键 | 鼓组 PC 4 | 鼓组 PC 5 | 鼓组 PC 6 |
|---|---|---|---|
| 24 | Seq Click H FM | Seq Click H FM | Seq Click H FM |
| 25 | Brush Tap FM | Brush Tap FM | Brush Tap FM |
| 26 | Brush Swirl FM | Brush Swirl FM | Brush Swirl FM |
| 27 | Brush Slap FM | Brush Slap FM | Brush Slap FM |
| 28 | BrushTapSwirl FM | BrushTapSwirl FM | BrushTapSwirl FM |
| 29 | Snare Roll R9 | Snare Roll R9 | Snare Roll R9 |
| 30 | Castanet 2 R12 | Castanet 2 R12 | Castanet 2 R12 |
| 31 | Snare Electro 2 P107 | Snare Techno P101 | Snare Tight P97 |
| 32 | Sticks FM | Sticks FM | Sticks FM |
| 33 | BD Gate L P106 | BD Analog 2 R1 | BD Jazz L P96 |
| 34 | Open Rim Shot R7 | Open Rim Shot R7 | Open Rim Shot R7 |
| 35 | BD Gate M P106 | BD Techno P100 | BD Jazz M P96 |
| 36 | BD Electro P105 | BD Analog FM | BD Jazz H P96 |
| 37 | ClosedRimShot R8 | RimShot Analog FM | ClosedRimShot R8 |
| 38 | Snare Electro M P104 | Snare Analog FM | Snare Jazz P95 |
| 39 | Hand Clap R10 | Hand Clap R10 | Hand Clap R10 |
| 40 | Snare Electro H P104 | Snare Analog 2 P99 | Snare Jazz 2 P94 |
| 41 | Tom Electro 1 P103 | Tom Analog 1 FM | Tom Jazz 1 P93 |
| 42 | Hi-Hat Closed R3 | HHClosed Analog FM | Hi-Hat Closed R3 |
| 43 | Tom Electro 2 P103 | Tom Analog 2 FM | Tom Jazz 2 P93 |
| 44 | Hi-Hat Pedal R3 | HHClosed Analog2 FM | Hi-Hat Pedal R3 |
| 45 | Tom Electro 3 P103 | Tom Analog 3 FM | Tom Jazz 3 P93 |
| 46 | Hi-Hat Open R4 | HHOpen Analog FM | Hi-Hat Open R4 |
| 47 | Tom Electro 4 P103 | Tom Analog 4 FM | Tom Jazz 4 P93 |
| 48 | Tom Electro 5 P103 | Tom Analog 5 FM | Tom Jazz 5 P93 |
| 49 | Crash Cymbal 1 R6 | Crash Analog P98 | Crash Cymbal 1 R6 |
| 50 | Tom Electro 6 P103 | Tom Analog 6 FM | Tom Jazz 6 P93 |
| 51 | Ride Cymbal 1 R5 | Ride Cymbal 1 R5 | Ride Cymbal 1 R5 |
| 52 | Reverse Cymbal P102 | Chinese Cymbal R6 | Chinese Cymbal R6 |
| 53 | Ride Cymbal Cup FM | Ride Cymbal Cup FM | Ride Cymbal Cup FM |
| 54 | Tambourine R11 | Tambourine R11 | Tambourine R11 |
| 55 | Splash Cymbal R6 | Splash Cymbal R6 | Splash Cymbal R6 |
| 56 | Cowbell R12 | Cowbell Analog FM | Cowbell R12 |
| 57 | Crash Cymbal 2 R6 | Crash Cymbal 2 R6 | Crash Cymbal 2 R6 |
| 58 | Vibraslap R13 | Vibraslap R13 | Vibraslap R13 |
| 59 | Ride Cymbal 2 R5 | Ride Cymbal 2 R5 | Ride Cymbal 2 R5 |
| 60 | Bongo H R14 | Bongo H R14 | Bongo H R14 |
| 61 | Bongo L R14 | Bongo L R14 | Bongo L R14 |
| 62 | Conga H Mute R15 | Conga Analog H FM | Conga H Mute R15 |
| 63 | Conga H Open R16 | Conga Analog M FM | Conga H Open R16 |
| 64 | Conga L R16 | Conga Analog L FM | Conga L R16 |
| 65 | Timbale H R17 | Timbale H R17 | Timbale H R17 |
| 66 | Timbale L R17 | Timbale L R17 | Timbale L R17 |
| 67 | Agogo H FM | Agogo H FM | Agogo H FM |
| 68 | Agogo L FM | Agogo L FM | Agogo L FM |
| 69 | Cabasa FM | Cabasa FM | Cabasa FM |
| 70 | Maracas R21 | Maracas 2 FM | Maracas R21 |
| 71 | Samba Whistle H FM | Samba Whistle H FM | Samba Whistle H FM |
| 72 | Samba Whistle L FM | Samba Whistle L FM | Samba Whistle L FM |
| 73 | Guiro Short R18 | Guiro Short R18 | Guiro Short R18 |
| 74 | Guiro Long R18 | Guiro Long R18 | Guiro Long R18 |
| 75 | Claves FM | Claves 2 FM | Claves FM |
| 76 | Wood Block H P126 | Wood Block H P126 | Wood Block H P126 |
| 77 | Wood Block L P126 | Wood Block L P126 | Wood Block L P126 |
| 78 | Cuica Mute R19 | Cuica Mute R19 | Cuica Mute R19 |
| 79 | Cuica Open R20 | Cuica Open R20 | Cuica Open R20 |
| 80 | Triangle Mute FM | Triangle Mute FM | Triangle Mute FM |
| 81 | Triangle Open FM | Triangle Open FM | Triangle Open FM |
| 82 | Shaker R21 | Shaker R21 | Shaker R21 |
| 83 | Jingle Bells FM | Jingle Bells FM | Jingle Bells FM |
| 84 | Bell Tree FM | Bell Tree FM | Bell Tree FM |

| 键 | 鼓组 PC 7 | 鼓组 PC 8 | 鼓组 PC 9 |
|---|---|---|---|
| 24 | Seq Click H FM | Seq Click H FM | 5-Seq Click H FM |
| 25 | Brush Tap 2 P92 | Brush Tap FM | 5-Brush Tap FM |
| 26 | Brush Swirl 2 WT? | Brush Swirl FM | 5-Brush Swirl FM |
| 27 | Brush Slap 2 P91 | Hi-Hat Closed R3 | 5-Brush Slap FM |
| 28 | BrushTapSwirl 2 P90 | Hi-Hat Pedal R3 | 5-BrushTapSwirl FM |
| 29 | Snare Roll R9 | Hi-Hat Open R4 | 5-Snare Roll FM |
| 30 | Castanet 2 R12 | Ride Cymbal 1 R5 | 5-Castanet FM |
| 31 | Snare BrushLoud P89 | SD Orchestra L P86 | 5-Snare L R1 |
| 32 | Sticks FM | Sticks FM | 5-Sticks FM |
| 33 | BD Jazz L 2 P88 | GranCassa Mute P85 | 5-Bass Drum L R0 |
| 34 | Open Rim Shot R7 | Open Rim Shot R7 | 5-Open Rim Shot FM |
| 35 | BD Jazz M 2 P88 | BD Orchestra R0 | 5-Bass Drum M R0 |
| 36 | BD Jazz H 2 P88 | Gran Cassa P85 | 5-Bass Drum H R0 |
| 37 | ClosedRimShot R8 | ClosedRimShot R8 | 5-ClosedRimShot FM |
| 38 | Brush Tap 2 P92 | Band Snare P84 | 5-Snare M R1 |
| 39 | Brush Slap 2 P91 | Castanet P127 | 5-Hand Clap FM |
| 40 | Brush Swirl 2 WT? | SD Orchestra H P86 | 5-Snare H R1 |
| 41 | Tom Brush 1 P87 | Timpani F P83 | 5-Floor Tom L R2 |
| 42 | Hi-Hat Closed R3 | Timpani F# P83 | 5-Hi-Hat Closed R3 |
| 43 | Tom Brush 2 P87 | Timpani G P83 | 5-Floor Tom H R2 |
| 44 | Hi-Hat Pedal R3 | Timpani G# P83 | 5-Hi-Hat Pedal R3 |
| 45 | Tom Brush 3 P87 | Timpani A P83 | 5-Low Tom R2 |
| 46 | Hi-Hat Open R4 | Timpani A# P83 | 5-Hi-Hat Open R4 |
| 47 | Tom Brush 4 P87 | Timpani B P83 | 5-Mid Tom L R2 |
| 48 | Tom Brush 5 P87 | Timpani C P83 | 5-Mid Tom H R2 |
| 49 | Crash Brush R6 | Timpani C# P83 | 5-Crash Cymbal 1 R6 |
| 50 | Tom Brush 6 P87 | Timpani D P83 | 5-High Tom R2 |
| 51 | RideCym Brush 1 R5 | Timpani D# P83 | 5-Ride Cymbal 1 R5 |
| 52 | Chinese Cymbal R6 | Timpani E P83 | 5-Chinese Cymbal R6 |
| 53 | Ride Cymbal Cup FM | Timpani F' P83 | 5-RideCymbalCup FM |
| 54 | Tambourine R11 | Tambourine R11 | 5-Tambourine FM |
| 55 | Splash Cymbal R6 | Splash Cymbal R6 | 5-Splash Cymbal R6 |
| 56 | Cowbell R12 | Cowbell R12 | 5-Cowbell FM |
| 57 | Crash Cymbal 2 R6 | Hand Cymbal H P82 | 5-Crash Cymbal 2 R6 |
| 58 | Vibraslap R13 | Vibraslap R13 | 5-Vibraslap FM |
| 59 | Ride Cymbal 2 R5 | Hand Cymbal L P82 | 5-Ride Cymbal 2 R5 |
| 60 | Bongo H R14 | Bongo H R14 | 5-Bongo H FM |
| 61 | Bongo L R14 | Bongo L R14 | 5-Bongo L FM |
| 62 | Conga H Mute R15 | Conga H Mute R15 | 5-Conga H Mute FM |
| 63 | Conga H Open R16 | Conga H Open R16 | 5-Conga H Open FM |
| 64 | Conga L R16 | Conga L R16 | 5-Conga L FM |
| 65 | Timbale H R17 | Timbale H R17 | 5-Timbale H FM |
| 66 | Timbale L R17 | Timbale L R17 | 5-Timbale L FM |
| 67 | Agogo H FM | Agogo H FM | 5-Agogo H FM |
| 68 | Agogo L FM | Agogo L FM | 5-Agogo L FM |
| 69 | Cabasa FM | Cabasa FM | 5-Cabasa FM |
| 70 | Maracas R21 | Maracas R21 | 5-Maracas FM |
| 71 | Samba Whistle H FM | Samba Whistle H FM | 5-SambaWhistle H FM |
| 72 | Samba Whistle L FM | Samba Whistle L FM | 5-SambaWhistle L FM |
| 73 | Guiro Short R18 | Guiro Short R18 | 5-Guiro Short FM |
| 74 | Guiro Long R18 | Guiro Long R18 | 5-Guiro Long FM |
| 75 | Claves FM | Claves FM | 5-Claves FM |
| 76 | Wood Block H P126 | Wood Block H P126 | 5-Wood Block H FM |
| 77 | Wood Block L P126 | Wood Block L P126 | 5-Wood Block L FM |
| 78 | Cuica Mute R19 | Cuica Mute R19 | 5-Cuica Mute FM |
| 79 | Cuica Open R20 | Cuica Open R20 | 5-Cuica Open FM |
| 80 | Triangle Mute FM | Triangle Mute FM | 5-Triangle Mute FM |
| 81 | Triangle Open FM | Triangle Open FM | 5-Triangle Open FM |
| 82 | Shaker R21 | Shaker R21 | 5-Shaker FM |
| 83 | Jingle Bells FM | Jingle Bells FM | 5-Jingle Bells FM |
| 84 | Bell Tree FM | Bell Tree FM | 5-Bell Tree FM |

## 工程采样

文件名按工程字段保留，部分后缀被截断。长度按 4002 字段计。

| 编号 | 名称 | 字节 |
|---|---|---|
| P127 | Castanet2_16k.ai | 481 |
| P126 | WOODBLK_20k.aif | 339 |
| P125 | Pizz_C1_10K.aif | 2680 |
| P124 | Pizz_C2_10K.aif | 2055 |
| P123 | Pizz_C4_12K.aif | 1948 |
| P122 | Timpa_C2_8k.aif | 5800 |
| P121 | OrchHit_C3_Nor_1 | 3964 |
| P120 | TriSytm_72_v11_1 | 32 |
| P119 | SnareDry_18k.aif | 1856 |
| P118 | KickDark_8k.aif | 771 |
| P117 | KickRoom_8k3.aif | 719 |
| P116 | SnareSnappy_16k. | 1552 |
| P115 | SnareRoom_22k2.a | 2044 |
| P114 | RoomTom16V.aif | 2273 |
| P113 | SnareRock2_12k.a | 2228 |
| P112 | KickRock_10k2.ai | 1368 |
| P111 | PoweBD11.aif | 2292 |
| P110 | SnareRock_16k.ai | 2376 |
| P109 | PoweSD12.aif | 2141 |
| P108 | PowerTom135.aif | 2405 |
| P107 | SD1_11.aif | 1382 |
| P106 | KickGate_12k2.ai | 1506 |
| P105 | BD11.aif | 1412 |
| P104 | SD2_11.aif | 2498 |
| P103 | Tom14e3.aif | 2327 |
| P102 | RevCym11.aif | 2062 |
| P101 | SnareTechno_20k2 | 945 |
| P100 | AnalgBD2_v12_12k | 1457 |
| P99 | AnalgSD4_v11_17k | 1481 |
| P98 | Cym_14k-2.aif | 3970 |
| P97 | JzSD-2H_v12_v15k | 2224 |
| P96 | JzBD-1_v12_13k.a | 1277 |
| P95 | JzSD-1_v12_15k.a | 1492 |
| P94 | SnareNtrl_20k.ai | 2154 |
| P93 | TomJazz_v16_13k. | 1504 |
| P92 | BrTap_v13_14k.ai | 1559 |
| P91 | BrSlap_v13_14k.a | 998 |
| P90 | BrSwirl_v15_14k. | 1979 |
| P89 | SnareBrushLoud_1 | 2288 |
| P88 | BDjaz2_v12_13k.a | 1089 |
| P87 | TomBrush_v16_14k | 1839 |
| P86 | SnareSymphony_16 | 2084 |
| P85 | GrnCasa_v16_11k. | 2021 |
| P84 | BandSD2_v14_17k. | 1404 |
| P83 | Timpani2_v15_13k | 2499 |
| P82 | HandCym_v16_18k. | 3261 |
| P81 | Piano_F3_1335k.a | 10112 |
| P80 | ChoirAah_G1_8K.a | 2135 |
| P79 | ChoirAah_C3_10K. | 2376 |
| P78 | ChoirAah_G4_12K. | 2271 |
| P77 | ChoirOoh_C2_8K.a | 2887 |
| P76 | ChoirOoh_C4_10K. | 2481 |
| P75 | SynVoice_G2_8k.a | 3432 |
| P74 | SynVoice_C4_11k. | 2712 |
| P73 | SynVoice_C5_14k. | 3101 |
| P72 | OrchHit_C3_11k.a | 4145 |
| P71 | VoiceLd._C2_8k.a | 3805 |
| P70 | VoiceLd._C3_10k. | 3165 |
| P69 | VoiceLd._C5_14k_ | 2353 |
| P68 | ChoirPad_C3_10k. | 3905 |
| P67 | ChoirPad_C5_14k. | 2893 |
| P66 | Tkdrm_60_v23_10k | 1784 |
