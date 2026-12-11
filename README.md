# NB 实验室 · 注册机

生成 NB 实验室（NB物理实验 / NB化学实验 / NB生物实验 / 小学科学）的离线激活码，并可阻断激活校验域名以保持激活状态。

## 下载

前往 [Releases](https://github.com/xyz18950377305/NBLabCrack/releases) 下载最新版本。

| 文件               | 说明                                 |
| ---------------- | ---------------------------------- |
| `NBLabCrack.exe` | 原生程序，双击运行，无需安装任何运行时                |
| `NBLabCrack.ps1` | PowerShell 脚本，Windows 10/11 自带运行环境 |

在线运行（无需下载文件，直接在终端执行）：

```
powershell -NoProfile -ExecutionPolicy Bypass -Command "Start-Process powershell -Verb RunAs -WindowStyle Hidden -ArgumentList @('-NoProfile','-ExecutionPolicy','Bypass','-WindowStyle','Hidden','-Command','iex ([Text.Encoding]::UTF8.GetString((iwr -UseBasicParsing \'https://raw.githubusercontent.com/xyz18950377305/NBLabCrack/refs/heads/main/powershell/NBLabCrack.ps1\').Content).TrimStart([char]0xFEFF))')"
```

该方式不落盘，直接在内存中执行，并以管理员身份启动。
可能被安全软件拦截，按提示放行即可。

## 系统要求

- Windows 10 / Windows 11（64 位）
- PowerShell 版本需系统自带 PowerShell 5.1 或更高

## 使用方法

1. 运行 `NBLabCrack.exe`；或右键 `NBLabCrack.ps1`，选择「使用 PowerShell 运行」。若执行策略拦截，在 PowerShell 中执行 `powershell -ExecutionPolicy Bypass -File .\NBLabCrack.ps1`
2. 等待「设备 UUID」与「设备指纹」自动读取完成
3. 设置有效天数（1–9999），点击「生成激活码」
4. 切到「联网阻断」页，点击「开启阻断」，让客户端无法访问激活校验域名
5. 打开对应的 NB 实验室客户端，断开网络连接后进入激活页面，粘贴对应学科的激活码，完成激活
6. 激活完成后，重新连上网络即可正常使用

> **注意**：重新联网不等于解除阻断，不可关闭「联网阻断」页里的阻断，需一直保持开启。
> 一旦解除，客户端联网时会向服务器校验激活状态，服务器返回的结果会使客户端将本地激活记录清除，激活随之失效。

## 联网阻断

客户端启动后会向以下域名请求激活校验：

```
activate-offline-backend.nobook.com
activate-offline-backend.noteach.com.cn
activate-offline.nobook.com
activate-offline.noteach.com.cn
```

「联网阻断」页把这些域名在 hosts 文件中指向 `0.0.0.1`，使校验请求无法到达服务端。

登录、实验数据、课件、软件更新使用其它域名，不受阻断影响。

修改 hosts 需要管理员权限，点击按钮后会弹出 UAC 确认。

## 激活码结构

```
D(4) + DD(4) + S(4) + C(4)     共 16 位
```

| 段   | 取值                              |
| --- | ------------------------------- |
| D   | `md5ascii4(设备指纹)`               |
| DD  | 有效天数，四位补零                       |
| S   | `md5ascii4(学科 pid)`             |
| C   | `md5ascii4(设备指纹 + DD + 学科 pid)` |

`md5ascii4(x)`：取 `md5(x)` 十六进制前 4 个字符，逐字符取 ASCII 码拼成十进制串，再截前 4 位。

设备指纹 = `md5(uuid[0] + ... + uuid[n])`，每个 uuid 是对硬盘序列号或网卡 MAC 做 `sha1(["browser","javascript","<原始值>"])` 的结果。

## 学科

| 学科   | pid               | S 段（`md5ascii4(pid)`） |
| ---- | ----------------- | --------------------- |
| 初中物理 | `CZWlTE4lVgz9`    | `5756`                |
| 高中物理 | `GZWLcJQXfD9W`    | `5099`                |
| 初中化学 | `CZHXNDZHTa75`    | `1005`                |
| 高中化学 | `GZHXXV8IClkO`    | `5748`                |
| 初中生物 | `JuFhE84jRhEh`    | `5197`                |
| 高中生物 | `EjEViMk33jNr`    | `5199`                |
| 小学科学 | `iwjngieNGEAiEI2` | `1015`                |

## 输出顺序

按客户端分组，组内按学科排列：

```
【NB物理实验】  初中物理、高中物理
【NB化学实验】  初中化学、高中化学
【NB生物实验】  初中生物、高中生物
【NB科学实验】  小学科学
```

## 注意事项

- 设备指纹由系统盘序列号与物理网卡 MAC 计算；更换硬盘、网卡或使用虚拟机后需重新生成
- 客户端更新后可能改变激活校验逻辑，届时需重新分析
- hosts 文件可能被安全软件或系统更新还原，客户端更新后需确认阻断段是否仍在
- 虚拟机的 MAC 前缀会被识别并排除，虚拟机内生成的激活码与宿主机不同

## 技术文档

- [逆向说明](docs/逆向说明.md)：客户端目录结构、设备标识采集、激活码校验、存储加密
- [注册机实现](docs/注册机实现.md)：两版结构、编译方法、源码模块、实现要点

## 目录

```
win32\          原生 Win32 版本
  main.c          源码
  编译.bat        构建脚本
  NBLabCrack.exe  交付文件
  res.rc          版本资源
  app.manifest    清单

powershell\     PowerShell 版本
  NBLabCrack.ps1      源码/交付文件

docs\           说明文档
  逆向说明.md
  注册机实现.md

tools\          辅助脚本
  Unpacker.js     .nbres 解包
  patch.js        补丁脚本
```

## 从源码构建（win32）

需要 MinGW-w64（MSYS2 UCRT64）。

```
cd win32
编译.bat
```

脚本顶部的 `MSYS` 变量需指向 `gcc.exe` 所在目录，默认为 `D:\msys64\ucrt64\bin`。

## 适用版本

- 客户端 `v3.21.12`
- `nb_version.json` = `v6.4.6`，hash `8973cd`

## 免责声明

本项目为技术研究与学习交流用途，不提供任何形式的担保。

使用本工具可能违反软件最终用户许可协议（EULA），并可能导致账号封禁、软件功能受限或其他后果。使用者应自行承担全部风险与责任。

本项目不包含、不分发任何受版权保护的软件本体或其组成部分，仅通过公开可获取的技术信息实现功能。所有商标、产品名称与版权归其各自所有者。

请勿将本工具用于商业用途或任何违反当地法律法规的场景。因使用本工具产生的一切直接或间接损失，作者不承担责任。

如相关权利方认为本项目侵犯其权益，请联系删除。

## 许可

本项目源码采用 [MIT License](LICENSE) 授权。

MIT 许可仅覆盖本项目自身代码，不涉及任何第三方软件的知识产权。
