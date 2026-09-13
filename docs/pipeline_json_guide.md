# SatDump Pipeline JSON 参考

这份文档以 `D:\下载\SatDump-master` 的源码为准，解释 SatDump 当前真正支持的 pipeline JSON 结构、执行方式和参数合并规则。

先说结论：SatDump 的 pipeline 不是固定三层，也不是固定五层。`work` 里的层级名是自由字符串，源码只要求它是有序对象。常见名字有 `baseband`、`soft`、`bbframe`、`cadu`、`frm`、`frames`、`tcp`、`products`，但这只是习惯，不是语法限制。

## 1. 文件如何被加载

`loadPipelines()` 会递归读取 `pipelines/` 下所有 `.json` 文件，再合并用户侧 `pipelines.json` 的差异。它还支持一种文本级包含：如果文件里出现 `.json.inc`，会把那个字符串替换成同目录下对应文件的原文内容后再解析。

这意味着：

- `.json.inc` 不是标准 JSON 语法，而是 SatDump 的预处理约定。
- 包含文件必须本身也是可被插入 JSON 的片段。
- 这个包含是纯文本替换，不是 AST 级 include。

## 2. 顶层结构

一个 pipeline 条目大致长这样：

```json
{
  "example_id": {
    "name": "Example Name",
    "live": true,
    "live_cfg": [
      [1, 0],
      [2, 0]
    ],
    "frequencies": [
      ["Example Band", 1697000000]
    ],
    "parameters": {
      "samplerate": {
        "value": 6000000
      }
    },
    "work": {
      "baseband": {},
      "soft": {},
      "cadu": {},
      "products": {}
    }
  }
}
```

字段含义：

- `example_id` 是 pipeline 的内部 ID。
- `name` 是界面里显示的名字。
- `live` 表示是否支持实时运行。
- `live_cfg` 是实时模式的模块/通道映射。
- `frequencies` 是频点预设列表。
- `parameters` 是可编辑参数表。
- `work` 是实际处理链。

## 3. `work` 不是固定层级

源码里 `work` 会按 `ordered_json` 的插入顺序执行。每一层是一个对象，层名只是标签，不是系统保留关键字。

常见层级的实际用途是：

- `baseband`：输入整理、基带预处理。
- `soft`：软解调，输出软符号或 soft bits。
- `bbframe`：DVB-S2 这类 BBFrame 处理。
- `cadu`：CCSDS / CADU / 传输帧恢复。
- `frm`、`frames`：较泛化的帧解码层。
- `tcp`：网络发布或订阅。
- `products`：最终产品生成。

每个层级下面还能放多个模块。模块在同一层内的顺序同样由 JSON 对象顺序决定。

## 4. `work` 中模块怎么写

每个模块项的键名是模块 ID，值是传给构造函数的参数对象：

```json
"soft": {
  "psk_demod": {
    "constellation": "bpsk",
    "symbolrate": 293000,
    "rrc_alpha": 0.5,
    "pll_bw": 0.02
  }
}
```

这个例子表示：在 `soft` 层运行 `psk_demod`，并把右侧 JSON 直接喂给它。

SatDump 会先检查模块 ID 是否已经注册。没注册的模块会让整个 pipeline 被跳过。

## 5. 参数合并规则

运行时，SatDump 会把模块自己的参数和 pipeline 顶层 `parameters` 做一次浅层合并：

- 模块原有参数先作为底稿。
- 顶层 `parameters` 会覆盖同名字段。
- 顶层有而模块没有的字段会被直接补进去。
- 这是浅层覆盖，不是深度 merge。

这点很重要。比如模块里某个字段本来是对象，顶层如果同名，只会整块替换，不会递归合并里面的子键。

## 6. `parameters` 真正干什么

`parameters` 不是某个模块的私货，而是 pipeline 的全局可编辑参数表。`PipelineUISelector` 会把它变成界面上的表单控件，用户改完后再一起传给各模块。

典型用途：

- `samplerate` 预设值。
- `ts_input` 这类影响整条链路的开关。
- `year_override`、`start_timestamp` 这类会被多个后续模块间接使用的参数。

注意一个容易踩坑的点：当前 loader 并不会读取顶层单独写的 `samplerate` 字段。你要给界面预设采样率，应当写成 `parameters.samplerate.value`。很多现成 pipeline 里的顶层 `samplerate` 更像历史遗留或样例字段，不是 `parsePipelines()` 的入口。

