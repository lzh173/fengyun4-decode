# SatDump 解码器总览与参数原理

这份文档以 `D:\下载\SatDump-master` 的源码为准，专门整理 SatDump 当前内置的核心解码器、它们的参数，以及这些参数背后的信号处理含义。

先给结论：`src-core` 里当前注册了 15 个内置模块。插件还可以再扩展，所以“SatDump 一共支持多少解码器”没有一个固定上限；真正稳定的是这 15 个核心模块。

核心模块 ID 如下：

- `fsk_demod`
- `pm_demod`
- `psk_demod`
- `sdpsk_demod`
- `xfsk_burst_demod`
- `network_server`
- `network_client`
- `xrit_goesrecv_publisher`
- `s2_udp_cadu_extractor`
- `ccsds_conv_concat_decoder`
- `ccsds_simple_psk_decoder`
- `ccsds_ldpc_decoder`
- `ccsds_turbo_decoder`
- `products_processor`
- `soft2hard`

## 1. 一个重要前提：`getParameters()` 不等于完整 schema

SatDump 里很多模块的 `getParameters()` 只是 UI/编辑器用的字段列表，不保证和构造函数里真正消费的字段完全一致。

这意味着：

- 文档不能只抄 `getParameters()`。
- 需要同时看构造函数和 `init()`。
- 有些字段是旧版遗留，UI 里能看见，但运行时可能不再参与计算。

比如：

- `fsk_demod` 的 `getParameters()` 里有 `pll_bw`，但当前构造和流程里基本没有实际消费它。
- `ccsds_simple_psk_decoder` 的 `getParameters()` 里也列了 `viterbi_*`，但当前源码里这两个字段并不被它真正用来做 Viterbi 逻辑。

所以这份文档按“源码实际消费”为准。

## 2. 基带解调层

### 2.1 `fsk_demod`

输入：`DATA_FILE`、`DATA_DSP_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

原理：先做通用基带预处理，再进行鉴频、滤波、定时恢复，把 FSK 信号转成 soft symbols。

实际消费参数：

- `samplerate`：输入采样率，必填。
- `symbolrate`：符号率，用来计算 `sps` 和滤波器长度。
- `buffer_size`：处理块大小。
- `agc_rate`：AGC 更新速度。
- `dc_block`：是否做直流偏置消除。
- `freq_shift`：数字频移补偿。
- `iq_swap`：交换 I/Q。
- `enable_doppler`：是否启用多普勒补偿。
- `doppler_alpha`：多普勒跟踪平滑系数。
- `dump_intermediate`：是否保存中间 IQ。
- `min_sps` / `max_sps`：允许的每符号采样范围。
- `custom_samplerate`：强制使用的中间采样率。
- `satellite_frequency`：多普勒补偿所需的目标频率。
- `satellite_norad`：多普勒补偿所需的 NORAD ID。
- `qth_lon` / `qth_lat` / `qth_alt`：接收站地理位置。
- `start_timestamp`：文件模式下的起始时间戳。
- `baseband_format`：输入文件格式。

参数原理：

- `samplerate` 和 `symbolrate` 一起决定 `sps = samplerate / symbolrate`。
- `agc_rate` 越大，幅度归一化越快，但也更容易抖。
- `dc_block` 负责去掉接收机的直流峰。
- `freq_shift` 是把载波搬到更适合解调的位置。
- `enable_doppler` 会调用轨道和站点几何做频偏补偿，所以必须提供轨道号、频率和时间。
- `min_sps` / `max_sps` 决定是否需要自动重采样。

`getParameters()` 还列出了：`rrc_alpha`、`rrc_taps`、`pll_bw`、`clock_*` 等，但对 `fsk_demod` 来说，这些并不是当前这条代码路径的真实参数。

### 2.2 `psk_demod`

输入：`DATA_FILE`、`DATA_DSP_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

支持星座：`bpsk`、`qpsk`、`oqpsk`、`8psk`

实际消费参数：

- `samplerate`：输入采样率，必填。
- `symbolrate`：符号率。
- `constellation`：星座类型。
- `rrc_alpha`：根升余弦滚降系数，必填。
- `rrc_taps`：RRC 抽头数。
- `pll_bw`：Costas 环带宽，必填。
- `has_carrier`：是否先做独立载波跟踪，只允许 BPSK。
- `carrier_pll_bw`：载波跟踪环带宽。
- `carrier_pll_max_offset`：载波跟踪允许的最大频偏。
- `post_costas_dc`：Costas 后再做一次 DC block。
- `clock_alpha`：定时恢复综合系数。
- `clock_gain_omega` / `clock_gain_mu` / `clock_mu` / `clock_omega_relative_limit`：定时环参数。
- `costas_max_offset`：Costas 最大频偏容忍。

参数原理：

- `constellation` 决定星座点数和相位恢复方式。
- `rrc_alpha` 控制带宽和时域拖尾之间的权衡。
- `pll_bw` 控制 Costas 环锁定速度和稳定性。
- `has_carrier` 适合 BPSK 载波先行恢复的场景，后面再交给 Costas 环。
- `post_costas_dc` 适合某些残余偏置明显的链路。
- `oqpsk` 会改变允许的 `sps` 范围，并插入一拍 I/Q 处理。

### 2.3 `pm_demod`

