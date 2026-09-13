# SatDump 插件编写指南

> 官方源码插件的分类、加载生命周期、事件接入点和目录实例见 [satdump_official_plugins_reference.md](satdump_official_plugins_reference.md)。本文保留为通用插件编写说明。

这是一份通用的 SatDump 插件说明，目标是帮助你从零编写一个可跨平台构建的插件，而不是针对某一个具体仓库的定制说明。

SatDump 的插件本质上是一个动态库。它在启动时扫描并加载插件，然后由插件把自己的处理模块注册到模块注册表中。插件通常不直接改动 SatDump 本体，而是通过模块、事件和 pipeline 参与工作。

## 1. 插件的职责

一个 SatDump 插件通常负责下面几类事情：

1. 提供新的处理模块。
2. 提供新的仪器解码器、数据解包器或产品生成器。
3. 扩展 SatDump 对某类卫星、协议或产品格式的支持。
4. 必要时提供自定义的 pipeline 配置、UI 或辅助工具。

插件不需要把所有功能都放进一个模块里。更常见的做法是把功能按层拆开：源输入、调制解调、帧提取、产品解码、产品后处理。

## 2. 插件在 SatDump 中的工作方式

SatDump 的核心抽象是 `ProcessingModule`。每个模块都声明：

- 输入类型。
- 输出类型。
- 参数。
- 处理函数 `process()`。
- UI 绘制函数 `drawUI()`。

插件加载后，会向全局模块注册表提供一个或多个模块工厂。SatDump 在运行 pipeline 时会按模块 ID 找到对应工厂，创建模块实例，然后按配置传入参数。

### 2.1 典型注册流程

常见模式是：

```cpp
class MyPlugin : public satdump::Plugin
{
public:
    void init()
    {
        satdump::eventBus->register_handler<RegisterModulesEvent>(
            [](const RegisterModulesEvent &evt)
            {
                REGISTER_MODULE_EXTERNAL(evt.modules_registry, MyModule);
            }
        );
    }
};

PLUGIN_LOADER(MyPlugin)
```

这里的关键点不是语法本身，而是流程：

- 插件初始化时订阅“注册模块”事件。
- 在事件回调里把模块工厂塞进注册表。
- SatDump 后续根据模块 ID 创建实例。

## 3. `ProcessingModule` 的基本结构

一个处理模块最少要做这些事：

- 定义模块 ID。
- 指定输入输出支持的类型。
- 从 JSON 参数中读取配置。
- 在 `process()` 中完成真正的处理。

SatDump 里常见的三种输入/输出数据类型是：

- `DATA_FILE`：文件输入输出。
- `DATA_STREAM`：字节流或环形缓冲流。
- `DATA_DSP_STREAM`：复数 IQ 这类 DSP 数据流。

### 3.1 模块的生命周期

一个模块通常按这个顺序运行：

1. 构造时读取参数并分配资源。
2. `init()` 建立内部处理链。
3. `process()` 消费输入并生成输出。
4. `stop()` 关闭线程、文件、流和缓冲区。

如果模块有 UI，还会周期性调用 `drawUI()` 显示状态。

### 3.2 输入输出类型

输入输出类型不是装饰项，它们决定了 SatDump 是否能把两个模块并行串接起来。

- 如果上游输出 `DATA_STREAM`，下游输入也支持 `DATA_STREAM`，SatDump 就可能把它们放进同一条实时链里。
- 如果模块只支持文件输入输出，那它会在 pipeline 中表现为离线步骤。

这也是为什么很多模块会同时支持“文件模式”和“流模式”。

## 4. CMake 跨平台写法

插件应尽量只依赖 SatDump 已安装好的头文件和库，而不是把本体源码当作子工程硬塞进去。

### 4.1 推荐原则

- 使用 C++17 或与 SatDump 一致的标准。
- 通过 `find_package()`、`find_path()`、`find_library()` 或显式 `SATDUMP_ROOT` 发现安装前缀。
- 插件编译成动态库。
- 安装到 SatDump 能扫描到的插件目录。

### 4.2 一个通用的 CMake 骨架

```cmake
cmake_minimum_required(VERSION 3.16)
project(my_satdump_plugin LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

set(SATDUMP_ROOT "" CACHE PATH "SatDump install prefix")

find_path(SATDUMP_INCLUDE_DIR
    NAMES core/module.h
    PATHS
        "${SATDUMP_ROOT}/include"
        /usr/include
        /usr/local/include
)

find_library(SATDUMP_CORE_LIBRARY
    NAMES satdump_core
    PATHS
        "${SATDUMP_ROOT}/lib"
        /usr/lib
        /usr/local/lib
)

add_library(my_satdump_plugin SHARED
    src/main.cpp
    src/my_module.cpp
)

target_include_directories(my_satdump_plugin PRIVATE
    "${SATDUMP_INCLUDE_DIR}"
)

target_link_libraries(my_satdump_plugin PRIVATE
    "${SATDUMP_CORE_LIBRARY}"
)
```

### 4.3 平台差异

- Windows：通常链接 `.lib`，输出 `.dll`。
- Linux：通常链接 `.so`，输出 `.so`。
- macOS：通常输出 `.dylib`。

