# EasyRecord v2

Windows 区域录屏工具的 C++ 版本。界面和操作沿用原来的 EasyRecord：主菜单 Record / Play、可拖拽吸附的录制框、F7 / F8、时间轴裁切、倍速预览，以及 MP4 / GIF 导出。

当前版本在此之上增加了系统声音、显卡编码、画质档、可取消的导入/导出进度，以及拖入视频导入。

## 构建和运行

需要 Visual Studio 2022、CMake，以及 Qt 6.10（`C:\Qt\6.10.1\msvc2022_64`）。编码使用本机的 FFmpeg（优先 Settings 里的路径，其次程序旁边的 `ffmpeg.exe`，再其次 `F:\ffmpeg\bin\ffmpeg.exe` 和 PATH）。导入时用同一目录下的 `ffprobe.exe` 读取分辨率和帧数。

```bat
run.bat
```

或只编译：

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/6.10.1/msvc2022_64
cmake --build build --config Release --parallel
build\Release\EasyRecord.exe
```

配置写在程序旁边的 `config.json`，包括上次录制区域、窗口位置、输出目录和上次保存目录。

## 近期改动

- **系统声音**：默认录制当前播放设备听到的声音（WASAPI loopback，不含麦克风）。停止后写成临时 WAV，导出 MP4 时按裁切区间截取，并按预览倍速做 `atempo`，编码为 AAC 160 kbps 立体声。GIF 不带声音。录不到时主界面会标明原因，画面仍然保留。
- **显卡编码**：导出 MP4 时按显卡选择 NVENC、AMF 或 QSV（跳过远程桌面、虚拟显示等适配器，并先试编一小段确认可用）。失败或没有合适显卡时回退到 libx264。进度条会显示正在用的显卡名称。
- **画质**：Low（长边不超过 720p，CRF 28）、Medium（不超过 1080p，CRF 23）、High（保持原始尺寸，CRF 18）。只对 MP4 生效。
- **进度和取消**：导入、导出都有进度框，可以取消。编码写完帧之后会继续显示 “Finishing encode”，避免停在 100% 看起来像卡住。
- **录完即预览**：默认录完自动打开 Play。可在 Settings 里关掉。
- **拖入导入**：主窗口和 Play 窗口都可以拖入视频。支持 mp4、gif、mov、mkv、avi、webm、m4v、wmv、flv、mpeg、mpg、ts。
- **录制框**：记住上次区域（按物理像素对齐，适配 DPI）。录制中显示计时、帧数和 REC。框内空白处点击穿透，方便操作被录的窗口；边框和工具条仍可拖拽。边框只有 2 像素，周围有更宽的拖拽带，放大镜只在拉边时出现。
- **时间轴**：缩略图条、入点/出点拖拽、整段平移、悬停小预览，以及 Full / In=here / Out=here / Preview clip。倍速预设从 0.125x 到 128x，也可手输；保存文件名带倍率，例如 `rec_20261207_120000_2x.mp4`。

## 采集和导出

采集不再把每一帧做成图片对象。静止画面走 DXGI Desktop Duplication，只在桌面有变化时拷贝区域；拿不到新帧就复用上一帧。DXGI 不可用时（远程桌面、权限失败）自动改用 GDI BitBlt。

导出和导入都把原始像素直接送给 FFmpeg，不再写临时 PNG。MP4 使用 yuv420p、`avc1` 和 faststart，方便微信和 PowerPoint 播放。播放帧率超过 60fps 时按 60fps 抽帧；GIF 不抽帧，并用调色板生成。导入在解码阶段限制帧数和长边（默认最多 3600 帧、长边 1920），帧数过多时先降低采样帧率。

帧数据按块存放，录制变长时不会反复拷贝已有画面。内存上限默认 4096 MB，同时最多 20000 帧，先到者为准。实际采集帧率按录制耗时回写，用来对齐预览时长和声音。

## 操作

| 操作 | 作用 |
|------|------|
| Record | 打开录制框；框上的 Record 或 F7 开始 |
| Play | 打开预览、导入、裁切和保存 |
| 拖入视频 | 在主窗口或 Play 窗口导入 |
| F7 | 没有录制框时打开它；已打开时开始录制 |
| F8 | 停止录制 |
| Esc | 未在录制时关闭录制框 |
| 时间轴两端 | 拖入点和出点；中间可平移选区 |
| Tools → Settings | 采集帧率、默认倍速、FFmpeg、输出目录、录完自动预览、系统声音 |
| Tools → Create Desktop Shortcut | 在桌面创建快捷方式 |

录制框的橙色边在取景区域外面，边框不会被录进去。拖动四角或边缘时会贴齐显示器边界，并显示放大镜。录制中边框变为红色，此时不能关闭录制框。