输入：`DATA_FILE`、`DATA_DSP_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

实际消费参数：

- `samplerate`：输入采样率，必填。
- `symbolrate`：符号率。
- `pll_bw`：前级载波跟踪环带宽，必填。
- `pll_max_offset`：前级 PLL 最大频偏。
- `rrc_alpha`：RRC 滚降系数，必填。
- `rrc_taps`：RRC 抽头数。
- `costas_bw`：后级 Costas 环带宽。
- `clock_gain_omega` / `clock_gain_mu` / `clock_mu` / `clock_omega_relative_limit`：定时恢复参数。
- `resample_after_pll`：是否先 PLL 再重采样。
- `subcarrier_offset`：子载波偏移，没给时默认用 `symbolrate`。

参数原理：

- PM 链路通常先做 PLL 把相位稳住，再把 PM 转成等价 BPSK 域。
- `resample_after_pll` 会改变流水线顺序：先把载波弄稳，再重采样。
- `subcarrier_offset` 用来描述调制体上的副载波偏移，不是普通载波偏移。

### 2.4 `sdpsk_demod`

输入：`DATA_FILE`、`DATA_DSP_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

实际消费参数：

- `samplerate`：输入采样率，必填。
- `symbolrate`：符号率。
- `rrc_alpha`：RRC 滚降系数，必填。
- `rrc_taps`：RRC 抽头数。
- `clock_alpha` / `clock_gain_omega` / `clock_gain_mu` / `clock_mu` / `clock_omega_relative_limit`：定时恢复参数。

参数原理：

- 先做鉴频，再做 DC 清理，再低通和定时恢复。
- 它比通用 PSK 更接近“差分相位轨迹”的处理方式。

### 2.5 `xfsk_burst_demod`

输入：`DATA_FILE`、`DATA_DSP_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

实际消费参数：

- `samplerate`：输入采样率，必填。
- `symbolrate`：符号率。
- `fsk_deviation`：FSK 频偏，默认 `5e3`。
- 其余共用基带参数同 `BaseDemodModule`。

参数原理：

- 先按 Carson 规则附近做低通，再鉴频。
- 再重采样和 AGC2，最后用 Gardner 定时恢复。
- 这条链更适合突发式 FSK，而不是连续窄带链路。

### 2.6 `soft2hard`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

参数：无。

原理：把 soft bits 按正负阈值硬判成字节流，再打包成 `.frm`。

## 3. CCSDS / FEC / 帧恢复层

### 3.1 `ccsds_simple_psk_decoder`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

支持星座：`bpsk`、`qpsk`

实际消费参数：

- `ccsds`：输出扩展名是否按 CCSDS CADU 处理，默认 `true`。
- `constellation`：`bpsk` 或 `qpsk`。
- `cadu_size`：CADU 总比特数。
- `qpsk_swap_iq`：QPSK I/Q 互换。
- `qpsk_swap_diff`：QPSK 差分判决是否交换。
- `oqpsk_delay`：OQPSK 延迟补偿。
- `oqpsk_method2` / `oqpsk_method3`：OQPSK 特殊锁定处理方式。
- `nrzm`：是否做 NRZ-M 差分解码。
- `derandomize`：是否反随机化。
- `derand_after_rs`：反随机化放在 RS 前还是后。
- `derand_start`：从哪个字节开始反随机化，默认 `4`。
- `rs_i`：RS 交织深度，0 表示关闭。
- `rs_fill_bytes`：RS 填充字节数。
- `rs_dualbasis`：RS 是否按 dual basis 解释。
- `rs_type`：`rs223` 或 `rs239`。
- `rs_usecheck`：是否把 RS 结果作为有效性门槛。
- `asm`：同步头，十六进制字符串。

参数原理：

- BPSK 路径直接把软符号切成比特，再可选 NRZ-M 解码。
- QPSK 路径会尝试 0 度和 90 度两个相位面；如果不是差分模式，还会做两套 deframer 竞争锁定。
- `oqpsk_delay` 和 `oqpsk_method2/3` 是为 OQPSK 锁定偏移做的额外兼容分支。
- `rs_i` 一旦大于 0，就会启用 Reed-Solomon 修正。
- `derand_start` 默认为 4，是因为很多 CCSDS 帧头不参与随机化。

备注：这个模块的 `getParameters()` 目前只列了 `viterbi_outsync_after` 和 `viterbi_ber_thresold`，但这两个字段并不是它当前构造函数真正消费的核心参数。

### 3.2 `ccsds_conv_concat_decoder`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

支持星座：`bpsk`、`bpsk_90`、`qpsk`、`oqpsk`

实际消费参数：

- `ccsds`：输出 CADU 还是普通帧。
- `constellation`：星座类型。
- `iq_invert`：是否做 I/Q 反转。
- `cadu_size`：CADU 总比特数。
- `viterbi_outsync_after`：Viterbi 失同步计数门限。
- `viterbi_ber_thresold`：Viterbi 误比特率门限。
- `nrzm`：是否做 NRZ-M 差分解码。
- `derandomize`：是否反随机化。
- `derand_after_rs`：反随机化放在 RS 前还是后。
- `derand_start`：反随机化起点。
- `conv_rate`：卷积码码率，支持 `1/2`、`2/3`、`3/4`、`5/6`、`7/8`。
- `rs_i`：RS 交织深度。
- `rs_fill_bytes`：RS 填充字节数。
- `rs_dualbasis`：RS dual basis 标志。
- `rs_type`：`rs223` 或 `rs239`。
- `rs_usecheck`：RS 校验门控。
- `asm`：同步头十六进制字符串。

参数原理：

- 这一层是典型的“卷积码 + puncturing + deframer + RS”链。
- `conv_rate` 决定是否走 1/2 的原生 Viterbi，还是走 puncturing 的 depuncture 路径。
- `viterbi_outsync_after` 和 `viterbi_ber_thresold` 控制译码器何时判定锁定丢失。
- `bpsk_90` 和 `iq_invert` 是给相位翻转类链路准备的。

### 3.3 `ccsds_ldpc_decoder`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`、`DATA_STREAM`

