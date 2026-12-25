# 词库来源与数据流水线

## 1. 上游数据

| 项目 | 值 |
|---|---|
| 数据包 | `@pinyin-pro/data` 1.3.1（`complete.json`） |
| 上游仓库 | https://github.com/chinese-data/pinyin-pro-data |
| 下载地址（固定版本） | https://registry.npmjs.org/@pinyin-pro/data/-/data-1.3.1.tgz |
| 下载包 SHA-256 | `f9c8d16bcb6882fb94ae60d65068b154d952533a43948e62c4ac0ae0e6bbd36a` |
| `complete.json` 大小 / SHA-256 | 18,896,053 字节 / `ede39817cbcdeb0d252fee6f5ac7b218326e5a6f3b52b9ce34c01e2c7ebe176b` |
| 上游许可证 | MIT，Copyright (c) 2024 Chinese-Data；全文见 `LICENSES/pinyin-pro-data-MIT.txt` |
| 原始条目数 | 348,838 |

上游 README 说明 `complete.json` 是 jieba 中文分词库词语拼音合集。每条记录形如
`"词"`: `["带声调拼音", 权重]`；权重是语料统计值，只在本项目内部作为排序先验。

## 2. 汉字白名单

- 文件：`data/char_whitelist_l1.txt`（3,500 字，SHA-256 `79a6c710013cc86617d5db65871f59b2d67dee72415d380a2cc7145a51450fe4`）。
- 来源：https://github.com/shengdoushi/common-standard-chinese-characters-table 的 `level-1.txt`。
- 内容：《通用规范汉字表》（2013）一级字表（常用字集）。原仓库未声明软件许可证，本项目仅把这份规范性字表当作数据清洗清单使用，不对字表内容主张版权；字表本身的权威来源是国务院公布的《通用规范汉字表》。
- 目的：上游 `complete.json` 混入了少量 GBK/UTF-8 乱码被错误解码后形成的高频伪词（例如 `銆`、`涓`、`锛`、`浜` 等）。只保留全部汉字都落在一级字表内的词条，可去掉这类噪声，同时保留约 90% 的常用词条。

## 3. 清洗与选词规则

实现位于 `tools/build_lexicon.py`，步骤如下：

1. 仅保留文本全部为 CJK 汉字、长度为 1–8 的源词条。
2. 仅保留所有字符都在一级字表白名单中的词条（本轮过滤掉 32,139 条候选范围内的词条）。
3. 拼音去声调：分解 Unicode 组合音标并去除附加符号；`ü/ǖ/ǘ/ǚ/ǜ` 统一写作 `v`，`u:` 也写作 `v`；忽略大小写，压缩空格。最终只允许 `[a-z]+( [a-z]+)*`。T9 引擎把字母转成 2–9 的数字串；T26 引擎直接保留字母，并为每个词条生成全拼/简拼/混拼形态（见 `docs/t26/DESIGN.md`）。
4. 按汉字长度分别排序并截断，避免新闻语料中的超长专名挤占全部配额：

| 长度（汉字） | 配额 | 最终条数（含人工补充） |
|---:|---:|---:|
| 1 | 3,500 | 3,510 |
| 2 | 14,000 | 14,010 |
| 3 | 2,500 | 2,522 |
| 4 | 1,200 | 1,216 |
| 5 | 200 | 206 |
| 6 | 100 | 105 |
| 7 | 60 | 60 |
| 8 | 40 | 40 |
| **合计** |  | **21,669** |

5. 合并 `data/curated.tsv`：以 `(汉字, 无调拼音)` 为键；已存在的词条权重取 `max(原权重, 人工权重)`，新词条直接加入。人工条目用于补充：
   - 上游缺失的高频字（如“不”）与口语词（“好的”“我的”“没问题”“什么时候”）；
   - 现代常用短语（“机器学习”“深度学习”“智能补齐”等）；
   - 常见整句（“我爱你”“今天天气很好”“我想你”等）；
   - 常见多音字次读音（如 行 háng、长 cháng、乐 yuè、重 chóng、为 wéi）；
   - 为 T26 简拼/混拼补充的高频词权重提升（“你好”“你好吗”“中国人”）。
6. 按权重从高到低、文本/拼音字典序稳定排序，输出 `data/lexicon.tsv` 与 C 字符串常量数组 `src/lexicon_embed.inc`。

## 4. 哈希记录

| 文件 | SHA-256 |
|---|---|
| `data/curated.tsv`（83 条人工补充，项目原创数据，MIT） | `3655b353d1fc7f95c1bb34ef25069e0dabc8cf5daa04d87b46bf106de1f929c1` |
| `data/lexicon.tsv` | `402949844526b00c7da1e50fbc67bf3bf28c0c3d4f24bccd22083b3414c8c81f` |
| `src/lexicon_embed.inc` | `b7e9b6f9920341529b9feee1384a1863598af09fc87d7e06f721106f72efbc86` |
| `data/char_whitelist_l1.txt` | `79a6c710013cc86617d5db65871f59b2d67dee72415d380a2cc7145a51450fe4` |
| 上游下载包 | `f9c8d16bcb6882fb94ae60d65068b154d952533a43948e62c4ac0ae0e6bbd36a` |

生成后可通过 `python tools/build_lexicon.py --source <complete.json> --check` 确认 `lexicon.tsv` 与 `lexicon_embed.inc` 与规则一致。

## 5. 重新生成

项目不要求在构建时联网；生成结果已随源码提交并嵌入库中。只有修改清洗规则、配额或人工词条时才需要重生成：

```powershell
$py = 'C:\Users\<用户名>\AppData\Local\Programs\Python\Python314\python.exe'
# 方式 A：从固定版本 URL 下载（校验下载包 SHA-256）到 data/cache/，再解压 complete.json
& $py tools\build_lexicon.py --download

# 方式 B：使用已解压的 complete.json
& $py tools\build_lexicon.py --source D:\data\complete.json

# 只检查生成结果是否为最新（CI 可用）
& $py tools\build_lexicon.py --source D:\data\complete.json --check
```

最终词库统计以 `pinyin9_get_stats` / `t26_get_stats` 为准：21,669 词条（3,510 单字、18,159 多字词）；T9 索引 32,879 个 Trie 节点；T26 从同一词库生成 133,446 个全拼/简拼/混拼形态、189,960 个 Trie 节点（Release，Windows UCRT64）。
