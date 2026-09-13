# SatDump 统一产品输出：dataset.json 与 product.cbor

本文依据 `D:\下载\SatDump-master` 源码整理 SatDump 的统一 Products API：解码模块如何把仪器结果保存为可再次加载的产品目录，`dataset.json` 和 `product.cbor` 分别承担什么职责，以及 MetOp AHRPT 的实际落盘过程。

> 范围说明：这是一套核心 Products API，不是所有插件的强制格式。GK-2A LRIT/HRIT 的 `LRITProductizer` 直接写 `<output>/IMAGES/...`，属于 xRIT 文件产品化的旁路，不应假定也会生成 `dataset.json` 和 `product.cbor`。

| 源码位置 | 职责 |
| --- | --- |
| `src-core/products/products.{h,cpp}` | 产品公共元数据、CBOR 存取、type 注册表 |
| `src-core/products/dataset.{h,cpp}` | dataset 根目录索引 |
| `src-core/products/image_products.cpp` | 图像元数据与外置像素文件 |
| `src-core/products/radiation_products.cpp` | 辐射/粒子计数序列 |
| `src-core/products/scatterometer_products.cpp` | 散射计二维浮点系数 |
| `src-interface/viewer/viewer.cpp` | Viewer 的 dataset 和 product 加载分派 |
| `plugins/noaa_metop_support/metop/module_metop_instruments.cpp` | 完整的 MetOp 实际输出例子 |

## 1. 总体模型

统一 Products API 的目录关系如下。根目录描述“一次接收或一次处理得到的集合”；每个子目录是一个独立仪器产品。

```text
<output-root>/
  dataset.json
  AVHRR/
    product.cbor
    AVHRR-1.png
    AVHRR-2.png
    ...
  ASCAT/
    product.cbor
    ASCAT-ALL.png                 # 额外生成的便利预览，不是 API 必需文件
  SEM/
    product.cbor
```

处理流程是：仪器 decoder 将已分流、重组、标定后的数据放入 `ImageProducts`、`RadiationProducts` 或 `ScatterometerProducts`；派生类保存本类型字段，再由 `Products::save()` 补写公共字段并把整个 `contents` JSON 编成 CBOR；模块把相对产品目录加入 `ProductDataSet::products_list`，最后写根目录的 `dataset.json`。

```text
CADU / packets
  -> instrument reader
  -> Products subclass (memory)
  -> <product-dir>/product.cbor + optional external image files
  -> <output-root>/dataset.json (product directory index)
  -> Viewer / products processor reload
```

这里的“统一”是对象协议和加载协议统一，不代表所有数据都放在同一个二进制文件中。图像像素通常外置，辐射与散射计数值则直接保存于 CBOR。

## 2. dataset.json：产品集合的根索引

`ProductDataSet::save(path)` 无条件写入 `path + "/dataset.json"`，结构固定为：

```json
{
  "satellite": "MetOp-B",
  "timestamp": 1710000000.0,
  "products": ["AVHRR", "MHS", "ASCAT", "IASI-IMG", "IASI", "AMSU", "GOME", "SEM"]
}
```

| 字段 | 类型 | 语义 |
| --- | --- | --- |
| `satellite` | string | 数据集来源卫星的描述性名称；已知时可为 `MetOp-B`，未知具体星时 `MetOp` 也可。 |
| `timestamp` | double | 该数据集的粗略 UTC Unix 时间戳，不是每个像素或每个包的时间轴。 |
| `products` | string array | 相对于 `dataset.json` 所在目录的产品路径列表，通常是目录名。它不是仪器 ID、产品 type，也不内嵌 CBOR。 |

`ProductDataSet::load()` 对这三个字段直接取值，缺失、类型不对或 JSON 损坏会抛出异常。因此插件作者应在全部成功保存的产品加入列表后再调用 `dataset.save()`，不要把未完成或不存在的目录写入 `products`。

### 2.1 Viewer 如何使用它

Viewer 通过扩展名把 `.json` 当 dataset、`.cbor` 当单产品。加载 dataset 时：

