# zlib 1.3.1（只含压缩用到的文件）

`rUGP/native/` 的 rugp-tools 写 PNG 时用这份 zlib 压缩图像数据。被它取代的 Python 版用 `zlib.compress(data, 9)`，只有用同一个 zlib 版本，输出才能逐字节一致。

## 来源与校验

- 下载地址：<https://github.com/madler/zlib/releases/download/v1.3.1/zlib-1.3.1.tar.gz>（zlib 官方仓库 madler/zlib 的 v1.3.1 Release）
- 压缩包 SHA-256：`9a93b2b7dfdac77ceba5a558a580e74667dd6fede4585b91eefb60f03b72df23`
- 签名：同一 Release 的 `zlib-1.3.1.tar.gz.asc`，用 Mark Adler 的公钥验证通过（指纹 `5ED4 6A67 21D3 6558 7791  E2AA 783F CD8E 58BC AFBA`）。
- 许可证：zlib License，原文见本目录 `LICENSE`。

## 取了哪些文件

以下文件从压缩包原样复制、没有改动。其余文件（说明文档、解压、gzip 文件读写、构建脚本、contrib 等）用不到，没有放进来。编译时加 `-DNO_GZIP`：只输出 zlib 格式，不需要 `crc32.c`。

| 文件 | SHA-256 |
| --- | --- |
| `LICENSE` | `845efc77857d485d91fb3e0b884aaa929368c717ae8186b66fe1ed2495753243` |
| `adler32.c` | `9cd1443a24ff2a3053961695bd432035c58347386a420d3388232376ebabe211` |
| `deflate.c` | `3b956337350f94c34987750f785587ef33d9c89ceaebb7c2afb189c956360cbe` |
| `deflate.h` | `48baf016326d8d5e3e32ac8153cc7e22f854b8e6834830b167b998a7fb1e7989` |
| `gzguts.h` | `716fa648aca1bb06c219d7b97ad4846d8479206143bc39557bfd8283f5783e04` |
| `trees.c` | `f63c68c16c05fcd196050529d1a0e7657960e4136b9987d90a6ac3e58a964b0f` |
| `trees.h` | `bb0a9d3ca88ee00c81adb7c636e73b97085f6ef1b52d6d58edbe2b6dc3adeb4d` |
| `zconf.h` | `f5134250a67d57459234b63858f0d9d3ef8dcc48e9e1028d3f4fdcf6eae677ae` |
| `zlib.h` | `8a5579af72ea4f427ff00a4150f0ccb3fc5c1e4379f726e101133b1ab9fc600c` |
| `zutil.c` | `8ced40d8c88588811edd2bdb35b7439983d5e1f8e9e32b8a3b244731f3c317b7` |
| `zutil.h` | `dddb2dc7a1dc339ecf2c8e089b366f08bb731c0839c7110240d17ce731bb4fea` |

核对方法：下载上面的压缩包，确认 SHA-256 一致，解压后逐个比较这些文件的 SHA-256。

升级时整套换新版本，并用 `rUGP/native/tests` 重新确认 PNG 输出和当时 Python 用的 zlib 一致。