支持星座：`bpsk`、`qpsk`、`oqpsk`

实际消费参数：

- `ccsds`：输出扩展名控制。
- `constellation`：星座类型。
- `derandomize`：是否对 LDPC 前软符号做反随机化。
- `ldpc_rate`：LDPC 码率字符串。
- `ldpc_block_size`：LDPC 块大小，若不写则由实现默认或规则推断。
- `ldpc_iterations`：LDPC 迭代次数。
- `internal_stream`：是否在 LDPC 后继续接内部 deframer。
- `internal_cadu_size`：内部 deframer 的 CADU 大小。
- `internal_asm`：内部同步头字符串。

参数原理：

- 先做相关器找 ASM，再修正相位歧义和 I/Q 交换。
- `ldpc_rate` 决定使用哪种 LDPC 码族。
- `ldpc_iterations` 越高，通常纠错能力越强，但 CPU 代价也更高。
- `internal_stream` 适合你已经拿到内部传输流，还要继续恢复成 CADU 的场景。

### 3.4 `ccsds_turbo_decoder`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`

实际消费参数：

- `turbo_rate`：`1/2`、`1/3`、`1/4`、`1/6`。
- `turbo_base`：`223`、`446`、`892`、`1115`。
- `turbo_iters`：Turbo 迭代次数。

参数原理：

- 先按 ASM 相关检测找帧边界。
- 然后做 Turbo 译码。
- 最后用 CRC 校验决定是否写出完整 CADU。
- `turbo_base` 决定码字长度和最终帧长度。

## 4. 网络和 xRIT 传输层

### 4.1 `network_server`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`

实际消费参数：

- `server_mode`：`default` 或 `udp_send`。
- `server_address`：绑定地址，必填。
- `server_port`：端口，必填。
- `pkt_size`：单包字节数，必填。

参数原理：

- `default` 模式使用 NNG PUB socket，通过 TCP 发布数据。
- `udp_send` 模式则直接往 UDP 发包。

### 4.2 `network_client`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`

实际消费参数：

- `client_mode`：`default` 或 `udp_listen`。
- `server_address`：默认模式下连接地址。
- `server_port`：端口，必填。
- `pkt_size`：默认模式下期望包大小。

参数原理：

- `default` 模式作为 NNG SUB 端订阅 TCP PUB。
- `udp_listen` 模式从 UDP 直接收包。

### 4.3 `xrit_goesrecv_publisher`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`

实际消费参数：

- `address`：绑定地址。
- `nanomsg_port`：端口。

参数原理：

- 这是一个 xRIT/GOESRecv 兼容发布器，不是通用 CADU 转发器。
- 代码里固定按 1024 字节输入块读取，并把其中特定 payload 通过 PUB socket 发出。

### 4.4 `s2_udp_cadu_extractor`

输入：`DATA_FILE`、`DATA_STREAM`

输出：`DATA_FILE`

实际消费参数：

- `pid`：要提取的 TS PID。
- `bb_size`：BBFrame 大小，按位计数。
- `ts_input`：可选，若为 `true`，则输入直接视作 MPEG-TS。

参数原理：

- 如果 `ts_input=false`，它会先把 BBFrame 解成 TS，再按 PID 过滤。
- 如果 `ts_input=true`，它直接拿 TS 继续走 PID 过滤。
- 通过检查同步字节 `1A CF FC 1D` 来确认 payload 是否真的是 CADU。

## 5. 产品层

### `products_processor`

输入：`DATA_FILE`

输出：`DATA_FILE`

参数：无。

原理：读取 `dataset.json`，然后调用产品处理管线，把数据集转成最终产品、图像和元数据。

## 6. 为什么这些参数值得按原理记

如果只记字段名，SatDump 的参数会显得很散；但按信号处理链来看，它们其实可以归成几类：

- 采样与预处理：`samplerate`、`buffer_size`、`iq_swap`、`dc_block`、`freq_shift`、`agc_rate`
- 载波和定时恢复：`pll_bw`、`clock_*`、`costas_bw`、`has_carrier`
- 星座与滤波：`constellation`、`rrc_alpha`、`rrc_taps`
- 帧同步与差分：`asm`、`nrzm`、`qpsk_swap_diff`
- FEC：`conv_rate`、`ldpc_rate`、`ldpc_block_size`、`ldpc_iterations`、`turbo_rate`、`turbo_base`
- 纠错后处理：`derandomize`、`rs_i`、`rs_type`、`rs_usecheck`

这也是写 pipeline 时最稳的思路：先确定链路属于哪一层，再填对应那层真正吃的参数。
# SatDump 解码器参数补充：Meteor-M2-x LRPT

## Meteor-M2-x 的特殊参数实现

官方 `pipelines/Meteor-M.json` 中，Meteor-M2-x LRPT 不是简单地把卫星名称换成 `M2-x`。它在解码链中使用了一个实际改变算法路径的布尔参数：

```json
{
  "meteor_lrpt_decoder": {
    "m2x_mode": true,
    "interleaved": true,
    "diff_decode": true,
    "viterbi_ber_thresold": 0.300,
    "viterbi_outsync_after": 20
  },
  "meteor_msumr_lrpt": {
    "m2x_mode": true,
    "max_fill_lines": 50
  }
}
```