1. 读取 `satellite` 和 `timestamp`，生成界面分组名称 `"<satellite> <格式化时间>"`；若名称重复，追加 `#1`、`#2`。
2. 取 `dataset.json` 的父目录。
3. 对 `products` 中每个相对路径拼接 `<parent>/<product-path>`，调用 `loadProductsInViewer()`。
4. 单个产品失败只记录错误，其他列表项继续加载。

本地与 HTTP URL 都可加载。远程 dataset 时，Viewer 会对 products 条目做 URL 编码；产品加载器会把目录 URL 自动补成 `/product.cbor`。

`src-core/products/processor/processor.cpp` 的批处理逻辑同样读取 dataset，并逐项调用 `process_product()`。因此 `dataset.json` 同时是 Viewer 批量打开和离线 Products Processor 的入口文件。

## 3. product.cbor：单产品的可扩展元数据容器

`product.cbor` 不是自定义的手工二进制布局，而是 `nlohmann::json::to_cbor(contents)` 的结果。读取使用对应的 `nlohmann::json::from_cbor()`。其逻辑对象等价于 JSON，适合通过 CBOR 工具解码检查；文件扩展名只是约定。

基类 `Products::save()` 写入以下字段：

| 字段 | 类型 | 必需性 | 说明 |
| --- | --- | --- | --- |
| `instrument` | string | 必需 | 产品仪器 ID，例如 `avhrr_3`、`mhs`、`ascat`、`sem`。它用于查 Viewer 仪器配置，也可能决定预设合成方案。 |
| `type` | string | 必需 | 产品数据模型，用于选择 loader 与 processor。核心注册 `image`、`radiation`、`scatterometer`。 |
| `tle` | TLE object | 可选 | 调用 `set_tle()` 且值存在时写入。地理投影、轨迹计算和辐射地图需要它。 |
| `product_timestamp` | `time_t` | 可选 | 调用 `set_product_timestamp()` 时存在，供 Viewer 标签显示单产品时间。 |
| `product_source` | string | 可选 | 调用 `set_product_source()` 时存在，供 Viewer 标签显示来源前缀。 |

源码没有在此基础协议中写入 schema version 或格式版本字段。因此兼容性取决于 `type` 对应 loader 所期望的字段；第三方产品应显式保留公共字段，并避免假定未知字段会被核心自动忽略。

### 3.1 type 注册与插件扩展

启动时 `registerProducts()` 注册核心类型：

```text
image          -> ImageProducts + process_image_products
radiation      -> RadiationProducts + process_radiation_products
scatterometer  -> ScatterometerProducts + process_scatterometer_products
```

`loadProducts(path)` 先以基类读取 `type`，再在 `products_loaders` 中寻找相应 loader。找不到时仍返回基类 `Products`，但 Viewer 没有已知 handler，Products Processor 也会报告无 handler。插件可以监听 `RegisterProductsEvent`，向这个注册表追加自己的 type、load 函数和批处理函数，从而实现真正的新产品模型。

Viewer 的 handler 优先级为：仪器配置中的 `handler` 覆盖默认值；否则按 `type` 选择 `image_handler`、`radiation_handler` 或 `scatterometer_handler`。所以 `instrument` 影响具体仪器 UI，`type` 决定基础数据解释，两者不可混用。

## 4. ImageProducts：CBOR 管元数据，像素通常外置

保存 `ImageProducts` 时，`type` 被置为 `image`。它写出的顶层字段包括：

