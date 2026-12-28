# Vexis 第三方依赖与许可证

Vexis 按安装组件提供依赖。安装包的许可文件和来源清单位于 `share/vexis/licenses/`，源码仓库中的对应材料位于 `dependencies/licenses/`。

Fast DDS 的构建配置和生成器补丁维护在独立的 `fast-dds-vexis-3.6.3` 仓库。Vexis 只保留 SDK 所需的头文件、动态库、生成器和许可文件。

| 依赖 | 版本 | 许可证 | 许可目录 |
|---|---|---|---|
| Fast DDS | 3.6.3（Vexis 私有 ABI） | Apache-2.0 | `fastdds/` |
| Fast CDR | 2.3.6（Vexis 私有 ABI） | Apache-2.0 | `fastcdr/` |
| Fast DDS-Gen / IDL Parser | 4.3.0 / 4.3.0（Vexis 定制生成器） | Apache-2.0 及内嵌依赖许可 | `fastddsgen/` |
| foonathan/memory | 0.7.3 | Zlib | `foonathan_memory/` |
| Asio | 1.34.2 | BSL-1.0 | `asio/` |
| tinyxml2 | 9.0.0（编入 Fast DDS） | Zlib | `tinyxml2/` |
| log4cplus | 2.2.1（Vexis 定制） | BSD-2-Clause / Apache-2.0，threadpool 为 Zlib | `log4cplus/` |
| Zenoh-C / Zenoh Rust | 1.10.2（定制版） | EPL-2.0 OR Apache-2.0 | `zenoh/` |
| msgpack-c++ | 7.0.0 | BSL-1.0 | `msgpack/` |
| LCM | 1.5.3 | LGPL-2.1 | `lcm/` |
| GLib | 2.72.4 | LGPL-2.1-or-later 及文件声明 | `lcm/glib/` |
| PCRE | 8.39 | BSD-3-Clause | `lcm/pcre/` |
| hiredis | 1.5.0 头文件（开发快照） | BSD-3-Clause | `hiredis/` |
| MCAP C++ | 2.1.3 | MIT | `mcap/` |
| Zstandard | 1.4.8 | BSD-3-Clause OR GPL-2.0（按 BSD 条款分发） | `zstd/` |
| toml11 | 4.4.0 | MIT | `toml/` |
| Eigen | 3.4.90 头文件（开发快照） | MPL-2.0 为主，另含 BSD、LGPL、MINPACK | `eigen/` |
| pybind11 | 3.0.0.dev1 | BSD-3-Clause | `pybind11/` |

## 再分发

保留随包的许可证、版权和第三方声明。对于修改过的 Apache-2.0 文件，注明修改。

- Fast DDS-Gen 的 Java 依赖声明位于 `fastddsgen/third-party/`。再分发时按 Nashorn 的 GPLv2 + Classpath Exception 条款提供对应源码。
- 再分发 LCM、GLib 等 LGPL 库时，按条款提供对应源码和替换或重新链接所需材料。
- 分发包含 MPL 代码的二进制时，提供对应源码并说明获取方式。Eigen 以各头文件的许可声明为准。
- 分发 Zenoh 时，按实际构建的依赖清单保留 Rust 依赖的许可和声明。
