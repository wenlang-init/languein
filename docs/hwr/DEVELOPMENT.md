# hwr 开发文档 — 构建、测试、运行与维护

版本：hwr 2.0.0（2026-12-25）

## 1. 环境

本机与持续验证环境：

- Windows x64，PowerShell 7.7.1
- MSYS2 UCRT64：`C:\msys64\ucrt64\bin`，GCC 16.2.0、CMake 4.4.5、Ninja 1.13.2、CTest 4.4.5
- Python 3.14（仅 CLI 黑盒测试与脚本），可选 Pillow 用于把预览 BMP 转为 PNG
- ONNX Runtime 1.31.1 运行库（随仓库 `third_party/onnxruntime/bin/` 提供）
- PP-OCRv6 small 模型与字典（随仓库 `models/ppocrv6/` 提供）

除 ONNX Runtime 外，运行时不需要安装任何 SDK 或联网。

## 2. 目录布局

| 路径 | 说明 |
|---|---|
| `include/hwr.h` | 公开 C API（2.0.0） |
| `src/hwr_engine.c` | 引擎生命周期、候选封装、示例模板查询与统计 |
| `src/hwr_ort.c` / `src/hwr_ort.h` | PP-OCRv6 后端：路径解析、加载运行库、笔画渲染、推理、解码、排序 |
| `src/hwr_utils.c` | 版本、错误文本、默认配置/选项 |
| `src/hwr_internal.h` | 内部结构定义 |
| `src/hwr_templates.inc` | 生成的 3,500 字示例模板（Arphic 数据，y 向下） |
| `src/hwr_cli.c` | 命令行演示与笔迹/模板查询 |
| `examples/hwr_gui.c` | 原生 Win32 手写板、自测与离屏预览 |
| `examples/hwr_quickstart.c` | 公开 API 最小示例 |
| `examples/hwr_sample.txt` | 示例笔迹文件（4 笔“中”模板），供 `--file` 演示 |
| `tests/test_hwr.c` | C 单元/行为测试（CTest：`hwr_unit`） |
| `tests/test_hwr_cli.py` | CLI 黑盒测试（CTest：`hwr_cli_integration`） |
| `tests/bench_hwr.c` | 引擎创建与单次识别基准 |
| `tests/run_gui_selftest.cmake` | 运行 GUI 自测并检查日志的 CTest 包装器 |
| `tools/build_hwr_templates.py` | 示例模板生成/校验（Python 标准库） |
| `models/ppocrv6/` | 第三方模型、字典、模型卡、校验和与说明 |
| `third_party/onnxruntime/` | 第三方 ONNX Runtime DLL、头文件、许可证与说明 |
| `docs/hwr/` | 本目录文档与测试报告 |
| `docs/images/hwr-ui.png` | 手写板离屏预览 |

## 3. 构建

### 3.1 脚本（推荐）

在项目根目录执行（PowerShell 7 / `pwsh`）：

```powershell
# 增量构建并跑全部 CTest（含其他引擎）
.\scripts\build_ucrt64.ps1 -RunTests

# 干净构建：删除 build\ucrt64 后重新配置、构建
.\scripts\build_ucrt64.ps1 -Clean

# CTest 之后直接运行各引擎 C 测试；-Benchmark 再运行三个基准
.\scripts\test_ucrt64.ps1 -SkipBuild -Benchmark
```

`-Clean` 仅允许删除项目 `build\` 下的目录。干净构建本机结果：**42 个构建步骤，零编译器告警**。

### 3.2 手动 CMake

```powershell
$env:PATH = 'C:\msys64\ucrt64\bin;' + $env:PATH
cmake -S . -B build\ucrt64 -G Ninja -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=C:/msys64/ucrt64/bin/gcc.exe ^
  -DCMAKE_MAKE_PROGRAM=C:/msys64/ucrt64/bin/ninja.exe -DPINYIN9_BUILD_TESTS=ON
cmake --build build\ucrt64 --parallel
```

（PowerShell 中续行请用反引号代替 `^`，或把命令写成一行。）

### 3.3 配置阶段自动复制的运行时资产

CMake 配置阶段（`configure_file`）把以下文件复制到构建目录，供所有 hwr 可执行文件查找：

```text
build\ucrt64\
  onnxruntime.dll
  onnxruntime_providers_shared.dll
  models\ppocrv6\
    ppocrv6_small_rec.onnx
    dict_v6.txt
