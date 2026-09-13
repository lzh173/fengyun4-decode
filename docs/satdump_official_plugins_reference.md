# SatDump 官方插件架构与目录整理

本文基于 `D:\下载\SatDump-master` 的 `plugins` 和 `src-core` 源码整理。这里的“官方插件”是指该源码树内由 SatDump 构建系统编译的动态插件，不等同于某个单独的卫星解码器。

## 1. 结论：官方插件的组织思路

SatDump 将稳定、通用的 DSP、CCSDS/FEC、pipeline 调度和产品框架放在 `src-core`；把卫星任务、标准扩展、硬件驱动、产品后处理和可选性能实现放在 `plugins`。这使得一个发行包可以按平台、依赖和实际用途选择插件，而不改变核心 ABI。

官方源码目前有 75 个 `main.cpp` 插件入口，但这不等于 75 个独立卫星解码器：其中包含 23 个 SDR 源插件、3 个 SIMD 加速插件、3 个音频输出插件、GUI/脚本扩展，以及若干只负责注册产品处理器或合成器的功能插件。`plugins/CMakeLists.txt` 以 `PLUGINS_ALL` 和多个 `PLUGIN_*` 开关决定实际编译集。

官方实现可概括为五类：

| 类别 | 接入点 | 代表目录 | 目的 |
| --- | --- | --- | --- |
| 任务/协议解码 | `RegisterModulesEvent` | `fengyun4_support`、`goes_support`、`meteor_support` | 将帧、文件或软判决输入变为卫星数据、仪器数据和产品 |
| 射频标准与通用解码 | `RegisterModulesEvent` | `dvb_support`、`analog_support`、`orbcomm_support`、`inmarsat_support` | 复用多个任务需要的调制、链路和协议能力 |
| SDR 采样源/输出端 | `RegisterDSPSampleSourcesEvent`、`RegisterDSPSampleSinksEvent` | `sdr_sources/*` | 将具体硬件或网络 IQ 流接入录制器 |
| 产品扩展 | 标定器、C++ 合成器、产品模块事件 | `official_products_support`、`standard_cpp_compos_support`、`goes_support` | 将已解码数据解释为有物理意义的产品 |
| 应用与性能扩展 | 专用事件或启动钩子 | `simd_extensions/*`、`audio_sinks/*`、`scripting_support`、`bitview_app` | 扩展 LDPC 实现、音频、脚本、UI 工具或站点控制 |

## 2. 动态加载生命周期

核心接口位于 `src-core/core/plugin.h` 与 `plugin.cpp`。

1. `loadPlugins()` 先查找当前工作目录的 `./plugins`；若没有成功加载任何插件，再查找安装路径 `${LIBPATH}/plugins`。
2. 它递归扫描目录，Windows 只加载 `.dll`，Linux 只加载 `.so`，macOS 只加载 `.dylib`。目录层级本身不影响装载，因此可按功能再分子目录。
3. 每个库必须导出 C 符号 `loader`。`PLUGIN_LOADER(MyPlugin)` 宏生成该导出函数，并返回 `new MyPlugin()`。
4. 加载器调用 `getID()` 取得运行时插件 ID，调用 `init()`，然后以 ID 保存在 `satdump::loaded_plugins`。
5. 后续核心调用 `registerModules()`：先注册 15 个内置模块，再触发 `RegisterModulesEvent`。已装载插件在此前 `init()` 中注册的处理函数此时才把自己的模块工厂加入 `modules_registry`。

这带来一个重要约束：`init()` 不应假定模块注册表已完成。官方卫星插件的 `init()` 通常只订阅事件；具体的 `REGISTER_MODULE_EXTERNAL` 位于 `RegisterModulesEvent` 回调内。

## 3. 最小插件骨架

官方 `plugins/sample` 是最小可加载样例：实现 `satdump::Plugin` 的 `getID()` 和 `init()`，末尾调用 `PLUGIN_LOADER`。一个可向 pipeline 提供模块的最小骨架如下：

```cpp
#include "core/plugin.h"
#include "core/module.h"
#include "my_module.h"

class MySupport : public satdump::Plugin
{
public:
    std::string getID() { return "my_support"; }

    void init()
    {
        satdump::eventBus->register_handler<RegisterModulesEvent>(registerModules);
    }

    static void registerModules(const RegisterModulesEvent &evt)
    {
        REGISTER_MODULE_EXTERNAL(evt.modules_registry, my::MyModule);
    }
};

PLUGIN_LOADER(MySupport)
```

`REGISTER_MODULE_EXTERNAL` 实质为：

```cpp
evt.modules_registry.emplace(MyModule::getID(), MyModule::getInstance);
```

