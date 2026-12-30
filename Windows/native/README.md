# 猫猫光标 · Windows 原生版 v1.2.1

适用于 Windows 10 / 11 x64。先退出旧版，再解压并运行 CatCursor.exe。无需安装 WebView2、.NET 或 Node.js。程序未签名。

- 右键托盘猫咪切换黑猫、橘猫及三档尺寸。双击暂停或继续，右键选择「退出」关闭。
- 红点中心是点击位置。左右键和中键触发拍爪，滚轮触发翻滚，拖动左键时隐藏红点并推毛线球。快速左右晃动可触发转圈。
- 移动和互动时最高 60 FPS。停下后小猫会坐下、趴下，约 4.4 秒后保持静态睡姿。睡着后停止动画计时和绘制，移动鼠标、点击或滚动即可唤醒。暂停会隐藏小猫并恢复系统指针。
- 程序临时替换常用系统指针。第二个同名进程只等待主进程退出，以便异常时恢复。若两个进程都被强制结束，请在程序所在目录运行 CatCursor.exe --restore，或用 main.cpl 重新应用鼠标指针方案。
- 与旧版共用 %LOCALAPPDATA%\CatCursor\preferences.txt。如需回退，退出新版即可重新使用旧版。

## 与 Mac 版的区别

小猫使用原始模型预先绘制的多方向帧，行走、奔跑和推球有 16 个方向，拍爪有 8 个方向。转身、睡醒和动作切换可能看得出方向和姿势的变化。拖动时毛线球跟随鼠标，松开后按速度滚动淡出。不同应用的自绘指针及独占全屏显示可能与桌面不同。

## 降低 CPU 占用的方式

程序通过 Windows Raw Input 接收鼠标事件，合并连续移动后读取屏幕坐标。坐下和趴下时只为下一张姿势图或状态切换设置一次性计时器。动画帧、位置、透明度和缩放比例都没变化时跳过绘制。小猫和毛线球靠近时共用一个透明窗口，只更新画面变化的区域。两者相距较远时分开绘制，避免分配大块透明画布。

鼠标事件只在本机处理。未向系统发送原始鼠标输入的远程桌面工具或程序化光标移动，可能要等下一次实体鼠标输入才触发跟随。

## 性能自测

请先退出正在运行的猫猫光标，在解压目录中打开 PowerShell 并运行以下命令。两种测试都不移动真实鼠标、不替换系统指针、不读写个人偏好。

```powershell
Start-Process -FilePath .\CatCursor.exe -ArgumentList '--benchmark' -WindowStyle Hidden -Wait
Get-Content .\benchmark.txt
Start-Process -FilePath .\CatCursor.exe -ArgumentList '--benchmark-idle' -WindowStyle Hidden -Wait
Get-Content .\benchmark-idle.txt
```

第一项模拟约 10 秒的移动、拖动和翻滚，记录动画调度帧率和最短帧间隔。第二项等待小猫睡着，记录约 15 秒的静止状态，再模拟一次鼠标移动。正常情况下 `idle_frames` 为 0，`woke` 为 1。

`cpu_ms` 是测量期间 Windows 记录的进程 CPU 时间，`cpu_percent` 是它占所有逻辑处理器可用时间的百分比。读数为 0 表示采样期间没有测得增量。测试不含托盘和指针恢复进程，实际占用会随硬件、显示缩放和输入频率变化。

## 从项目源码构建

使用 Visual Studio 2022 或更新版的 C++ 桌面开发工具、Windows SDK、Node.js 和 npm。在项目根目录运行 `.\Windows\build.ps1`，会生成 `dist\native\CatCursor.exe` 和 `dist\CatCursor-Windows-x64.zip`，并显示压缩包的 SHA-256。首次构建需要下载锁定的 Canvas 构建依赖。仅修改 C++ 代码时，可运行 `.\Windows\native\build.cmd quick` 复用帧数据并更新可执行文件。
