# tts — 文字转语音输出库（Windows SAPI 5）

版本：1.0.0（2026-12-25）　头文件：`include/tts.h`　静态库：`build/ucrt64/libtts.a`（CMake 别名 `tts::tts`）

## 1. 定位与后端

`tts` 是 softkbd 新增的文字转语音输出库，供虚拟软键盘的“朗读文本/停止朗读”和 WAV 导出使用。

- 后端：**Windows 自带的 SAPI 5 语音合成引擎**（COM 接口 `ISpVoice`；WAV 导出用 `ISpStream`）。这是操作系统组件，不是本项目自研模型；不需要下载模型或网络，也不随仓库分发语音包/二进制。
- 默认自动选择已安装的简体中文语音（按语音 Token 的 ID 含 `ZH-CN`/`ZH_TW` 或描述含 `Chinese`/`中文`/`Huihui` 优先）；本机选中 `Microsoft Huihui Desktop - Chinese (Simplified)`。可按名称子串显式选择其他已安装语音。
- 源文件：`src/tts.c`（SAPI COM 封装）、`src/tts_utils.c`（版本/错误文本/默认配置）。链接需要 `ole32`、`oleaut32`（CMake 已处理；GUID 在本项目 `tts.c` 内通过 `INITGUID` 实例化，另显式定义 `SPDFID_WaveFormatEx` 常量）。
- 仅 Windows 实现；其他平台编译为返回 `TTS_ERR_NOT_AVAILABLE` 的桩。

## 2. 错误码

| 值 | 名称 | 含义 |
|---:|---|---|
| 0 | `TTS_OK` | 成功 |
| -1 | `TTS_ERR_INVALID_ARGUMENT` | 空指针、非法结构大小、空文本、非法语速/音量、未知 flags、非法 UTF-8 |
| -5 | `TTS_ERR_NO_MEMORY` | 内存分配失败 |
| -9 | `TTS_ERR_NOT_AVAILABLE` | SAPI/COM 不可用、无法创建语音对象或系统无任何语音 |
| -10 | `TTS_ERR_SYNTHESIS` | `SetVoice`/`SetRate`/`SetVolume`/`SetOutput`/`Speak` 等调用失败 |
| -11 | `TTS_ERR_VOICE_NOT_FOUND` | 指定的 `voice_name` 未匹配到已安装语音 |
| -12 | `TTS_ERR_IO` | WAV 输出文件无法创建、绑定或关闭 |

`tts_strerror(err)` 返回英文说明；未知码返回 `"unknown error"`。

## 3. 配置与信息

```c
typedef struct tts_config {
    uint32_t struct_size;    /* sizeof(tts_config_t) 或 0 */
    const char *voice_name;  /* UTF-8 名称子串（描述或 Token ID，忽略大小写）；NULL/"" = 自动选中文 */
    int rate;                /* -10..10，0 正常 */
    int volume;              /* 1..100；0 按默认 100；>100 或 <0 非法 */
} tts_config_t;

typedef struct tts_info {
    char voice_name[160];    /* 当前语音完整描述（UTF-8） */
    int rate;
    int volume;
    int speaking;            /* 1 = SAPI 报告正在朗读 */
} tts_info_t;
```

`tts_config_init` 设置 `struct_size=sizeof`、`voice_name=NULL`、`rate=0`、`volume=100`。零初始化配置也合法：rate 0、volume 0 按默认 100 处理。

## 4. 函数

```c
const char *tts_version(void);                       /* "1.0.0" */
const char *tts_strerror(tts_error_t error);
void tts_config_init(tts_config_t *config);
tts_engine_t *tts_create(void);                      /* 默认配置；失败 NULL */
tts_error_t tts_create_ex(const tts_config_t *config, tts_engine_t **out_engine);
void tts_destroy(tts_engine_t *engine);
tts_error_t tts_speak(tts_engine_t *engine, const char *text, uint32_t flags);
tts_error_t tts_stop(tts_engine_t *engine);
int tts_is_speaking(const tts_engine_t *engine);
tts_error_t tts_set_rate(tts_engine_t *engine, int rate);
tts_error_t tts_set_volume(tts_engine_t *engine, int volume);
tts_error_t tts_get_info(const tts_engine_t *engine, tts_info_t *out);
tts_error_t tts_save_wav(tts_engine_t *engine, const char *text, const char *path);
```