因此 `MyModule` 必须提供静态 `getID()`、静态 `getInstance(input, output_hint, parameters)`，并实现 `ProcessingModule` 约定。模块 ID 是 pipeline JSON 的 `module` 字段所用的字符串；插件 ID 仅用于加载后的身份管理，两者不必相同。

## 4. 官方插件目录分类

### 4.1 卫星任务与仪器产品插件

这类目录大多采用相同的分层：根目录 `main.cpp` 只做注册，子目录按卫星/链路/仪器划分，`module_*decoder` 负责传输或记录格式，`module_*instruments` 与 `instruments/*_reader` 负责把数据包拆成通道、图像和元数据。

| 插件目录 | 主要官方模块或职责 |
| --- | --- |
| `fengyun2_support` | FY-2 S-VISSR 解码与图像恢复 |
| `fengyun3_support` | FY-3 AHRPT、MPT 和仪器产品解码 |
| `fengyun4_support` | FY-4 LRIT 数据解码器 `fy4_lrit_data_decoder` |
| `goes_support` | GVAR、GOES LRIT、GRB CADU/数据、MDL、SD 及 GOES-R 仪器；还提供 DCS 配置和 ABI 假彩色合成器 |
| `gk2a_support`、`himawari_support`、`elektro_arktika_support` | 各自的 xRIT/LRIT 或静止气象卫星数据解码 |
| `meteosat_support` | MSG 原始仪器数据和 SEVIRI 读取 |
| `noaa_metop_support` | MetOp AHRPT/Dump/仪器，以及 NOAA HRPT、GAC、DSB/仪器 |
| `meteor_support` | Meteor HRPT、LRPT、X-band、MSU-MR、仪器和 QPSK KMSS 链路 |
| `eos_support`、`jpss_support`、`landsat_support` | EOS、JPSS、Landsat/LDCM 的记录或仪器产品读取 |
| `aim_support`、`aws_support`、`wsf_support`、`gcom_support` | AIM、AWS/Sterna、WSF-M、GCOM-1 仪器数据 |
| `cluster_support`、`dscovr_support`、`earthcare_support`、`hinode_support`、`jason3_support`、`mats_support`、`proba_support`、`stereo_support` | 对应任务的仪器数据解码 |
| `oceansat_support` | Oceansat-2 数据库记录与 OCM 数据 |
| `others_support` | SARAL/ANGELS Argos、CryoSat SIRAL、Coriolis WindSat、CloudSat CPR、SciSat-1、ORB 等较小任务的集合 |
| `tubsat_support`、`umka_support`、`bluewalker3_support`、`spacex_support` | 专用小卫星、BlueWalker-3、SpaceX/Falcon 数据格式 |

官方的关键取舍是：一个卫星族只需要一个动态库，但可以注册多个链路级和产品级模块。`goes_support` 注册 9 个模块，`meteor_support` 注册 7 个模块，`noaa_metop_support` 注册 7 个模块；与之相对，FY-4 仅注册一个 LRIT 数据模块。是否拆成多个 module，应按输入格式边界和可独立编排的 pipeline 步骤决定，而非按代码文件数决定。

### 4.2 传输标准、调制和协议插件

这些插件位于卫星支持与通用通信之间，常成为多份 pipeline 的中间步骤。

| 插件目录 | 注册模块 | 官方职责 |
| --- | --- | --- |
| `dvb_support` | `dvbs_demod`、`dvbs2_demod`、`s2_ts_to_tcp` | DVB-S/DVB-S2 同步、纠错，以及 TS 中 TCP 流提取 |
| `analog_support` | `noaa_apt_demod`、`noaa_apt_decoder`、`generic_analog_demod` | NOAA APT 模拟信号与通用 AM/NFM/SSB 解调 |
| `cubesat_support` | Lucky-7 解调/解码、AX.25、Spino、GEOSCAN | 典型立方星低速数字链路 |
| `orbcomm_support` | STX 解调、自动解调、位置绘制 | Orbcomm 星座的专用链路和可视化 |
| `inmarsat_support` | STD-C 解码/解析、Aero 解码/解析 | 先恢复链路单元，再解析上层业务消息 |
| `geonetcast_support` | `geonetcast_decoder` | GeoNetCast 文件/图像流 |

这类插件说明官方会把“同一协议的链路恢复”和“业务消息解释”拆为两个模块。例如 Inmarsat 的 Decoder/Parser 对使 pipeline 可以保留中间结果、单独重跑解析，或把同一恢复器接到不同输出处理器。

### 4.3 SDR、网络与音频插件

`plugins/sdr_sources` 的官方模式不是 `ProcessingModule`，而是向 `dsp_sources_registry` 注册工厂、枚举函数和设备 ID。常见设备插件包括 Aaronia、Airspy/AirspyHF、BladeRF、FobosSDR、HackRF、Harogic、HydraSDR、LimeSDR、MiriSDR、PlutoSDR、RFNM、RTL-SDR、SDDC、SDRplay、USRP 和 SoapySDR。