如果你的插件还依赖第三方库，最好也通过 CMake 查找，不要把路径硬编码死在源码里。

## 5. 模块参数怎么设计

SatDump 的模块参数通过 JSON 传入。模块构造函数读取这些参数，再把它们映射到 DSP、帧同步、纠错或产品解码逻辑中。

### 5.1 参数分层

最好把参数按职责分开：

- 基础解调参数：采样率、符号率、频偏、AGC、I/Q 翻转。
- 载波与定时恢复参数：PLL 带宽、clock alpha、最大偏移。
- 帧提取参数：CADU 大小、ASM、差分解码、反随机化、RS 类型。
- 产品参数：是否保存中间文件、是否输出图片、是否输出未知产品。

### 5.2 设计原则

- 参数名尽量短，但要稳定。
- 必填参数在构造时直接报错。
- 可选参数要有合理默认值。
- 如果一个参数本质上是“模式”，就用字符串或枚举，而不是多个互斥 bool。

## 6. SatDump 常见处理层

SatDump 的 pipeline 通常可以理解为四层。

### 6.1 baseband 层

这一层处理原始复数 IQ 数据或等价基带数据。

典型工作包括：

- 读文件或流。
- 选择基带格式。
- I/Q 交换。
- DC block。
- 频率偏移修正。
- 多普勒修正。
- 重采样到合适的符号率附近。

这一层的核心目标是把“原始采样点”整理成适合后续解调的信号。

### 6.2 soft demod 层

这一层把复数采样转换成软判决符号，输出 soft bits 或软符号。

常见调制器包括：

- `psk_demod`
- `pm_demod`
- `fsk_demod`
- `sdpsk_demod`
- `xfsk_burst_demod`

这一层通常涉及：

- 匹配滤波。
- 载波恢复。
- 定时恢复。
- 星座旋转修正。
- 软判决输出。

### 6.3 cadu / frame extractor 层

这一层把 soft bits 转换成标准帧、CADU 或其他中间传输单元。

常见模块包括：

- `ccsds_simple_psk_decoder`
- `ccsds_conv_concat_decoder`
- `ccsds_ldpc_decoder`
- `s2_udp_cadu_extractor`

这一层负责的往往不是“知道图像是什么”，而是把通信链路的编码结构恢复出来。

### 6.4 products 层

这一层读取已恢复的帧、文件或数据集，然后生成最终产品。

常见输出包括：

- 图像。
- 元数据。
- HDF5、CBOR、DAT、JSON 这类中间或归档文件。
- 产品索引和数据集描述。

这一层是“业务解码”，也是最容易按卫星定制的层。

## 7. 常见解调器参数的原理

下面这些参数在 SatDump 的多个模块里反复出现。理解它们的物理意义，比死记模块名更重要。

### 7.1 `samplerate`

输入采样率。决定每秒输入多少个 IQ 样本。

它影响：

- 频率轴换算。
- PLL 和 clock recovery 的稳定性。
- 需要的缓存大小。
- 是否要重采样。

### 7.2 `symbolrate`

符号率，每秒多少个符号。

它和采样率一起决定 `sps = samplerate / symbolrate`。SatDump 会尽量把这个值保持在一个可处理区间内，否则就做重采样。

### 7.3 `buffer_size`

模块每次处理的样本块大小。

它影响：

- 吞吐量。
- UI 刷新节奏。
- 内存占用。
- 延迟。

### 7.4 `agc_rate`

自动增益控制的更新速度。

值越大，增益适应越快，但也更容易抖；值越小更平滑，但对幅度变化反应慢。

### 7.5 `dc_block`

是否启用直流偏移消除。

当接收机有明显 DC 偏置时，这个选项可以抹平中心峰值，避免把星座图“顶歪”。

### 7.6 `freq_shift`

频移补偿。

它本质上是在数字域把信号整体平移到目标载波附近，常用于已知下变频偏差或特定中频偏移。

### 7.7 `iq_swap`

交换 I/Q。

适用于某些采集链路把 I/Q 接反的情况。它不是“修错”，而是在数字域把复数坐标系翻回来。

### 7.8 `constellation`

调制方式，比如 `bpsk`、`qpsk`、`oqpsk`、`8psk`。

它决定：

- 星座点数。
- PLL 工作方式。
- 软判决映射。
- 是否需要特殊偏移处理。

### 7.9 `rrc_alpha`

根升余弦滤波器滚降系数。

它决定带宽边缘有多“软”。

- 小值：频谱更窄，但时域拖尾更长。
- 大值：频谱更宽，但时域响应更短。

### 7.10 `rrc_taps`

RRC 滤波器抽头数。

抽头越多，滤波器越精细，但计算量也越大。

### 7.11 `pll_bw` / `costas_bw`

PLL 或 Costas 环的带宽参数。

它决定环路对相位误差和频偏的响应速度。

- 太窄：容易慢，锁定时间长。
- 太宽：容易抖，抗噪变差。

### 7.12 `clock_alpha`

定时恢复环的综合调节参数。

