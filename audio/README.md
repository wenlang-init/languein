# 示例语音（asr 演示与自动化测试）

本目录的 6 个 WAV 文件均由本项目在 2026-12-25 使用 Windows 自带语音合成（System.Speech，`Microsoft Huihui Desktop`，zh-CN 女声）合成，用于离线语音识别演示、GUI 示例与自动化回归测试；不包含任何真人录音或第三方音频素材。

生成参数：16 kHz、单声道、16-bit PCM WAV；语速为默认值 0。文件可在本机用任意播放器播放。

| 文件 | 时长 | 合成文本（参考） | 默认配置下 asr 识别结果 | 备注 |
|---|---:|---|---|---|
| `asr_demo.wav` | 3.46 s | 你好，欢迎使用语音输入。 | 你好，欢迎使用语音输入。 | GUI 首个示例；逐字一致 |
| `weather.wav` | 2.38 s | 今天天气很好。 | 今天天气很好。 | 逐字一致 |
| `offline.wav` | 4.03 s | 手写输入和语音输入都是离线的。 | 手写输入和语音输入都是离线的。 | GUI 第三个示例；逐字一致 |
| `settings.wav` | 2.08 s | 请打开设置。 | 请打开设置。 | 逐字一致 |
| `china.wav` | 2.42 s | 中华人民共和国。 | 中华人民共和国。 | 逐字一致 |
| `meeting.wav` | 2.81 s | 明天上午九点开会。 | 明天上午9点开会。 | 模型把“九”写成阿拉伯数字“9”（语义一致，非逐字一致） |

参考文本按口语表达书写；“默认配置”指 asr 1.0 默认参数（small q5_1 模型、greedy、language=zh、内置简体中文领域提示词、8 线程）。不同线程数/模型/版本可能产生不同结果。

## 手工试听与识别

```powershell
# 在项目根目录或 build\ucrt64 目录均可（两处均有 audio\）
.\build\ucrt64\asr_cli.exe --file audio\asr_demo.wav
.\build\ucrt64\asr_cli.exe --file audio\meeting.wav
.\build\ucrt64\asr_gui.exe        # 点击“示例语音”依次载入 asr_demo / weather / offline
```

播放 WAV：Windows 资源管理器双击或 `powershell -c "(New-Object Media.SoundPlayer 'audio\asr_demo.wav').PlaySync()"`。

注意：这些是清晰的合成朗读语音，识别效果好不代表嘈杂环境、口音或即兴口语的准确率；真实麦克风输入需在 `asr_gui.exe` 或 `asr_cli.exe --mic` 中实测。
