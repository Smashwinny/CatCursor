# 猫猫光标 · Windows x64 1.3.0

适用于 Windows 10 / 11 x64。退出旧版，把压缩包解到固定目录，双击 `CatCursor.exe`。程序未签名，无需另外安装运行时。

## 操作

- 移动鼠标时，小猫跟着红点跑。红点中心是点击位置。双击托盘图标可暂停或继续。暂停时隐藏小猫，恢复系统指针。
- 右键托盘图标可切换八种毛色、三档尺寸、保留系统指针，或选择「退出」。原有毛色和大小会尽量沿用。新设置单独写入 `%LOCALAPPDATA%\CatCursor\smooth.txt`，不改动旧配置或开机启动项。
- 鼠标左、右、中键分别触发拍爪。滚轮触发翻滚。左键拖动时推毛线球，松开后球会滚动并淡出。快速左右晃动可以触发转圈。
- 手动选择「和蝴蝶玩」可让小猫追蝶。默认关闭自动追蝶。开启后，长时间未触发追蝶且指针静止约 3.6 秒时，会在睡觉前追一会儿蝴蝶。移动或点击可中断。
- 默认临时替换常用系统指针。第二个同名进程等待主进程退出，负责异常退出时恢复指针。如果两个进程都被强制结束，请在程序目录运行 `.\CatCursor.exe --restore`，也可以在 `main.cpl` 中重新应用指针方案。

## 流畅度和资源消耗

- 运行时从三维姿势插值，按连续角度计算头部、身体、四肢和尾巴的位置。Direct3D 11 绘制小猫，DirectComposition 更新小猫和玩具在桌面上的位置。当前指针和点击位置始终来自实际输入。
- Windows 11 支持合成器时钟时跟随桌面刷新。没有该时钟时使用单次计时器。硬件加速不可用时尝试软件绘制，目标为 45 FPS，软件模式的 CPU 占用可能更高。
- 显卡可以一次绘制最多 8 个相邻姿势。程序逐帧对照实际输入。任一关节的投影位置相差超过半个像素就重新绘制。快速变向时会缩短预先绘制的长度。
- 默认停下约 4.4 秒后，小猫进入静态睡姿。此时停止动画计时、轮询和绘制，由 Windows 消息唤醒。鼠标移动、点击和滚动通过 Raw Input 在本机处理，不记录或上传轨迹。
- 连续休眠或暂停 15 分钟后，硬件加速版尝试释放显卡资源。之后仅保留静态画面。再次移动时使用同一套着色器临时进行软件绘制，同时在后台重建显卡资源。切换期间的瞬时占用可能略高。
- 部分远程控制工具、程序化移动可能不发送 Raw Input。自绘指针、独占全屏、虚拟机和不同刷新率的多显示器环境可能影响显示或跟随效果。

## 性能自测

在有写入权限的解压目录中打开 PowerShell。测试会在桌面显示一只临时小猫，使用固定轨迹，不移动真实鼠标、不替换指针、不更改偏好或自启设置。每次运行会覆盖本目录中对应名称的测试结果。

```powershell
foreach ($mode in 'benchmark','benchmark-turns','benchmark-idle','benchmark-standby') {
    $p = Start-Process -FilePath .\CatCursor.exe -ArgumentList "--$mode" -WorkingDirectory $PWD.Path -WindowStyle Hidden -PassThru -Wait
    if ($p.ExitCode -ne 0) { throw "$mode failed" }
    Get-Content ".\$mode.txt"
}
```

前两项各约 10 秒，分别模拟连续移动和频繁急转，均包含拖动和翻滚。第三项等待睡着后测量 15 秒，再通过鼠标事件处理函数模拟一次移动。第四项需要硬件加速，缩短等待释放资源的时间，测量 60 秒深度待机及唤醒后约 1.5 秒的连续移动。静止时应为 `idle_frames 0`，唤醒成功时为 `woke 1`。

| 指标 | 含义 |
| --- | --- |
| `fps` | 每秒提交到桌面合成器的动画更新次数。屏幕最终显示的次数还取决于系统合成与显示设备。 |
| `median_ms`、`p95_ms`、`p99_ms` | 更新间隔的中位数、第 95 和第 99 百分位数 |
| `late_frames` | 更新间隔超过中位数 1.5 倍的次数 |
| `pose_batches`、`yarn_batches` | 提交给显卡的姿势批次和毛线球批次 |
| `sleep_cycles`、`first_update_ms` | 休眠期间进程的 CPU 周期数，以及测试唤醒后提交首帧所用的毫秒数 |
| `cpu_ms`、`cpu_percent` | Windows 统计的进程 CPU 时间，以及除以采样时长和逻辑处理器总数后的整机占比。0 表示没有测得增量。 |

测试排除启动初始化、托盘、真实鼠标输入和指针恢复进程的开销。GPU 和桌面窗口管理器的工作也不计入进程 CPU。实际结果随设备、输入频率、缩放和系统负载变化。

## 从项目源码构建

使用 Visual Studio 2022 或更新版本的 C++ 桌面开发工具、Windows SDK（包含 `fxc`、`rc`）和 Node.js。在项目根目录运行以下命令。

```powershell
.\Windows\build.ps1
.\Windows\native\build.cmd test
Push-Location .\dist\native
try { .\tests.exe } finally { Pop-Location }
```

构建直接从项目中的 `macOS/animals.js` 提取三维姿势，无需下载 npm 包。发布文件为 `dist\native\CatCursor.exe` 和 `dist\CatCursor-Windows-x64.zip`。测试程序检查连续转向、状态切换、休眠唤醒、姿势缓存和 24 张渲染结果，并在当前目录输出 `poses.bmp`。仅修改 C++ 或着色器时，可运行 `.\Windows\native\build.cmd quick` 复用姿势数据。