在很多实现里，它会映射成两个内部增益：`clock_gain_omega` 和 `clock_gain_mu`。

### 7.13 `clock_gain_omega`

定时环对符号周期估计的响应力度。

它控制“每个采样周期的估计值”跟着误差调整得有多快。

### 7.14 `clock_mu`

定时环的相位位置。

可以理解为当前符号采样点在一个符号周期内的相对位置。

### 7.15 `clock_gain_mu`

定时环对相位误差的响应力度。

它和 `clock_gain_omega` 一起决定定时恢复的稳定性和灵敏度。

### 7.16 `clock_omega_relative_limit`

对定时环频率估计变化范围的限制。

它避免环路因为噪声或偶发错误而跑飞。

### 7.17 `has_carrier`

是否先做独立载波跟踪。

常见于某些 BPSK 或副载波链路。先把载波稳住，再送给后面的 Costas 环，会更稳一些。

### 7.18 `post_costas_dc`

是否在 Costas 之后再做一次 DC block。

有些链路在载波恢复后仍会残留偏置，做一次后置清理会更干净。

## 8. 常见帧解码参数的原理

### 8.1 `cadu_size`

一个 CADU 的总比特长度。

它决定帧同步器一次要找多长的结构。这个值如果设错，后面的反解码会连锁失败。

### 8.2 `asm`

同步标记。

它是帧头的固定图样，用来做相关检测和帧边界锁定。

### 8.3 `nrzm`

是否做 NRZ-M 差分解码。

某些链路先做差分编码，再做调制。接收端必须反向恢复，否则比特流会整体翻转或错位。

### 8.4 `derandomize`

是否反随机化。

CCSDS 链路常用随机化序列打散谱线，接收端需要按相同规则反转。

### 8.5 `derand_after_rs`

把反随机化放在 Reed-Solomon 之后还是之前。

这取决于具体链路约定。有些系统先反随机化再纠错，有些相反。

### 8.6 `derand_start`

从第几个字节开始反随机化。

有些头部字段不参与随机化，所以要从固定偏移之后才开始处理。

### 8.7 `rs_i`

Reed-Solomon 交织深度。

它表示 RS 编码是否跨多个帧交织。交织可以提高抗突发错误能力，但也增加解码复杂度。

### 8.8 `rs_type`

RS 码型，比如 `rs223`、`rs239`。

它决定每个码字的结构和冗余比例。

### 8.9 `rs_fill_bytes`

RS 填充字节数。

用于处理某些不是完整码字对齐的格式。

### 8.10 `rs_dualbasis`

RS 数据是否按 dual basis 表示。

这属于 GF(256) 编码表示法层面的差异，不是“是否纠错”的开关，而是“如何解释字节”的问题。

### 8.11 `rs_usecheck`

是否把 RS 结果作为是否输出的门槛。

开启后，RS 检测失败的帧会被丢弃。

### 8.12 `viterbi_ber_thresold`

Viterbi 译码器的 BER 门限。

它用于估计当前解码质量，门限过严会更容易判定失锁，过松则可能容忍太多错误。

### 8.13 `viterbi_outsync_after`

连续多少次不稳定后判定失同步。

这是锁定状态机的“容错计数器”。

### 8.14 `conv_rate`

卷积码码率，例如 `1/2`、`2/3`、`3/4`、`5/6`、`7/8`。

它决定卷积编码有多少冗余。码率越低，冗余越多，抗噪越强，但有效吞吐越低。

### 8.15 `ldpc_rate`

LDPC 码率。

原理上与卷积码类似，也是冗余和抗错能力之间的权衡，但基于 LDPC 码结构。

### 8.16 `ldpc_block_size`

LDPC 块大小。

它决定一个编码块里有多少比特参与迭代纠错。

### 8.17 `ldpc_iterations`

LDPC 迭代次数。

迭代越多，通常纠错能力更强，但计算开销更大。

## 9. 典型模块清单

SatDump 的模块很多，但从架构角度可以先记住这些代表：

- `psk_demod`：通用 PSK 软解调。
- `pm_demod`：相位调制类解调。
- `fsk_demod`：频移键控解调。
- `sdpsk_demod`：差分 PSK 相关处理。
- `ccsds_simple_psk_decoder`：简单 PSK + CCSDS 风格帧恢复。
- `ccsds_conv_concat_decoder`：卷积码 + 交织 + RS 的复合恢复。
- `ccsds_ldpc_decoder`：LDPC 路径。
- `s2_udp_cadu_extractor`：从 DVB-S2/TS 结构中提取 xRIT/CADU。
- `products_processor`：读取数据集并触发产品生成。

写插件时，最重要的不是把每个模块都背下来，而是搞清楚你的链路到底停在哪一层。

## 10. 实战建议

- 先决定模块是“解调器”、“帧提取器”还是“产品生成器”。
- 参数尽量跟着物理意义走，而不是跟着某个 UI 面板走。
- 离线文件处理和实时流处理最好都考虑到。
- 如果一个模块要被 pipeline 自动串起来，就让输入输出类型和上游下游对齐。
- 调试时优先看 lock 状态、BER、SNR、帧计数和输出文件数量。