## 7. `frequencies` 和 `samplerate`

`frequencies` 是 `[名字, 频率Hz]` 形式的数组，例如：

```json
"frequencies": [
  ["LRIT", 1697000000],
  ["HRIT", 1679000000]
]
```

它的作用是给录制界面或预设下拉框提供常用频点。

`parameters.samplerate.value` 则是实际会进入 UI 预设的采样率值。源码里会把它写入 `PipelinePreset.samplerate`，然后在界面里用作默认值。

## 8. `live_cfg`

`live_cfg` 支持两种形式。

### 8.1 直接数组

```json
"live_cfg": [[1, 0], [2, 0]]
```

### 8.2 对象形式

```json
"live_cfg": {
  "pkt_size": 10240,
  "default": [[1, 0], [2, 0], [3, 0]],
  "server": [[1, 0], [2, 0]],
  "client": [[3, 0]]
}
```

源码解释很直接：

- `default` 是正常实时运行配置。
- `server` 是服务端实时配置。
- `client` 是客户端实时配置。
- `pkt_size` 是网络包大小。

数组里的每个二元组都被读成 `std::pair<int, int>`，也就是内部模块/通道映射信息。文档层面不建议硬猜它的语义，最好把它理解成 SatDump 内部的实时连线表。

## 9. `input_override`

某个模块如果带了 `input_override`，它就不会默认接上一层的输出，而是改读 `output_directory/input_override` 指定的文件。

这适合：

- 跳过某一级中间结果。
- 复用已有中间产物。
- 单独测试某个解码环节。

## 10. 执行模型

在非实时模式下，SatDump 会按层顺序执行，每一层里的模块依次跑完再进入下一层。

有一个特殊优化：如果输入级别是 `baseband`，并且前两层各只有一个模块，而且这两个模块都支持流式输入输出，SatDump 会尝试并行跑前两步。这个优化可以通过 `disable_multi_modules` 参数关闭。

## 11. 一个更贴近源码的例子

```json
{
  "goes_lrit": {
    "name": "GOES-N LRIT",
    "live": true,
    "live_cfg": {
      "pkt_size": 10240,
      "default": [[1, 0], [2, 0], [3, 0]],
      "server": [[1, 0], [2, 0]],
      "client": [[3, 0]]
    },
    "frequencies": [["LRIT", 1691000000]],
    "parameters": {
      "samplerate": {
        "value": 6000000
      }
    },
    "work": {
      "baseband": {},
      "soft": {
        "psk_demod": {
          "constellation": "bpsk",
          "symbolrate": 293000,
          "rrc_alpha": 0.5,
          "pll_bw": 0.02,
          "max_sps": 3
        }
      },
      "cadu": {
        "ccsds_conv_concat_decoder": {
          "constellation": "bpsk",
          "cadu_size": 8192,
          "viterbi_ber_thresold": 0.3,
          "viterbi_outsync_after": 20,
          "derandomize": true,
          "nrzm": false,
          "rs_i": 4,
          "rs_type": "rs223",
          "rs_usecheck": true
        }
      },
      "products": {
        "goes_lrit_data_decoder": {
          "write_images": true
        }
      }
    }
  }
}
```

这个结构的意思是：先把 IQ 预处理，再做软解调，再做 FEC / 帧恢复，最后交给产品层。

## 12. 怎么选层

源码并不强制你使用某个固定层名，但按 SatDump 现有实现，最稳妥的放法是：

- 与采样、频偏、I/Q、PLL、定时恢复有关的参数，放 `soft` 前后相关模块。
- 与 Viterbi、LDPC、Turbo、反随机化、ASM、CADU 有关的参数，放 `cadu` 或 `frm`。
- 与图片、数据集、归档、导出有关的参数，放 `products`。
- 全局环境参数放 `parameters`。

## 13. 这一版和旧文档最大的差别

- 不再把 pipeline 写成固定三层。
- 明确指出 `work` 的层级名是自由字符串。
- 明确区分 `parameters.samplerate.value` 和顶层 `samplerate`。
- 说明 `getParameters()` 只是 UI/编辑器可见字段，不等于完整运行时 schema。