```

因此修改模型或运行时文件后需要重新运行 CMake 配置（删除构建目录或重新执行 `build_ucrt64.ps1` / `cmake -S . -B build\ucrt64 ...`）。

增量构建 `hwr` 相关代码不需要重新复制资产，但若替换了模型文件务必重新配置。

### 3.4 目标与产物（`build\ucrt64\`）

| 目标 | 产物 | 说明 |
|---|---|---|
| `hwr`（别名 `hwr::hwr`） | `libhwr.a` | C11 静态库；不直接导入 ONNX Runtime，运行时加载 DLL |
| `hwr_cli` | `hwr_cli.exe` | 命令行演示 |
| `hwr_gui` | `hwr_gui.exe` | Win32 手写板（仅 WIN32 构建） |
| `hwr_quickstart` | `hwr_quickstart.exe` | 最小完整示例 |
| `hwr_tests` | `hwr_tests.exe` | C 单元测试 |
| `hwr_bench` | `hwr_bench.exe` | 基准 |

## 4. 测试

```powershell
# 全部 9 个 CTest（其他引擎 6 个 + hwr 3 个）
ctest --test-dir build\ucrt64 --output-on-failure

# 只跑 hwr
ctest --test-dir build\ucrt64 -R hwr --output-on-failure

# 直接运行单元测试（约 25 秒：含 3,500 次模板推理）
.\build\ucrt64\hwr_tests.exe

# CLI 黑盒测试（约 13 秒，107 项检查）
python tests\test_hwr_cli.py build\ucrt64\hwr_cli.exe

# GUI 自测（约 1 秒，22 项检查，写日志）
.\build\ucrt64\hwr_gui.exe --self-test build\ucrt64\hwr_gui_selftest.log
Get-Content build\ucrt64\hwr_gui_selftest.log

# 基准
.\build\ucrt64\hwr_bench.exe
```

当前本机结果：CTest **9/9 通过**（最终干净构建总耗时 52.60 秒）；hwr 单元 **5,132 项检查 0 失败**（约 28 秒）；CLI **107 项检查 0 失败**（约 15 秒）；GUI **22 项检查 0 失败**。详细数据、全量模板评估、真实 HWDB 图片探针与限制见 [TEST_REPORT.md](TEST_REPORT.md)。

测试需要模型、字典、ONNX Runtime DLL 位于 exe 同目录（CMake 已复制），或者设置对应环境变量指向有效文件。`hwr_tests.exe` 与 `test_hwr_cli.py` 可以显式传入路径/从项目根目录运行。

## 5. 运行时文件分发

发布一个使用 hwr 的程序时，至少需要：

```text
your_app.exe
onnxruntime.dll                   （third_party/onnxruntime/bin/）
onnxruntime_providers_shared.dll  （同上）
models\ppocrv6\ppocrv6_small_rec.onnx
models\ppocrv6\dict_v6.txt
LICENSES\APACHE-2.0.txt、LICENSES\ARPHICPL.TXT（若含模板/示例）
THIRD_PARTY_NOTICES.md、third_party/onnxruntime/ThirdPartyNotices.txt 等声明
```

若目录结构不同，可通过 `hwr_config_t`（`model_path` / `dict_path` / `runtime_path`）或环境变量 `HWR_PPOCR_MODEL` / `HWR_PPOCR_DICT` / `HWR_ORT_DLL` 指定。`hwr_config_t` 路径均为 UTF-8。

## 6. CLI 用法

```powershell
.\build\ucrt64\hwr_cli.exe --help
.\build\ucrt64\hwr_cli.exe --version                # hwr 2.0.0
.\build\ucrt64\hwr_cli.exe --demo
.\build\ucrt64\hwr_cli.exe --template 中            # 输出 4 行，每行 16 个 x,y，坐标 0..1，y 向下
.\build\ucrt64\hwr_cli.exe --file examples\hwr_sample.txt
.\build\ucrt64\hwr_cli.exe --query "100,40 300,50 600,48 900,60; 500,20 505,300 500,700"
.\build\ucrt64\hwr_cli.exe --query "<笔迹>" --limit 5
.\build\ucrt64\hwr_cli.exe --query "<笔迹>" --exact-only
```

笔迹格式：

- 每点写作 `x,y`，支持小数与负数；单位任意，x 向右、y 向下（屏幕坐标）。
- 同一笔的点用空格分隔；笔画用分号 `;` 或换行分隔；允许一个点单独成笔（会画成一个圆点）。
- 从文件读取时（`--file`）支持 `#` 开头的注释；文件最大 4 MB。
- 最多 24 笔、每笔最多 512 点。

输出示例（`--query` 4 笔“中”）：

```text
  候选（输入 4 笔，显示 10 个；按模型置信度降序）：
  [1] 中 | confidence=100.0% | distance=0.0000 | 笔画 4/4 | complete
  [2] 申 | confidence=0.0% | distance=1.0000 | 笔画 4/5 | stroke count differs
  ...
```

