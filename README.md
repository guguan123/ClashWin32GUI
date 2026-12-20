# Clash GUI

一个只有几百 KB、纯 Win32 API 写成的 Clash (mihomo) 托盘启动器。

它只做这几件事：

- 启动 / 停止 / 重启 Clash 内核，最小化在托盘
- 定时更新订阅，配置变化后平滑重载内核


## 下载

在 [Releases](https://github.com/ZerexaNet/ClashWin32GUI/releases) 中：

- `ClashWin32GUI-vX.Y.Z-x64.zip`：解压即用，配置和数据保存在程序目录。
- `nightly` 预发布：`main` 分支的最新自动构建。

解压 ZIP 到目标目录后运行 `ClashGUI.exe`，配置和数据会保存在该目录。

便携包**不包含内核**。请自行从 [Mihomo 官方发布页](https://github.com/MetaCubeX/mihomo/releases) 下载适合你电脑的 Windows 版本，解压后把 `mihomo-windows-*.exe` 放到 `ClashGUI.exe` 旁边，或把内核所在的绝对目录加入 `PATH`。程序先找同目录，再按 `PATH` 顺序查找。

## 使用

### 数据目录

配置和数据均保存在程序所在目录。托盘菜单「打开数据目录」可以直接打开该目录：

```
ClashGUI.ini        ← 设置，首次运行自动生成
profiles\*.yaml      ← 配置文件 / 订阅下载到这里
logs\core.log        ← 内核输出
```

内核的工作目录 (`-d`) 就是数据目录，所以 `external-ui: ui`、geo 数据、`cache.db` 等相对路径都相对于数据目录。

### 托盘菜单

| 菜单 | 说明 |
| --- | --- |
| 配置 ▸ | 切换 `profiles` 中的配置；更新订阅、添加订阅、编辑当前配置、打开目录 |
| 启动 / 重启 / 停止内核 | |
| 查看内核日志 | `logs\core.log` |
| 编辑设置 | 用记事本打开 `ClashGUI.ini` |
| 打开数据目录 | |

托盘图标：灰色 = 内核未运行，蓝色 = 运行中。

### 配置如何生效（平滑重载）

切换配置、订阅更新，或者你手动保存了当前配置文件之后：

1. 先用 `内核 -t` 校验新配置。不通过就保留当前正在运行的配置，并弹出内核给出的错误信息。
2. 通过后，通过一个**只属于本程序的命名管道**（`-ext-ctl-pipe \\.\pipe\ClashWin32GUI-…`）让内核原地重载。内核进程不重启，TUN 网卡不需要重新创建。
3. 这个管道不监听任何网络端口，与配置里的 `external-controller` / `secret` 无关，配置里不写它们也能平滑重载。

内核不支持 `-ext-ctl-pipe`，或配置改了 `external-controller` / `secret` / `external-ui` 时，会重启内核。

找到内核时，下载的订阅同样会先用内核校验；校验失败不会覆盖原文件。




### ClashGUI.ini

```ini
[General]
Profile=my.yaml          ; 当前配置
UpdateInterval=12        ; 订阅自动更新间隔（小时），0 关闭
UserAgent=clash.meta     ; 下载订阅时的 UA

[Subscriptions]
my.yaml=https://example.com/sub?token=xxx

[Updated]                ; 程序自动维护的上次更新时间
```

订阅下载先直连，失败后再通过正在运行的内核代理重试。删除订阅：从 `[Subscriptions]` 里删掉那一行（以及 `profiles` 中的文件）。

### TUN 模式


## 构建

使用 MinGW-w64 或 llvm-mingw 构建：

```
make
# 或指定交叉编译器
make CC=x86_64-w64-mingw32-gcc WINDRES=x86_64-w64-mingw32-windres
```

产物在 `build\ClashGUI.exe`。图标由 `tools\make-icon.ps1` 生成。

## 免责声明

- 本项目仅供学习与技术交流使用，是一个通用的进程启动工具，不提供、不内置、也不推荐任何代理服务器、订阅或节点。
- 使用者应遵守所在国家和地区的法律法规，自行承担使用本软件的一切后果。因使用或无法使用本软件造成的任何直接或间接损失，以及由此引发的法律责任，作者及贡献者概不负责。
- 本软件按“原样”提供，不附带任何明示或暗示的担保（详见 MPL-2.0 第 6、7 条）。
- 下载、使用本软件即表示你已阅读并同意本声明；如不同意，请立即停止使用并删除。

**Disclaimer.** This project is for learning and technical exchange only. It is a generic launcher; it does not provide or endorse any proxy service. It is not affiliated with Clash or mihomo and does not redistribute them; you provide the core and dashboard yourself. You are solely responsible for complying with the laws of your jurisdiction and for any consequences of using it. The software is provided "as is", without warranty of any kind, and the authors accept no liability for any damages or legal consequences arising from its use.

## License

MPL-2.0
