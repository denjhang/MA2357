$ErrorActionPreference = "Stop"
Push-Location $PSScriptRoot
try {
  $flags = @("-std=c11","-O3","-Wall","-Wextra","-Werror","-pedantic")
  foreach ($file in @("ma1","ma2","ma_adpcm","ma_ports","ma5_voice","ma5_fifo","ma5_schedule","ma5_hv","ma_spatial","ma7_fm","ma_score","ma57_tone")) {
    & gcc @flags -c "$file.c" -o "$file.o"
    if ($LASTEXITCODE) { throw "Compile failed for $file" }
  }
  & ar rcs libma2357.a ma1.o ma2.o ma_adpcm.o ma_ports.o ma5_voice.o ma5_fifo.o ma5_schedule.o ma5_hv.o ma_spatial.o ma7_fm.o ma_score.o ma57_tone.o
  if ($LASTEXITCODE) { throw "Archive failed" }
  $cli = @()
  if ($env:OS -eq "Windows_NT") { $cli += "-municode" }
  # Stable PE timestamps let clean builds reuse byte-identical CLI evidence.
  & gcc @flags @cli ma1render.c libma2357.a -lm "-Wl,--no-insert-timestamp" -o ma1render.exe
  if ($LASTEXITCODE) { throw "MA1 renderer link failed" }
  & gcc @flags @cli hps.c libma2357.a -lm "-Wl,--no-insert-timestamp" -o ma2render.exe
  if ($LASTEXITCODE) { throw "Renderer link failed" }
  # Stable PE timestamp keeps the regression cache valid on unchanged builds.
  & gcc @flags ma57render.c libma2357.a -lm "-Wl,--no-insert-timestamp" -o ma57render.exe
  if ($LASTEXITCODE) { throw "MA5/7 renderer link failed" }
  & gcc @flags test.c libma2357.a -lm -o test.exe
  if ($LASTEXITCODE) { throw "Test link failed" }
  & gcc @flags state_dump.c -o state_dump.exe
  if ($LASTEXITCODE) { throw "State reader link failed" }
  & .\test.exe
  if ($LASTEXITCODE) { throw "Native regression failed" }
} finally {
  Pop-Location
}
