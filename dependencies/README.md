# 开发依赖

CMake 自动从 `common/` 读取跨平台头文件，并按目标架构从 `x86/` 或 `aarch64/` 读取预编译库，无需手工配置路径。组件版本与来源记录见 [manifest.json](manifest.json) 及各依赖自带说明。

下表的 `<arch>` 表示 `x86` 或 `aarch64`。

| 依赖目录 | 用途 | 许可文件 |
| :--- | :--- | :--- |
| `common/eigen/` | 矩阵计算与并联关节解算（跨平台纯头文件） | [Eigen 许可](common/eigen/licenses/) |
| `common/tinyxml2/` | TinyXML2 9.0.0，随 SDK 编译，用于解析 URDF | [LICENSE.txt](common/tinyxml2/LICENSE.txt) |
| `common/toml/` | TOML 配置文件解析（跨平台纯头文件） | [LICENSE](common/toml/licenses/LICENSE) |
| `<arch>/vexis/` | Vexis 0.11.0 精简通信库，包含 `Core`、`Comms`、`Messages`、`SHM`、`DDS` 和 `Utils` | [Vexis 许可](x86/vexis/share/vexis/licenses/) |
| `<arch>/open_bridge_comms/` | OpenBridge 0.11.0 通信接口与消息定义 | OpenBridge 配套组件 |
| `<arch>/onnxruntime/` | ONNX 模型推理（仅链接 `open_bridge::sdk_onnx` 时使用） | [LICENSE](x86/onnxruntime/LICENSE)、[第三方声明](x86/onnxruntime/ThirdPartyNotices.txt) |

## 兼容性与说明

- `aarch64/` 下的 `vexis/` 与 `open_bridge_comms/` 兼容 Ubuntu 22.04 及以上系统的标准 `aarch64-linux-gnu-g++` 交叉编译器。
- 保留依赖目录结构及其内部的相对符号链接，不要单独拷贝零散 `.so` 文件。
- 在开发工作区中多份工程共用同一份依赖目录时，可通过 `-DOPEN_BRIDGE_DEPENDENCIES_DIR=/path/to/dependencies` 指定包含 `common/`、`x86/` 与 `aarch64/` 的目录。
- 分发时请保留原有许可、版权和第三方声明，并按相应条款提供所需源码和修改说明。Eigen 的 MPL 头文件随包提供。FastDDS-Gen 内嵌依赖及源码要求见 [Vexis 第三方说明](x86/vexis/share/vexis/licenses/README.md)。
