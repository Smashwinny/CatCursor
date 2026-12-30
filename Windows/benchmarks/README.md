# Windows 动画与待机测试

本机为 Windows 11 x64，12 个逻辑处理器，170 Hz 屏幕和硬件加速。数据来自固定轨迹和静止输入。测试运行时无需移动鼠标或更改指针。不同硬件、后台任务、显卡驱动和 Windows 的计时粒度都会影响结果。

## 动画

| 轨迹 | 时长 | 提交帧数 | 每秒更新 | 99% 更新间隔不超过 | 进程 CPU 时间 | 整机 CPU 占比 |
| --- | ---: | ---: | ---: | ---: | ---: | ---: |
| 1.2.1 连续移动 | 10.0004 秒 | 587 | 58.70 | 未记录 | 796.875 毫秒 | 0.664% |
| 1.3.0 连续移动 | 10.0035 秒 | 1700 | 169.94 | 5.99 毫秒 | 593.750 毫秒 | 0.495% |
| 1.3.0 频繁急转 | 10.0001 秒 | 1699 | 169.90 | 6.08 毫秒 | 453.125 毫秒 | 0.378% |

连续移动的两次测试使用同一位置函数和相同的拖动、翻滚时间段。新版增加了三维插值和毛色细节。两次测试的帧数与 CPU 时间分别计算，未对视觉质量作等价假设。CPU 时间按进程统计，除以测试时长和逻辑处理器数后得到整机占比。以整段外部计时计算，包含初始化和退出时，1.3.0 连续移动占 0.700%，急转占 0.627%。

本表统计程序向桌面合成器提交更新的频率。它不能测量显示器实际呈现的每一帧或端到端输入延迟。显卡计算和桌面窗口管理器的消耗不在进程 CPU 统计中。详见[原生版操作与测试参数](../native/README.md)。

## 静止后的进程 CPU 周期

| 版本和状态 | 测量时长 | 动画更新 | CPU 周期 |
| --- | ---: | ---: | ---: |
| 仓库 1.2.0 睡姿动画 | 60.0007 秒 | 598 | 2,932,784,248 |
| 1.3.0 普通休眠 | 15.0014 秒 | 0 | 28,079,990 |
| 1.3.0 深度待机，第一次 | 60.0216 秒 | 0 | 2,312,295 |
| 1.3.0 深度待机，第二次 | 59.9944 秒 | 0 | 2,267,364 |

各组均使用同一个静止点、默认大小的黑猫和 Windows 的 `QueryProcessCycleTime`。各自的 CPU 周期数除以各自的测量秒数后，1.2.0 的读数约为普通休眠的 26 倍、两次深度待机的 1,269 倍和 1,293 倍。周期数不直接等于耗电量或 CPU 占用率。

**上述千倍差异只适用于旧版还在刷新睡姿的时段与新版已释放显卡资源的时段。** 1.2.1 已经会停止重绘。这里没有测出相对 1.2.1 的千倍提升，也不能把差异推到鼠标移动或全天使用。测试不计入托盘、指针恢复进程、启动、进入待机和唤醒的成本。

正常使用时，默认静止约 4.4 秒后停止动画，再连续休眠或暂停 15 分钟才尝试释放硬件绘图资源。`--benchmark-standby` 将后一个等待时间缩短到 0.25 秒。每轮从切换完成后开始计量，60 秒后模拟移动，前台用软件绘制，后台恢复硬件加速。两轮唤醒测试的首帧提交耗时分别为 3.44 和 3.57 毫秒。其后约 1.5 秒内最长更新间隔分别为 76.49 和 11.76 毫秒。偶发长帧仍可能出现。

## 复测

在有完整 Git 历史的仓库根目录，按[构建说明](../native/README.md)准备 Visual Studio C++、Windows SDK 及 Node.js。旧构建还使用 npm。以下命令在独立目录展开旧版并仅替换测试输入和计量代码，保留旧的渲染、动画与定时逻辑。测试补丁会使用独立进程互斥名称，并让旧程序始终进入测试模式。

```powershell
$ErrorActionPreference = 'Stop'
$root = (Get-Location).Path
$relative = 'dist/compare-1.2.0'
$old = Join-Path $root $relative
if (Test-Path -LiteralPath $old) { throw 'Choose an unused comparison directory' }
New-Item -ItemType Directory -Path $old | Out-Null
git archive --format=zip --output="$old/source.zip" 322143ac6d7ffb675b9048425140a5b73aa4d97f Windows Assets/AppIcon.ico Resources
if ($LASTEXITCODE) { throw 'git archive failed' }
Expand-Archive -LiteralPath "$old/source.zip" -DestinationPath $old
git apply --no-index --directory="$relative" Windows/benchmarks/idle-1.2.0.patch
if ($LASTEXITCODE -or !(Select-String -LiteralPath "$old/Windows/native/main.cpp" -SimpleMatch 'app.benchmark=true;')) {
    throw 'benchmark patch failed'
}
Push-Location $old
try {
    .\Windows\native\build.cmd
    if ($LASTEXITCODE) { throw 'historical build failed' }
    $p = Start-Process -FilePath .\dist\native\CatCursor.exe -ArgumentList '--benchmark' -WorkingDirectory $PWD.Path -WindowStyle Hidden -PassThru -Wait
    if ($p.ExitCode) { throw 'historical benchmark failed' }
    Get-Content .\benchmark-idle.txt
} finally { Pop-Location }
.\Windows\build.ps1
Push-Location .\dist\native
try {
    foreach ($name in 'benchmark','benchmark-turns','benchmark-idle','benchmark-standby') {
        $p = Start-Process -FilePath .\CatCursor.exe -ArgumentList "--$name" -WorkingDirectory $PWD.Path -WindowStyle Hidden -PassThru -Wait
        if ($p.ExitCode) { throw "$name failed" }
        Get-Content ".\$name.txt"
    }
} finally { Pop-Location }
```
