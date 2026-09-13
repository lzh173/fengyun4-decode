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