| 字段 | 语义 |
| --- | --- |
| `has_timestamps` | 是否有时间轴。 |
| `timestamps_type` | 仅有时间轴时存在：`0=LINE`、`1=MULTIPLE_LINES`、`2=IFOV`、`3=SINGLE_IMAGE`。它说明一个 timestamp 对应一行、多行 IFOV 块、一个 IFOV 或整图，不能从数组长度臆断。 |
| `timestamps` | 可选的产品级 `double[]` Unix 时间。每通道没有专用时间轴时由 `get_timestamps()` 回退使用。 |
| `bit_depth` | 原始图像样本位深，默认 16。显示文件可受图像格式影响，不能只凭 PNG/JPEG 推断原始动态范围。 |
| `needs_correlation` | 多通道合成前是否要按共同 timestamp 对齐。 |
| `projection_cfg` | 可选投影/几何校正配置，来自仪器插件或资源 JSON。 |
| `calibration` | 可选标定定义和校准器参数。常见子项包括 `type`、`wavenumbers`、`default_range`，具体校准器还会加入自己的字段。 |
| `save_as_matrix` | 可选。多个逻辑通道被平铺到一个外置矩阵图片。 |
| `img_matrix_size` | 仅矩阵模式：方形网格边长 `ceil(sqrt(channel_count))`。 |
| `images` | 通道描述数组，见下表。 |

每个 `images[i]` 的字段：

| 字段 | 必需性 | 含义 |
| --- | --- | --- |
| `file` | 必需 | 相对 `product.cbor` 的图片路径。正常模式每个通道一个文件；矩阵模式所有逻辑通道通常指向同一文件。 |
| `name` | 必需 | 业务通道名称，如 `1`、`3a`，不是数组下标。合成公式和 Viewer 配置常以此识别通道。 |
| `timestamps` | 可选 | 此通道专属时间轴，优先于顶层 `timestamps`。 |
| `ifov_y`、`ifov_x` | 总是写入 | 通道的 IFOV 尺寸；未设置时为 `-1`。 |
| `offset_x` | 可选 | 通道水平方向相对偏移，用于不同分辨率/视场的合成与投影元数据。 |
| `abs_index` | 可选 | 标定索引映射。`-2` 明确表示此通道不允许标定；其他非 `-1` 值表示复用该绝对标定通道。 |

### 4.1 普通外置图片模式

`save_as_matrix == false` 时，`ImageProducts::save()` 依当前全局 `satdump_general.product_format.value` 给未带受支持扩展名的 `filename` 添加格式扩展名，并保存：

```text
<product-dir>/<images[0].file>
<product-dir>/<images[1].file>
...
<product-dir>/product.cbor
```

支持识别的既有扩展包括 PNG、JPEG/JPG、J2K、TIFF/TIF、QOI、PBM。像素不写入 CBOR，CBOR 保存文件名、通道名、时间、几何和标定关系。产品目录脱离这些图片文件后仍可能被读成对象，但图像为空，不能正常显示或再投影。

### 4.2 save_as_matrix 的实际含义

矩阵模式用于大量等尺寸通道，例如 MetOp IASI 的 8461 通道、GOME 的多通道。保存时：

1. 计算 `size = ceil(sqrt(images.size()))`。
2. 用 `size x size` 网格把逻辑图像拼成一张大图。
3. 仅保存 `images[0].filename` 指向的那一个外置图片。
4. 所有 `images[]` 条目仍保存在 CBOR，逻辑通道的 `file` 通常均是同一基名。

加载时只读 `images[0].file`，根据 `img_matrix_size` 切成同尺寸格子，按 `c % size`、`c / size` 恢复各逻辑通道。它仍是外置像素方案，并非把 8461 幅图压入 `product.cbor`。

### 4.3 标定、时间与投影的边界

`ImageProducts` 本身不把“标定后的图”另存入 CBOR。它保留原始 counts 图像和 `calibration` 元数据；Viewer/Processor 需要时构造 calibrator，再计算辐亮度、反射率或亮温。`calibration.type` 的核心枚举为 `0=REFLECTANCE`、`1=RADIANCE`，但具体公式由校准器 ID 和插件实现决定。

图像产品是否可进行地理操作并非只看有无 TLE。通用处理会分别需要 TLE、时间轴和足够的 `projection_cfg`。几何曲率校正额外要求 `corr_swath`、`corr_resol`、`corr_altit`；图像合成的时间相关性由 `needs_correlation` 和 `timestamps_type` 共同决定。

`d_no_not_save_images` 与 `d_no_not_load_images` 是运行期内存/IO 开关，字段名按源码原样保留。前者使 save 跳过外置图像写入，后者使 load 跳过本地图片读取；它们不是会写入 CBOR 的持久配置。正常生产产品不要依赖它们。