网络型采样源包括 `net_source_support`、`rtltcp_support`、`spyserver_support`、`sdrpp_server_support` 和 `remote_sdr_support`；`rtaudio_sdr_support` 将音频设备作为采样输入。HackRF 是双向示例：它同时订阅 `RegisterDSPSampleSourcesEvent` 和 `RegisterDSPSampleSinksEvent`，并在 `init()`/`atexit()` 处理驱动库初始化与释放。

`audio_sinks` 下的 RtAudio、PortAudio、AAudio 插件则订阅音频输出注册事件，目的是把解码后音频送到平台音频设备。它们不属于卫星解码链，构建选项也应与 RF/产品功能分开。

### 4.4 产品标定、合成器和应用扩展

`official_products_support` 既注册 `off2pro` 文件转换模块，也订阅 `ImageProducts::RequestCalibratorEvent`，按校准器 ID 注入 MetOp MHS/AMSU/AVHRR、MSG SEVIRI、MTG FCI、GOES ABI 的标定实现。其设计要点是：解码模块只产出通道 DN 与元数据；物理量标定由产品框架按产品配置延迟请求。

`standard_cpp_compos_support` 不注册模块，而是订阅 `RequestCppCompositeEvent`，当配置里的 C++ composite ID 为 `underlay_with_clouds` 时提供合成函数。`goes_support` 也使用此模式提供 `goes_abi_false_color` 和 `goes_abi_false_color_ir_merge`。

`scripting_support` 与若干硬件插件使用 `RegisterPluginConfigHandlersEvent` 把配置页面的绘制和保存回调加入 `plugin_config_handlers`。GOES 的 HRIT DCS 设置、USRP/Aaronia/SDRplay/Remote SDR 的设备配置都采用这个模型。`gvar_extended` 则订阅 `SatDumpStartedEvent` 和 GOES 私有事件，在已有解码结果上生成预览等后处理。

### 4.5 SIMD、界面和专用站点插件

`simd_extensions/simd_sse41`、`simd_neon`、`simd_avx2` 通过 LDPC 解码器事件提供不同 CPU 指令集实现。AVX2 插件在 `init()` 先检测 CPU 特性，未支持时只记录错误并不注册加速器。这是可选优化的推荐模式：运行时能力检查应在注册实现之前。

`bitview_app` 是实验性的位查看工具，`bochum_support` 是特定站点的 UDP 控制与录制器 UI 扩展。它们证明插件可订阅应用层事件，但这类强耦合功能不应混入通用卫星协议插件。

## 5. 事件选择表

| 目标 | 使用事件 | 官方示例 |
| --- | --- | --- |
| 让 pipeline 识别新 `module` ID | `RegisterModulesEvent` | FY-4、Meteor、DVB |
| 新增 SDR 输入设备 | `dsp::RegisterDSPSampleSourcesEvent` | RTL-SDR、SoapySDR |
| 新增 SDR 输出设备 | `dsp::RegisterDSPSampleSinksEvent` | HackRF |
| 新增音频输出 | `audio::RegisterAudioSinkEvent` | PortAudio、AAudio、RtAudio |
| 新增图像物理标定 | `ImageProducts::RequestCalibratorEvent` | official_products、GOES |
| 新增 C++ 图像合成 | `RequestCppCompositeEvent` | standard_cpp_compos、GOES |
| 新增设置页 | `config::RegisterPluginConfigHandlersEvent` | GOES、USRP、Scripting |
| 在核心启动完成后工作 | `SatDumpStartedEvent` | gvar_extended |
| 替换/加速 LDPC 实现 | LDPC 解码器查询事件 | simd_avx2、simd_sse41、simd_neon |

选择事件时应先判断功能的所有权：能处理 pipeline 输入输出的才做 `ProcessingModule`；硬件发现属于 DSP source/sink；产品显示和物理意义属于产品事件；设置 UI 属于配置事件。不要为了“让插件存在”而创建空 module。

## 6. 与 pipeline JSON 的关系

插件本身不向 loader 自动添加 pipeline JSON。pipeline 文件中的步骤只按 `module` ID 查询全局 `modules_registry`，因此满足以下顺序：

1. 对应动态库必须已编译、安装并被扫描到。
2. 插件 `init()` 必须成功执行并订阅模块注册事件。
3. `registerModules()` 触发后，插件将模块工厂写入注册表。
4. pipeline JSON 的步骤 `module` 必须严格匹配该模块的静态 `getID()` 返回值。