这里必须区分两个同名参数：

| 参数位置 | 作用 |
| --- | --- |
| `cadu.meteor_lrpt_decoder.m2x_mode` | 选择 M2-x 的 **Viterbi + ASM/CADU + 解交织 + RS** 解码路径。它影响从软符号到 1024 字节 CADU 的生成。 |
| `products.meteor_msumr_lrpt.m2x_mode` | 选择 M2-x 的 **MSU-MR LRPT 数据格式和 CCSDS 时间字段**解析方式。它影响产品图像段和遥测时间，不参与前面的 FEC。 |

因此不能只在产品模块设置 `m2x_mode=true`，也不能把它理解为“卫星名称覆盖”。前者负责物理层/帧层格式，后者负责仪器产品层格式；官方 M2-x pipeline 通常两处都设为 `true`。

### 1. `meteor_lrpt_decoder.m2x_mode`：切换 CADU 解码器

实现位置：

```text
plugins/meteor_support/meteor/module_meteor_lrpt_decoder.cpp
plugins/meteor_support/meteor/deint.cpp
```

模块构造时读取 `m2x_mode`：

```cpp
m2x_mode = d_parameters.contains("m2x_mode")
              ? d_parameters["m2x_mode"].get<bool>() : false;
```

#### `false`：传统 Meteor LRPT 路径

传统路径使用固定的 `Viterbi27`，即约束长度 7 的 CCSDS 1/2 卷积码解码器。它先用 QPSK correlator 找同步字，再处理相位/符号交换，然后按固定长度工作：

```text
QPSK soft symbols
  -> Correlator
  -> phase / swap correction
  -> Viterbi27 (CCSDS R=1/2, K=7)
  -> optional differential decode
  -> CCSDS derandomizer
  -> RS(255,223), interleave 4
  -> CADU
```

该路径的同步依赖 `Correlator`，UI 显示 `Correlator` 锁定状态和相关值；它不是 M2-x 使用的路径。

#### `true`：M2-x 路径

M2-x 路径改用 `Viterbi1_2`，并创建 `BPSK_CCSDS_Deframer(8192)`：

```text
OQPSK soft symbols
  -> optional 80k interleaver separation
  -> Viterbi1_2 (R=1/2, BER/state driven)
  -> optional NRZ-M differential decode
  -> CCSDS ASM deframer, 8192-bit CADU
  -> derandomize bytes 4..1023
  -> RS(255,223), interleave 4
  -> valid 1024-byte CADU
```

构造代码把 `viterbi_ber_thresold` 和 `viterbi_outsync_after` 传给 `Viterbi1_2`。所以 M2-x pipeline 中这两个参数属于 Viterbi 软判决同步控制，而不是 RS 或产品参数：

- `viterbi_ber_thresold: 0.300`：Viterbi 内部 BER 估计超过该阈值时，解码器会认为当前路径不可靠；它不是 RS 后的整帧错误率。
- `viterbi_outsync_after: 20`：失去可靠同步后，连续达到该条件的处理策略由 `Viterbi1_2` 执行；它控制 Viterbi 状态何时退出同步，不是“等待 20 个 CADU”。

M2-x 模式的输出循环会从 Viterbi 输出中运行 ASM deframer。每找到一个 1024 字节 CADU，就对 `cadu[4]` 开始的 1020 字节做 CCSDS 解随机化，再执行四路交织 RS。只有 `errors[0..3]` 全部不为 `-1` 时才写出 CADU；因此此处实际启用了 RS 结果检查，即使 pipeline 中没有显式重复写 `rs_usecheck`。

### 2. `interleaved`：M2-x 80k 的符号级解交织

`interleaved` 不是普通 RS interleave 开关。它控制的是 M2-x 80k 信号在 Viterbi 前的两路符号交织处理。

在 `meteor_lrpt_decoder` 中：

```cpp
if (interleaved) {
    // 建立两个 DeinterleaverReader
    // 对同一输入分别恢复两条分支
    // 两条分支分别做 Viterbi
}
```

`DeinterleaverReader` 会：

1. 按 M2-x 特殊交织周期读取比当前输出长度更多的软样本。
2. 将软样本临时硬判决，用固定同步字 `27 4E D8 B1` 做自相关，估计交织标记的 bit offset 和旋转相位。
3. 跳过交织标记，按 `INTER_BRANCH_COUNT`、`INTER_BRANCH_DELAY` 将样本写入延迟线。
4. 恢复去交织后的软符号，并将相位旋转修正后的结果交给 Viterbi。

两个分支分别创建 `Viterbi1_2`。模块比较两路的 Viterbi 状态：

```cpp
if (viterbin2->getState() > viterbin->getState())
    use branch 2;
else
    use branch 1;
```

也就是说，程序不是把两路 Viterbi 输出拼接后再解码，而是选择当前同步状态更好的分支作为输出。该参数只应在信号确实带有这种 M2-x 交织结构时打开；错误打开会让输入样本被错误去交织，通常表现为 Viterbi 无法锁定、ASM 无法同步、RS 全红。

官方配置的区别很有说明性：

```text
meteor_m2-x_lrpt       72 ksym/s: m2x_mode=true, interleaved 未启用
meteor_m2-x_lrpt_80k   80 ksym/s: m2x_mode=true, interleaved=true
```

因此 `interleaved=true` 是 80k 变体的信号格式选择，不是所有 M2-x 接收都应无条件打开的增强选项。

### 3. `diff_decode`：NRZ-M 差分解码开关