## 5. RadiationProducts：计数序列内嵌在 CBOR

`RadiationProducts::save()` 设置 `type="radiation"`，并直接写入：

```json
{
  "counts": [[12, 15, 13], [4, 7, 8]],
  "timestamps": [1710000000.0, 1710000001.0, 1710000002.0],
  "energy": [0.1, 0.2],
  "name": ["P1", "P2"]
}
```

| 字段 | 语义 |
| --- | --- |
| `counts` | 必需，`vector<vector<int>>`。第一个维度是通道，第二个维度是样本。所有计数数据实际内嵌进 CBOR。 |
| `timestamps` | 可选。可以是所有通道共用的 `double[]`，也可以是按通道索引的 `double[][]`。读取先尝试 `timestamps[channel]`，失败再回退整条数组。 |
| `energy` | 可选，每通道 double。未设置时读取返回 0。 |
| `name` | 可选，每通道名称。未设置时 UI 使用 `Channel <index>`。 |

核心地图生成器只有在某通道 timestamps 数量等于 counts 数量时才会用 TLE 逐样本计算卫星位置并绘图。故有 TLE 但没有一一对应的时间轴，仍不能得到可信的地理点图。

MetOp SEM 是实例如下：产品 `instrument="sem"`，保存 40 个计数通道和所有样本共用 timestamps。它没有外置像素文件；Viewer 可显示每通道曲线，或根据时间与 TLE 生成地图。

## 6. ScatterometerProducts：二维浮点阵列也内嵌

`ScatterometerProducts::save()` 设置 `type="scatterometer"`，而数据由 setter 在 `contents` 中即时写入。核心字段为：

| 字段 | 语义 |
| --- | --- |
| `scat_type` | 散射计子类型。核心常量为 `ascat`、`fanbeam`。Viewer 以它选择专用几何逻辑。 |
| `data` | 必需的逻辑数据：按 channel 索引的二维 `float` 数组，每个通道是一张系数栅格。 |
| `timestamps` | 每通道 `double[]` 时间轴。 |
| `projection_cfg` | 每通道投影配置。 |
| `tle` | 可选公共轨道根数，ASCAT 投影时使用。 |

源文件中旧的成员 `scat_data` 及其 save 语句已被注释；不要据此误判 `data` 没有保存。实际 `set_channel(channel, data)` 已将数组写入 `contents["data"][channel]`，随后基类把它编码进 `product.cbor`。

ASCAT Viewer 的“Raw Image”只是将 float 系数按用户给定 min/max 拉伸成 16-bit 灰度图。“Projected”则是专用流程：把 6 个 POV 通道配成 Back、Down、Front 三对，取各自 `projection_cfg`、timestamps、TLE 计算 GCP 并投影拼接。因此只有 data 而没有对应的投影元数据和 TLE，不足以复现完整 ASCAT 地理显示。

## 7. MetOp AHRPT 的完整实际输出

`module_metop_instruments.cpp` 是官方插件中最清晰的统一输出样板。它先从 AOS/VCDU/APID 分流出的仪器 readers 收集数据，选择由 Admin Message 或 general registry 得到的 TLE，然后按下列目录保存：

| 子目录 | Products 类型 | `instrument` | 主要数据 |
| --- | --- | --- | --- |
| `AVHRR` | image | `avhrr_3` | 6 通道、10 bit、逐行时间、投影与标定。 |
| `MHS` | image | `mhs` | 5 通道、16 bit、逐行时间、投影；有星别系数时标定。 |
| `ASCAT` | scatterometer | `ascat` | 6 个二维浮点通道、各自时间与投影、ASCAT type。 |
| `IASI-IMG` | image | `iasi_img` | 成像 IR 通道、IFOV 时间与 IASI 成像标定。 |
| `IASI` | image | `iasi` | 8461 通道，矩阵模式外置存储。 |
| `AMSU` | image | `amsu_a` | 15 通道、共同逐行时间、投影与可选标定。 |
| `GOME` | image | `gome` | 多通道矩阵模式外置存储。 |
| `SEM` | radiation | `sem` | 40 通道计数与共同时间轴。 |