标签含义：`complete` = 候选在示例模板库中的笔画数恰好等于输入笔画数；`stroke count differs` = 模板库收录但笔画数不同；`no template` = 不在 3,500 字示例模板库（`stroke_count=0`）。这些标签只是信息，不参与模型排序。

Windows PowerShell 5 的 `>` 重定向默认写 UTF-16，若把 `--template 中` 输出重定向到文件再交给 `--file`，请使用 `|` 管道、`Out-File -Encoding utf8` 或 PowerShell 7（默认 UTF-8）。

退出码：0 成功；2 参数/笔迹解析错误、引擎创建失败或识别失败。

## 7. GUI 用法

```powershell
.\build\ucrt64\hwr_gui.exe
.\build\ucrt64\hwr_gui.exe --self-test build\ucrt64\hwr_gui_selftest.log
.\build\ucrt64\hwr_gui.exe --screenshot docs\images\hwr-ui.bmp   # 离屏渲染 24 位 BMP
```

- 左侧手写画布按鼠标/触控笔逐笔绘制；每次抬笔后自动识别并刷新右侧候选。
- 按钮：`撤销一笔`、`清空手写`、`重新识别`、`示例笔迹`（依次载入“中”“国”的模板笔迹）；顶部 `清空文本`。
- 右侧 8 行候选显示序号、汉字、置信度、已写笔画数与模板笔画数（或“模板库未收录”）。点击候选或按 `Enter` 上屏首选；上屏后手写区清空。
- 键盘：`Backspace` 撤销一笔，`Enter` 上屏首选，`Esc` 清空手写。
- 自测在隐藏窗口内用真实 `WM_LBUTTONDOWN/WM_MOUSEMOVE/WM_LBUTTONUP` 消息沿模板轨迹绘制，并真实点击候选/按钮；日志每项一行，最后 `SUMMARY checks=22 failures=0`。
- 预览：`--screenshot` 只渲染程序自己的画布（载入“国”模板状态），不截取桌面；`docs\images\hwr-ui.png` 由该 BMP 用 Pillow 转换得到（1160×780）。

若要更新预览：

```powershell
.\build\ucrt64\hwr_gui.exe --screenshot docs\images\hwr-ui.bmp
python -c "from PIL import Image; Image.open('docs/images/hwr-ui.bmp').convert('RGB').save('docs/images/hwr-ui.png', optimize=True)"
Remove-Item docs\images\hwr-ui.bmp
```

## 8. 示例模板生成与校验

```powershell
# 校验 src/hwr_templates.inc 与生成器一致（需要 hanzi-writer-data 2.0.1 解压目录）
python tools\build_hwr_templates.py --data <解压目录> --check

# 重新生成（--download 会把 2.0.1 tarball 缓存到 data/cache 并校验 SHA-256）
python tools\build_hwr_templates.py --data <解压目录>
```

- 数据目录需含 `<汉字>.json`（`medians` 字段）。
- 生成器输出 3,500 条记录、33,959 笔、1,086,688 字节点数据；`src/hwr_templates.inc` 6,832,786 字节，SHA-256 `2900855c2942b29d38b637b83c12ca74a1a5df329994701da83218f5716489b5`。
- y 轴翻转在生成器 `encode_character` 中；修改后需重新生成并同步更新 `THIRD_PARTY_NOTICES.md` 的修改声明。
- 该数据只影响示例、模板 API 与笔画数提示；不参与 PP-OCRv6 推理。

## 9. 更新 PP-OCRv6 模型或 ONNX Runtime

### 模型/字典

1. 从上游获取新的 `ppocrv6_small_rec.onnx` / `dict_v6.txt`，替换 `models/ppocrv6/` 下文件，更新 `SHA256SUMS`、`models/ppocrv6/README.md` 与 `THIRD_PARTY_NOTICES.md`。
2. 重新运行 CMake 配置复制到构建目录。
3. 兼容性要求：输入 1 个，rank 4、通道 3、高度 48（batch/宽度可动态）；输出 1 个，rank 3、最后一维 = 字典条目数 + 2。不满足时 `hwr_create_ex` 返回 `HWR_ERR_MODEL`。
4. 重新运行 hwr 测试并更新测试报告中的数字。

也可不替换仓库文件，直接在程序中通过 `hwr_config_t.model_path` / `dict_path` 加载其他兼容模型；默认自动查找仍使用 `ppocrv6_small_rec.onnx` 与 `dict_v6.txt`。

### ONNX Runtime