以 FY-4 为例，`plugins/fengyun4_support/main.cpp` 的插件运行时 ID 是源码中的 `fenyun4_support`，但它注册的是 `fy4::lrit::FY4LRITDataDecoderModule::getID()`。pipeline 必须使用后者的模块 ID，不能使用插件 ID 或目录名。该文件中的 `fenyun` 拼写与目录 `fengyun4_support` 不一致，因此自动化脚本应从模块注册表/实际日志验证，不应猜测 ID。

## 7. 官方 CMake 构建模式

典型插件 CMake 文件很小：收集本插件源文件，生成共享库，链接 `satdump_core`，最后安装到 `${CMAKE_INSTALL_LIBDIR}/satdump/plugins`。FY-4 的写法如下：

```cmake
file(GLOB_RECURSE fengyun4_support_CPPS *.cpp openjp2/*.c)
add_library(fengyun4_support SHARED ${fengyun4_support_CPPS})
target_link_libraries(fengyun4_support PUBLIC satdump_core)
target_include_directories(fengyun4_support PUBLIC src .)
install(TARGETS fengyun4_support DESTINATION ${CMAKE_INSTALL_LIBDIR}/satdump/plugins)
```

根 `plugins/CMakeLists.txt` 决定是否 `add_subdirectory(...)`。卫星任务插件通常受 `PLUGINS_ALL` 或单独 `PLUGIN_FY4`、`PLUGIN_GOES` 等控制；SIMD、常见 SDR 和部分音频插件有自己的默认开关。开发新插件时，应把“是否可构建”和“运行时是否可加载”视为两个独立问题：前者由 CMake 选项与依赖决定，后者由插件安装路径、动态依赖和 `loader` 导出决定。

## 8. 官方代码给出的开发准则

1. **根入口要薄。** `main.cpp` 应集中处理插件 ID、事件订阅和模块注册；协议细节放到卫星/链路/仪器子目录。
2. **按数据边界拆模块。** 软符号、CADU、传输流、记录文件、仪器包和最终产品是自然边界。需要复用、检查或重跑的边界应保留为独立模块。
3. **将任务私有算法留在插件内。** 通用 PSK、CCSDS、FEC 和 pipeline 调度属于 core；只有特定卫星或标准才放入插件。
4. **延迟提供产品能力。** 标定器和 composite 用请求事件注入，避免让底层解码器依赖 UI 或特定成图策略。
5. **可选依赖必须可选。** SDR 驱动、脚本运行时、特定 CPU 指令集都应被单独的 CMake 选项隔离；运行时还应验证设备/CPU 能力。
6. **ID 是兼容性接口。** 插件 ID、模块 ID、标定器 ID、composite ID 和设备 ID 都会出现在配置、pipeline 或资源中。重命名需要兼容迁移，不是普通的内部重构。
7. **不要依赖扫描顺序。** 动态库会递归扫描，但业务正确性不能建立在某个目录或 DLL 的加载先后上；模块应通过事件和明确 ID 解耦。

## 9. 编写新官方风格任务插件的建议流程

1. 先确认核心已有能力：若只是拼接通用解调、CCSDS 和产品步骤，优先编写 pipeline/resource，而不是新插件。
2. 找到第一个任务专有的数据边界，例如 LRIT 文件、卫星记录包或仪器扫描线，为它实现一个 `ProcessingModule`。
3. 把协议解析、仪器 reader、图像重组和校准分别放在可测试的子目录/类中；`ProcessingModule` 只负责编排输入、输出和状态。
4. 在根 `main.cpp` 中注册模块。只有确有需求时再添加配置、标定、composite、设备或应用事件。
5. 在 `plugins/CMakeLists.txt` 新增明确的 `PLUGIN_*` 选项，并让第三方依赖局限在该子目录。
6. 安装共享库后，以 SatDump 启动日志核对插件 ID 和已注册模块；再用包含精确模块 ID 的 pipeline JSON 做文件模式和实时模式验证。

## 10. 源码定位

- 插件 ABI、加载扫描：`src-core/core/plugin.h`、`src-core/core/plugin.cpp`
- 模块接口和插件模块注册时机：`src-core/core/module.h`、`src-core/core/module.cpp`
- 配置页扩展接口：`src-core/core/config.h`
- DSP source/sink 注册：`src-core/common/dsp_source_sink/dsp_sample_source.h`、`dsp_sample_sink.h`
- 图像标定和 C++ composite 请求：`src-core/products/image_products.h`
- 官方构建选项：`plugins/CMakeLists.txt`
- 最小插件模板：`plugins/sample`
- 卫星任务多模块范例：`plugins/goes_support/main.cpp`、`plugins/meteor_support/main.cpp`
- FY-4 实际注册范例：`plugins/fengyun4_support/main.cpp`

本文只按当前 `SatDump-master` 工作树归纳。插件是否会进入某个发行版，仍取决于该构建的 CMake 开关、平台、可用依赖和安装目录。