M2-x 72k pipeline 使用 `ccsds_conv_concat_decoder`，没有使用旧 `meteor_lrpt_decoder`；M2-x 80k pipeline 使用 `meteor_lrpt_decoder`，其中设置了 `diff_decode=true`。旧解码器在 Viterbi 输出之后执行：

```cpp
if (diff_decode)
    diff.decode_bits(viterbi_out, vitout);
```

这一步是对 Viterbi 输出比特做 NRZ-M 差分恢复，用于处理相邻符号的状态编码。它发生在 ASM deframer 之前，因此作用是让后面的 CCSDS ASM 能看到正确的比特流；它不是图像差分、JPEG 差分，也不是 RS 解码。

在传统 `m2x_mode=false` 路径中，`diff_decode` 还决定 correlator 使用哪一个同步字，并在 Viterbi 后调用 `NRZMDiff::decode()`。所以参数含义是“输入体制是否需要差分恢复”，而不是“是否对所有 Meteor 数据都进行差分”。

### 4. `meteor_msumr_lrpt.m2x_mode`：产品层格式差异

实现位置：

```text
plugins/meteor_support/meteor/instruments/msumr/module_meteor_msumr_lrpt.cpp
plugins/meteor_support/meteor/instruments/msumr/lrpt/segment.cpp
```

产品模块读取：

```cpp
bool meteorm2x_mode = d_parameters["m2x_mode"].get<bool>();
lrpt::MSUMRReader msureader(meteorm2x_mode);
```

它把这个值传到 `Segment`。每个 MSU-MR 图像段头包含日、毫秒和微秒字段。M2-x 模式使用带 day 的 CCSDS 时间解析：

```cpp
if (meteorm2x_mode)
    timestamp = parseCCSDSTimeFullRaw(data, 11322);
else
    timestamp = parseCCSDSTimeFullRaw(data, 0);
```

含义是：

- `true`：按 M2-x 段头的完整时间格式解释，包含 day 字段，起始偏移为 `11322`。
- `false`：按旧 Meteor LRPT 的兼容方式解析，忽略 day，起始偏移为 `0`。

这会影响图像行/段的时间戳、后续投影和遥测时间关联。它不改变 Huffman、IDCT 或 JPEG-like 图像块的基本解码算法：段仍然检查 `QT/DC/AC/QFM`，再用 Huffman、量化表和 IDCT 恢复 8-bit MSU-MR 图像。

产品模块还在 APID 70 遥测包上采用同样的区别：M2-x 使用 `parseCCSDSTimeFullRaw(..., 11322)`，旧模式使用偏移 `0`。因此如果只把产品 `m2x_mode` 设错，图像仍可能“能解出来”，但时间轴、遥测温度/视场标定关联和地图投影会错位。

### 5. M2-x 还会影响卫星识别，但不是同一个参数

`satellite_number` 是另一个独立的 pipeline 参数，默认 `Auto`。产品模块先统计传输中的 MSU-MR satellite ID，再根据 `satellite_number` 做覆盖：

```text
Auto -> 使用传输 ID 的众数
M2   -> serial 0, NORAD 40069
M2-2 -> serial 2, NORAD 44387
M2-3 -> serial 3, NORAD 57166
M2-4 -> serial 4, NORAD 59051
```

它主要影响卫星名称、NORAD/TLE 和对应的投影/标定资源。`satellite_number` 不会选择 Viterbi、去交织或时间格式；不要用它替代 `m2x_mode`。

### 6. 参数选择表

| Pipeline | 软解调 | CADU 模块 | 关键参数 | 产品模块 |
| --- | --- | --- | --- | --- |
| `meteor_m2_lrpt` | QPSK 72k | `meteor_lrpt_decoder` 或旧兼容链 | `m2x_mode=false` | `meteor_msumr_lrpt.m2x_mode=false` |
| `meteor_m2-x_lrpt` | OQPSK 72k | `ccsds_conv_concat_decoder` | `nrzm=true`、`rs_usecheck=true` | `m2x_mode=true` |
| `meteor_m2-x_lrpt_80k` | OQPSK 80k | `meteor_lrpt_decoder` | `m2x_mode=true`、`interleaved=true`、`diff_decode=true` | `m2x_mode=true` |

注意：当前官方 72k M2-x pipeline 使用的是通用 `ccsds_conv_concat_decoder`，它把 `nrzm=true`、OQPSK、Viterbi、ASM、RS 检查放在通用 CCSDS 模块中；当前官方 80k pipeline 使用的是 Meteor 专用 `meteor_lrpt_decoder`。两者都属于 M2-x，但不能把一个模块的全部参数机械复制到另一个 pipeline。

## 解码判断顺序

遇到 M2-x 数据时建议按这个顺序排查：

1. 先确认 72k 还是 80k，决定是否使用 `ccsds_conv_concat_decoder` 或 `meteor_lrpt_decoder`。
2. 检查 OQPSK 与符号率是否匹配；错一个，后面所有状态都会异常。
3. 80k 再确认 `interleaved=true`，观察 Viterbi 是否能够锁定。
4. 确认 `diff_decode=true` 是否与该录制的体制一致；它应在 ASM deframer 前生效。
5. 检查 Deframer 是否 `SYNCED`，再看四个 RS 分支是否成功。
6. 最后检查产品层 `m2x_mode` 和 `satellite_number`，确认时间轴、TLE 和标定是否正确。
## SatDump-ui 中的 Meteor-M2-x 选项配置

这一节只回答一个核心问题：Meteor-M2-x 的选项如何在 SatDump-ui 中出现，又如何进入解码模块。