- DLL 版本与 `third_party/onnxruntime/include/onnxruntime_c_api.h` 的 `ORT_API_VERSION` 必须匹配；当前均为 1.31.1 / API 31。
- 替换 `bin/` 下两个 DLL 与 `include/` 头文件后，更新哈希、版本与 `ThirdPartyNotices.txt`，重新配置/构建。
- 运行时通过 `GetProcAddress(dll, "OrtGetApiBase")` 动态取 API，不需要导入库或修改链接参数。

## 10. 可调参数与调试

- 渲染参数在 `src/hwr_ort.c` 顶部：`HWR_CANVAS`、`HWR_INK_SPAN`、`HWR_PEN_RADIUS`、`HWR_INPUT_H/W`。改动后必须重跑全套测试并更新测试报告；当前参数下 48 个常用字模板识别 top1 46/48、抖动+仿射 47/48、稀疏采样 top5 48/48。
- 候选只保留 CJK 汉字：`hwr_is_cjk()`。若修改过滤范围，请同步更新文档与测试。
- 置信度：`hwr_backend_recognize()` 中对类别取时间维最大值，再转 `distance = 1.0 - score`。
- 创建失败时用 `hwr_create_ex` 返回码区分：`HWR_ERR_BACKEND` 通常是找不到/不兼容 `onnxruntime.dll`；`HWR_ERR_MODEL` 是模型/字典缺失、格式或接口不符、会话/推理失败。
- CLI 与演示在创建失败时打印 `hwr_strerror` 文本。GUI 在 `hwr_create` 返回 NULL 时弹窗提示检查运行时文件。
- 环境变量同名覆盖可能导致“明明目录里有文件却报错”：`HWR_PPOCR_MODEL` / `HWR_PPOCR_DICT` 显式指向不存在的文件时不会回退搜索。检查方法是清空这些变量或改用 `hwr_config_t`。

## 11. 编码约定

- C11；库与可执行文件在 GCC 下使用 `-Wall -Wextra -Wpedantic -Wshadow -Wconversion`（可执行文件不含 `-Wconversion`），要求零告警。ONNX Runtime 头文件通过 `SYSTEM` 包含目录引入以屏蔽第三方头的 pedantic 告警。
- 公共 API 只暴露 `include/hwr.h`；`hwr_ort.h` 是内部接口。
- 所有第三方模型/运行时交互集中在 `src/hwr_ort.c`；`hwr_engine.c` 不直接包含 ONNX Runtime 头文件。
- 新增公开字段/函数需要提升 `HWR_VERSION_*` 并更新 API 文档。

## 12. FAQ

**Q：为什么演示和测试里的字都能识别，但用户手写偶尔仍错？**  
模板轨迹是干净、标准的字形；真实手写有连笔、比例和风格差异。模型本身在公开 HWDB 真实图片抽样上 top1 为 30/31，但本引擎的笔画渲染管线没有经过真实人群/物理鼠标大规模测试，不能承诺 100%。

**Q：可以不带模型文件、像 1.0 那样只拷贝一个 exe 吗？**  
不行。识别由第三方 ONNX 模型完成，必须同时分发模型、字典与 ONNX Runtime DLL（约 40 MB）。`hwr_templates.inc` 编译进库，只用于示例与提示。

**Q：为什么不把模型权重嵌入二进制？**  
21 MB 权重转成 C 数组会显著拖慢编译并增大源码；保持官方文件原样也更便于校验哈希与遵守 Apache-2.0 声明的再分发。

**Q：`--exact-only` 能不能提高准确率？**  
不能，它只是按示例模板笔画数过滤候选，反而会排除模板库外的字。

**Q：怎么写了一半识别成别的字？**  
图像模型只看到已写的部分，会给出它认为最像的字（如“中”前 2 笔→“口”）。继续写完会自动重新识别。

## 13. 发布清单

- [ ] `scripts\build_ucrt64.ps1 -Clean -RunTests` 通过（当前 9/9）。
- [ ] `hwr_tests.exe`（当前 5,132 项）与 `python tests\test_hwr_cli.py ...`（当前 107 项）通过。
- [ ] `hwr_gui.exe --self-test ...` 日志 22 项全 PASS。
- [ ] `python tools\build_hwr_templates.py --data <dir> --check` 输出 up to date。
- [ ] `models/ppocrv6/SHA256SUMS` 与实际文件一致。
- [ ] 分发包包含 ONNX Runtime DLL、模型、字典以及 `LICENSES/APACHE-2.0.txt`、`LICENSES/ARPHICPL.TXT`、`third_party/onnxruntime/LICENSE`、`ThirdPartyNotices.txt`、`THIRD_PARTY_NOTICES.md`。
- [ ] 文档（本目录、根 README、第三方声明）中的版本号、数字与哈希已同步。
- [ ] 若重新生成了预览，`docs/images/hwr-ui.png` 与当前 UI 一致。
