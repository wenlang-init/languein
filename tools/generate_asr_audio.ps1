# Regenerates the SAPI-synthesised demo WAV files in audio/ (Windows PowerShell 5.1 or PowerShell 7).
# Voice: Microsoft Huihui Desktop (zh-CN). Format: 16 kHz, mono, 16-bit PCM.
param([string]$OutDir = (Join-Path (Split-Path -Parent $PSScriptRoot) "audio"))
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.Speech
$synth = New-Object System.Speech.Synthesis.SpeechSynthesizer
$voice = $synth.GetInstalledVoices() | Where-Object { $_.VoiceInfo.Name -eq "Microsoft Huihui Desktop" }
if (-not $voice) { throw "Microsoft Huihui Desktop (zh-CN) voice is not installed on this machine." }
$synth.SelectVoice("Microsoft Huihui Desktop")
$synth.Rate = 0
New-Item -ItemType Directory -Force -Path $OutDir | Out-Null
$fmt = New-Object System.Speech.AudioFormat.SpeechAudioFormatInfo(16000, [System.Speech.AudioFormat.AudioBitsPerSample]::Sixteen, [System.Speech.AudioFormat.AudioChannel]::Mono)
$items = @(
  @("asr_demo.wav", "你好，欢迎使用语音输入。"),
  @("weather.wav",  "今天天气很好。"),
  @("offline.wav",  "手写输入和语音输入都是离线的。"),
  @("settings.wav", "请打开设置。"),
  @("china.wav",    "中华人民共和国。"),
  @("meeting.wav",  "明天上午九点开会。")
)
foreach ($it in $items) {
  $path = Join-Path $OutDir $it[0]
  $synth.SetOutputToWaveFile($path, $fmt)
  $synth.Speak($it[1])
  $synth.SetOutputToNull()
  Write-Output ("wrote " + $it[0] + " : " + $it[1])
}
$synth.Dispose()