- **tts_create_ex**：校验配置 → `CoInitializeEx(NULL, COINIT_APARTMENTTHREADED)` → `CoCreateInstance(CLSID_SpVoice, IID_ISpVoice)` → 枚举 `CLSID_SpObjectTokenCategory`（`SPCAT_VOICES`）选择语音并 `SetVoice` → `SetRate`/`SetVolume`。失败返回上述错误码且 `*out_engine = NULL`。
- **tts_speak**：`flags` 为 `TTS_SPEAK_SYNC(0)` 或 `TTS_SPEAK_ASYNC(1<<0)`；每次调用都带 `SVSFPurgeBeforeSpeak`，新朗读会打断/替换当前排队内容。文本为 UTF-8，内部转 UTF-16 传给 `ISpVoice::Speak`（非 XML，普通文本）。空文本/非法 UTF-8/未知 flags → `TTS_ERR_INVALID_ARGUMENT`。
- **tts_stop**：`ISpVoice::Speak(NULL, SVSFPurgeBeforeSpeak, NULL)`，立即停止并清队列。
- **tts_is_speaking**：`ISpVoice::GetStatus` 的 `dwRunningState & SPRS_IS_SPEAKING`。注意 SAPI 异步朗读从 `Speak` 返回到真正进入 speaking 状态有约 0.6 秒启动延迟；期间该函数可能返回 0。界面可结合自己的“已请求朗读”窗口（softkbd 用 900 ms 宽限期 + 轮询）显示状态。
- **tts_set_rate / tts_set_volume**：范围分别 -10..10、0..100；立即生效并记录到 info。
- **tts_get_info**：返回当前语音描述、rate、volume、speaking。
- **tts_save_wav**：不经过扬声器，把文本合成为 **16 kHz、单声道、16-bit PCM WAV** 写入 `path`（UTF-8；UTF-8→宽字符后传给 SAPI）。内部使用 `CLSID_SpStream` 的 `BindToFile(SPFM_CREATE_ALWAYS, SPDFID_WaveFormatEx, WAVEFORMATEX{PCM,1,16000,32000,2,16})`，`ISpVoice::SetOutput(stream)` → 同步 `Speak` → `SetOutput(NULL)` → `ISpStream::Close`。文件已存在则覆盖；失败返回 `TTS_ERR_IO`/`TTS_ERR_SYNTHESIS` 等，合成后恢复默认音频输出。
- **tts_destroy**：先 `Speak(NULL, SVSFPurgeBeforeSpeak)` 停止，再 Release、CoUninitialize；传 NULL 安全。

## 5. 线程与 COM 约束

SAPI 语音对象是 **STA（单元线程）COM 对象**：一个 `tts_engine_t` 必须在创建它的同一线程调用 `tts_speak/tts_stop/tts_is_speaking/tts_set_*/tts_get_info/tts_save_wav`。softkbd 在界面线程创建并使用它（异步朗读由 SAPI 自己在其工作线程播放，不阻塞消息循环）。库没有内部锁；不要跨线程并发调用同一引擎。若创建线程已有不同 COM 模型初始化，`CoInitializeEx` 返回 `RPC_E_CHANGED_MODE` 时库继续使用现有 COM 环境且不负责反初始化；其余初始化失败返回不可用。

## 6. 接入示例

```c
#include "tts.h"
#include <stdio.h>

int main(void) {
    tts_engine_t *tts = NULL;
    tts_info_t info;
    if (tts_create_ex(NULL, &tts) != TTS_OK) { fprintf(stderr, "TTS unavailable\n"); return 1; }
    tts_get_info(tts, &info);
    printf("voice: %s\n", info.voice_name);                     /* Microsoft Huihui Desktop ... */
    tts_save_wav(tts, "你好，欢迎使用语音输入。", "hello.wav");  /* 离线导出 WAV */
    tts_speak(tts, "你好，欢迎使用语音输入。", TTS_SPEAK_ASYNC);  /* 经默认音频输出朗读 */
    /* ...界面可轮询 tts_is_speaking(tts)，或直接 tts_stop(tts) ... */
    tts_destroy(tts);
    return 0;
}
```

## 7. 实测与限制

- 本机 `tts_tests.exe` 92 项检查全部通过：默认语音为 `Microsoft Huihui Desktop - Chinese (Simplified)`；`tts_save_wav("你好，欢迎使用语音输入。", ...)` 生成 110,606 字节 WAV，解析得到 PCM、单声道、16000 Hz、16-bit、约 3.46 秒、峰值幅度 28023（非静音）；`voice_name="Huihui"` 可显式选中；静音音量下异步朗读能观察到 speaking=1，随后 `tts_stop` 回到 0。
- **未做**：真实扬声器听感的主观验收（仅验证 SAPI 状态与 WAV 数据）、多语种/多音字读音质量、SSML/暂停/续读、播放进度、语音安装检测界面；这些不在当前库范围。
- SAPI 是 Windows 系统组件；它的可用性与已安装语音取决于 Windows 版本/语言包。无 SAPI 语音时 softkbd 仍可运行输入法功能，但朗读按钮禁用并显示不可用。