> `parameters` 节点定义普通用户界面；`work` 节点定义官方 pipeline 固定的模块和算法路径。

SatDump-ui 并没有为 Meteor 单独硬编码参数窗口。它读取 pipeline JSON 中的 `type`、`name`、`value`、`options` 和 `description`，通过通用参数组件自动生成控件。因此，普通界面能够修改的是 `parameters` 中声明的项目，而不是 `work` 中所有模块参数。

### 1. 在界面中选择正确的 pipeline

`pipelines/Meteor-M.json` 向 UI 注册了两个 M2-x 接收方案：

| JSON key | UI 显示名 | 固定解码路径 |
| --- | --- | --- |
| `meteor_m2-x_lrpt` | `METEOR M2-x LRPT 72k` | OQPSK 72 ksym/s，`ccsds_conv_concat_decoder` |
| `meteor_m2-x_lrpt_80k` | `METEOR M2-x LRPT 80k` | OQPSK 80 ksym/s，`meteor_lrpt_decoder` 与 80k 去交织 |

72k/80k 是两个不同 pipeline，不是卫星型号下拉框中的选项。选择 pipeline 时，SatDump 已经同时选择了 symbol rate、CADU 解码器和相应的 M2-x 算法参数。

### 2. 普通参数面板实际显示什么

| UI 标签 | JSON key | 控件 | 72k 默认值 | 80k 默认值 |
| --- | --- | --- | --- | --- |
| `METEOR Satellite` | `satellite_number` | 下拉框 | `Auto` | `Auto` |
| `Use RS Check` | `rs_usecheck` | 复选框 | `true` | 不提供 |
| `Fill Missing Data` | `fill_missing` | 复选框 | `false` | `false` |

`METEOR Satellite` 的候选项为 `Auto`、`M2`、`M2-2`、`M2-3`、`M2-4`。`Auto` 使用下传数据中的卫星 ID；手工选择用于覆盖它，影响产品命名、NORAD/TLE 和相应产品元数据，不负责切换 72k/80k 解码算法。

`Use RS Check` 只在官方 72k M2-x pipeline 的普通参数中暴露。开启时，UI 值覆盖 `ccsds_conv_concat_decoder.rs_usecheck`，使 RS 校验失败的数据不继续进入产品层。80k 使用专用 `meteor_lrpt_decoder`，官方普通参数面板没有提供这个开关。

`Fill Missing Data` 会传给产品模块。开启后生成 `MSU-MR (Filled)` 产品目录，用产品层补线处理减轻干扰或丢信号造成的黑线；它不改变前端解调和 FEC。

### 3. JSON 字段如何变成 UI 控件

通用实现位于 `src-core/core/params.cpp` 的 `EditableParameter`：

```text
type = "options"  -> ImGui::Combo
type = "bool"     -> ImGui::Checkbox
type = "int"      -> ImGui::InputInt
type = "float"    -> ImGui::InputDouble
```

左列显示 JSON 的 `name`。鼠标悬停在名称上时，如果存在 `description`，UI 使用 `ImGui::SetTooltip()` 显示说明。`options` 的当前字符串由组合框索引转换回来；`bool` 直接返回布尔值。

例如用户选择：

```text
METEOR Satellite  = M2-3
Use RS Check      = true
Fill Missing Data = false
```

`PipelineUISelector::getParameters()` 最终产生类似：

```json
{
  "samplerate": 1000000.0,
  "satellite_number": "M2-3",
  "rs_usecheck": true,
  "fill_missing": false
}
```

这里得到的是扁平的运行参数对象，不是包含 `soft`、`cadu`、`products` 的完整 pipeline JSON。

### 4. UI 值如何进入每个模块

参数调用链为：

```text
PipelineUISelector::renderParamTable()
    -> EditableParameter::draw()
    -> PipelineUISelector::getParameters()
    -> processing::process() / LivePipeline
    -> Pipeline::run()
    -> Pipeline::prepareParameters()
    -> module d_parameters
```

离线页在 `src-interface/offline.cpp` 读取 `getParameters()`；实时接收在 `src-interface/recorder/recorder_proc.cpp` 把同样的对象交给 `LivePipeline`。scheduler 保存的也是 `pipeline_name` 和 `pipeline_params`，以后通过 `setParameters()` 恢复控件值。

`Pipeline::prepareParameters(module_params, pipeline_params)` 先复制模块自身的参数，再将 UI 产生的所有 pipeline 参数逐项覆盖或插入：

```text
final_parameters = module.parameters
for each UI pipeline parameter:
    key 已存在 -> 覆盖模块默认值
    key 不存在 -> 插入该参数
```

所以 72k 的关键传递关系是：

```text
UI rs_usecheck
    -> cadu.ccsds_conv_concat_decoder.d_parameters["rs_usecheck"]

UI satellite_number / fill_missing
    -> products.meteor_msumr_lrpt.d_parameters
```

实际上，扁平 pipeline 参数会合并给每一个执行模块；模块只读取自己关心的 key。这个机制让一个顶层 UI 选项可以覆盖同名模块默认值，也允许产品模块读取未在自己 `work` 配置中重复声明的选项。

### 5. 哪些参数在普通 UI 中不能修改

以下项目位于 `work` 内，没有在顶层 `parameters` 中声明为带 `type` 的可编辑参数，因此不会出现在普通参数表：