简化的调用顺序如下：

```cpp
ProductDataSet dataset;
dataset.satellite_name = sat_name;
dataset.timestamp = median(avhrr_reader.timestamps);

ImageProducts avhrr;
avhrr.instrument_name = "avhrr_3";
avhrr.set_tle(satellite_tle);
avhrr.set_timestamps(avhrr_reader.timestamps);
avhrr.set_proj_cfg(...);
avhrr.set_calibration(...);
avhrr.images.push_back(...);
avhrr.save(output_root + "/AVHRR");
dataset.products_list.push_back("AVHRR");

// 对其他仪器重复对应的 Products 构造与保存。
dataset.save(output_root);
```

这也解释了 `dataset.timestamp` 为什么是“粗略”时间：MetOp 用 AVHRR 行时间的中位数代表整个一次接收，而每种仪器、每一行/IFOV 的精确时间仍留在各自 `product.cbor`。

## 8. 产品处理器与可复现产品

Products Processor 不重新解调 RF 或 CADU。它重新加载已有 product/dataset，并依据已注册 type 执行后处理：

| type | 核心 processor 做什么 |
| --- | --- |
| `image` | 读取 Viewer 仪器配置，生成 RGB 合成、可选曲率校正、地图叠加与重投影；生成物一般写回原产品目录。 |
| `radiation` | 依据仪器 `radiation_maps` 配置生成计数地图。 |
| `scatterometer` | 按配置生成灰度图及 ASCAT 专用投影灰度图。 |

它意味着 `product.cbor` 应保存再处理所需的真实元数据，而不能只保存给人看的预览 PNG。对图像产品，至少要有通道名、外置原始图像、正确位深、时间、投影、TLE 和标定配置中的适用项；对辐射与散射计产品，CBOR 内的数据数组、时间与几何关系必须一致。

## 9. 插件作者清单与常见误区

1. 为每个仪器创建独立产品目录，先确保目录存在，再调用 `save(directory)`。
2. 设置稳定的 `instrument_name`。它应匹配 Viewer 配置中已有 ID；新仪器需要补 Viewer 配置，否则会记录 `Unknown instrument`，但默认 type handler 仍可能工作。
3. 选择准确的 Products 子类并让其 `save()` 设定 type。不要手写 `type="image"` 却塞入散射计数组。
4. 有可靠轨道信息时调用 `set_tle()`；只有名称和数据不足以进行时空投影。
5. 对图像设置正确的 `timestamps_type`、bit depth、`projection_cfg` 和通道名；对多通道异步扫描，按需要设置每通道 timestamps 与 `needs_correlation`。
6. 只在成功保存后 `products_list.push_back(relative_directory)`；最后一次性调用 `dataset.save(root)`。
7. 不要将 `dataset.json.products` 写成绝对路径。核心消费者以 dataset 父目录拼接它。
8. 不要把 `product.cbor` 当单纯缩略图索引。辐射和散射计大型数组本来就在其中，移动/裁剪该文件会损失主要数据。
9. `save_as_matrix` 的通道图必须兼容规则网格裁切；它节省文件数，但加载时依赖共享图片、`img_matrix_size` 和逻辑顺序不变。
10. 不要笼统称“SatDump 输出一定有 dataset.json”。检查对应插件：xRIT/LRIT 类产品化等路径可能直接写图像和协议产物，不使用该 API。

## 10. 结论

SatDump 的可移植产品单位是“产品目录”，不是单独的图片，也不是单独的 `dataset.json`。`dataset.json` 负责集合和相对路径，`product.cbor` 负责类型化元数据与非图像数据，外置图片承担通常体积最大的像素数据。Viewer 与 Products Processor 均沿同一条 `dataset -> relative product path -> CBOR type -> registered loader/handler` 链工作；遵守这条链，官方插件和第三方插件生成的产品才可被统一浏览、合成、投影和再处理。