| Pipeline | 固定参数 |
| --- | --- |
| 72k | `symbolrate=72e3`、`nrzm=true`、`rs_i=4`、`rs_type=rs223`、产品层 `m2x_mode=true` |
| 80k | `symbolrate=80e3`、`m2x_mode=true`、`interleaved=true`、`diff_decode=true`、产品层 `m2x_mode=true` |
| 两者 | `viterbi_ber_thresold=0.300`、`viterbi_outsync_after=20`、`max_fill_lines=50` |

也就是说，用户正常使用时应选择正确的 72k 或 80k pipeline，而不是寻找一个叫做 `m2x_mode` 或 `interleaved` 的普通复选框。

### 6. Advanced Parameters 的作用

当设置中的 advanced mode 开启时，`PipelineUISelector::renderParamTable()` 会显示 `Advanced Parameters`。这里使用 `widgets::JSONTableEditor` 直接编辑 `selected_pipeline.steps` 中每个 module 的 JSON 参数。

| UI 区域 | 编辑对象 | 适用场景 |
| --- | --- | --- |
| 普通 Pipeline Parameters | 顶层 `parameters` | 日常选择卫星、RS 检查和缺行填充 |
| Advanced Parameters | `work.soft`、`work.cadu`、`work.products` 的模块参数 | 调试非标准信号或验证算法参数 |

Advanced Parameters 因而可以改到 `interleaved`、`diff_decode`、`m2x_mode` 或 Viterbi 阈值，但这些不是面向普通接收流程的卫星选项。修改它们会直接改变模块构造时收到的 JSON；对标准 Meteor-M2-x 信号，官方 72k/80k pipeline 的固定组合才是基准。

### 7. 完整的 UI 参数流

```text
选择 METEOR M2-x LRPT 80k
        |
        v
普通 UI 编辑 satellite_number / fill_missing
        |
        v
PipelineUISelector::getParameters()
        |
        v
Pipeline::prepareParameters()
        |
        +--> soft.psk_demod
        |       固定 symbolrate=80e3
        +--> cadu.meteor_lrpt_decoder
        |       固定 m2x_mode=true
        |       固定 interleaved=true
        |       固定 diff_decode=true
        +--> products.meteor_msumr_lrpt
                UI satellite_number / fill_missing
                固定 m2x_mode=true
```

因此，SatDump-ui 中 Meteor-M2-x 的配置模型是：**先用 pipeline 选择算法链，再用普通参数面板设置运行策略；只有 advanced mode 才直接编辑模块算法参数。**

## 插件作者如何向 SatDump-ui 暴露参数

### 1. 关键原则：UI 参数写在 pipeline JSON，不写在 ImGui 代码里

如果插件希望像 Meteor-M2-x 一样显示下拉框、复选框或数字输入，最小实现不是在插件中手写 `ImGui::Combo()`，而是在插件对应的 pipeline JSON 中增加顶层 `parameters` 描述：

```json
{
  "name": "My Satellite LRPT",
  "parameters": {
    "satellite_number": {
      "type": "options",
      "value": "Auto",
      "name": "Satellite",
      "options": ["Auto", "MY-1", "MY-2"],
      "description": "Overrides the satellite ID from the downlink"
    },
    "rs_usecheck": {
      "type": "bool",
      "value": true,
      "name": "Use RS Check",
      "description": "Discard CADUs that fail Reed-Solomon validation"
    },
    "fill_missing": {
      "type": "bool",
      "value": false,
      "name": "Fill Missing Data",
      "description": "Generate a product with missing lines repaired"
    },
    "max_lines": {
      "type": "int",
      "value": 50,
      "name": "Maximum Filled Lines",
      "description": "Maximum number of consecutive lines to repair"
    },
    "threshold": {
      "type": "float",
      "value": 0.3,
      "name": "Decoder Threshold",
      "description": "Decoder confidence threshold"
    }
  },
  "work": {
    "baseband": {},
    "soft": {},
    "cadu": {},
    "products": {}
  }
}
```

SatDump-ui 会在选择该 pipeline 后读取这些字段。插件作者只需要保证 JSON schema 正确，普通 UI 就会自动出现对应控件：

| JSON `type` | SatDump-ui 控件 | 必需字段 |
| --- | --- | --- |
| `bool` | Checkbox | `value`、`name` |
| `options` | Combo 下拉框 | `value`、`name`、`options` |
| `int` | 整数输入框 | `value`、`name` |
| `float` | 浮点输入框 | `value`、`name` |
| `string` | 文本输入框 | `value`、`name` |
| `path` | 文件/目录选择器 | `value`、`name`、`is_directory` |
| `timestamp` | 时间选择器 | `value`、`name` |
| `notated_int` | 带单位数值输入 | `value`、`name`、可选 `units` |
| `labeled_options` | 带内部值和显示标签的下拉框 | `options`、`name` |

### 2. 一个参数必须有两个部分：声明和消费

暴露参数不是只在 JSON 里写一个 checkbox。完整闭环是：

```text
pipeline JSON parameters
        |
        v
SatDump-ui 生成控件并得到扁平 JSON
        |
        v
Pipeline::prepareParameters() 合并给每个模块
        |
        v
插件模块从 d_parameters 读取同名 key
        |
        v
参数真正改变解码或产品行为
```

例如插件声明 `fill_missing` 后，产品模块应在构造函数或处理函数中明确读取它：

```cpp
bool fill_missing = false;
if (d_parameters.contains("fill_missing"))
    fill_missing = d_parameters["fill_missing"].get<bool>();

if (fill_missing)
    create_filled_product();
```

更简洁的写法也可以使用默认值表达式：

```cpp
bool fill_missing = d_parameters.value("fill_missing", false);
int max_lines = d_parameters.value("max_lines", 50);
```

官方 Meteor 的 `satellite_number`、`rs_usecheck`、`fill_missing` 就是这套模式：JSON 负责 UI 元数据，模块负责读取 `d_parameters` 并执行行为。

### 3. 参数应该放在顶层还是模块内部

插件作者需要先决定参数是“用户选项”还是“算法固定项”：

```json
{
  "parameters": {
    "satellite_number": {
      "type": "options",
      "value": "Auto",
      "name": "Satellite",
      "options": ["Auto", "MY-1", "MY-2"]
    }
  },
  "work": {
    "cadu": {
      "my_decoder": {
        "m2_mode": true,
        "interleaved": true
      }
    }
  }
}
```

推荐规则是：

- 顶层 `parameters`：用户在普通 UI 中需要选择的卫星、模式、质量开关、输出策略。
- `work.<level>.<module>`：由该 pipeline 固定的调制方式、符号率、帧长、去交织模式和 FEC 组合。
- 如果一个顶层参数要覆盖模块默认值，使用相同 key，例如顶层 `rs_usecheck` 对应模块里的 `rs_usecheck`。
- 如果产品模块需要读取一个只在顶层声明的 key，也可以直接读取，因为 `prepareParameters()` 会把顶层参数合并进模块参数对象。

不要把带 `type/name/options` 的 UI schema 塞进模块运行参数中。模块通常需要的是最终值：`true`、`50`、`"MY-1"`，而不是包含 `type` 的对象。

### 4. `options` 下拉框的写法

普通字符串选项使用：

```json
"mode": {
  "type": "options",
  "value": "Auto",
  "name": "Decoder Mode",
  "options": ["Auto", "Legacy", "M2-x"],
  "description": "Select the framing variant"
}
```

UI 保存的是所选字符串：

```json
{"mode": "M2-x"}
```

不是数组索引 `2`。因此 C++ 中应该按字符串读取：

```cpp
std::string mode = d_parameters.value("mode", "Auto");
if (mode == "M2-x")
    enable_m2x_path();
```

如果显示文字和内部值必须不同，使用 `labeled_options`，其 `options` 是内部值到显示标签的映射：

```json
"mode": {
  "type": "labeled_options",
  "name": "Decoder Mode",
  "value": "m2x",
  "options": {
    "auto": "Automatic",
    "legacy": "Legacy LRPT",
    "m2x": "Meteor M2-x"
  }
}
```

该类型适合“机器值稳定、用户显示文字可翻译”的插件参数。普通 `options` 则适合 Meteor 的卫星名称这种显示值和内部值相同的场景。

### 5. `static getParameters()` 与 pipeline UI 的区别

官方插件中经常能看到模块的 `static std::vector<std::string> getParameters()`。它表示模块支持哪些运行参数名称，主要用于模块参数接口、校验或工具链；它不会自动把一个漂亮的 Combo 或 Checkbox 添加到 SatDump-ui 的普通 Pipeline Parameters 区域。

要让用户在 pipeline 选择界面看到参数，仍应在 pipeline JSON 的顶层 `parameters` 中提供完整 schema。模块的 `getParameters()` 和 `d_parameters` 读取代码应保持同步，但职责不同：

```text
pipeline JSON parameters -> 描述 UI 控件
module getParameters()    -> 声明/列举模块支持的 key
module d_parameters       -> 读取最终值并执行逻辑
```

如果插件只写了 `getParameters()`，却没有在 pipeline JSON 的 `parameters` 中声明 `type/name/value`，普通用户通常看不到输入控件；如果只写了 JSON，却没有在模块中读取 key，用户虽然能操作控件，但运行结果不会改变。

### 6. 自定义 UI 什么时候才需要写 C++

只要参数能表达为 SatDump 现有 `EditableParameter` 类型，就优先使用 pipeline JSON。只有以下情况才需要插件自己的 UI 代码：

- 需要绘制实时状态，例如 CCSDS BER、Viterbi 锁定状态、RS 错误计数。
- 一个控件修改多个模块或需要联动启用/禁用其他控件。
- 需要图表、星座图、进度条或专用校准窗口。
- 参数不是静态 pipeline 选项，而是模块运行期间动态变化。

这类 UI 通常放在模块的 `drawUI(bool window)`、`drawUI()` 或插件已有的处理窗口中；它属于运行状态展示/专用操作，不应替代普通 pipeline 参数 schema。Meteor 的 `Use RS Check` 和 `Fill Missing Data` 这种静态选项，使用 JSON 声明就足够；RS 错误率提示、同步状态和计数器则应由模块自定义 UI 绘制。

### 7. 编写一个官方风格插件参数的最小清单

```text
1. 在 pipelines/<plugin>.json 的目标 pipeline 顶层添加 parameters。
2. 为每个参数写 type、value、name；options 类型再写 options。
3. 用 description 解释鼠标悬停时应看到的含义和风险。
4. 在对应 module 的 C++ 中用 d_parameters.value()/contains() 读取。
5. 对缺省 key 提供安全默认值，避免旧 pipeline 或命令行运行崩溃。
6. 让顶层 key 与模块读取 key 同名，利用 prepareParameters() 传递。
7. 把固定协议算法放在 work，把用户决策放在 parameters。
8. 用 SatDump-ui 实际选择 pipeline，检查控件、默认值和模块行为。
```

这就是官方 Meteor-M2-x 参数的可复用插件模式：**JSON 声明控件，Pipeline 传递值，模块消费值，自定义 C++ UI 展示动态状态。**
