# EasyRecord v2

Windows 区域录屏工具的 C++ 版本。可拖拽的录制框、倍速预览、时间轴裁切，以及 MP4 / GIF 导出。界面沿用原来的 EasyRecord。

<p align="center">
  <img src="assets/easyrecord-logo.svg" alt="EasyRecord logo" width="240">
</p>

## 功能

- **区域录制**：可缩放的录制框、细边框、四角和边缘拖拽、贴齐显示器、拖边时的放大镜。画面最高 1080p（1920×1080），更大的区域会等比缩小后再保存
- **硬盘缓存**：帧写在系统临时目录的内存映射文件里，不把整段画面留在内存中。临时盘剩余空间不足 1 GB 时停止，状态行显示 `Not enough disk space`
- **全局热键**：`F7` 打开录制框或开始录制，`F8` 停止（其他窗口在前台时也生效）
- **系统声音**：默认录当前播放设备听到的声音，不含麦克风；导出 MP4 时随裁切和倍速一起处理
- **预览**：查看刚录的画面或导入的视频，调倍速，在时间轴上裁切
- **导出**：H.264 MP4（方便微信和 PowerPoint 播放）或 GIF；画质分 Low / Medium / High。有合适显卡时用 NVENC、AMF 或 QSV，否则用 libx264
- **导入**：拖入文件或用文件选择框打开，再调速、裁切、重新导出。超过 1080p 的视频会先缩小到 1920×1080 以内
- **桌面快捷方式**：Tools 菜单，或 Settings 里的 Create Desktop Shortcut

## 环境

- Windows 10 或 11
- Visual Studio 2022、CMake
- Qt 6.10（默认 `C:\Qt\6.10.1\msvc2022_64`）
- FFmpeg 已放在 `third_party/ffmpeg`。编译时会把 `ffmpeg.exe` 和 `ffprobe.exe` 复制到 `EasyRecord.exe` 旁边，把整个 Release 文件夹拷到别的电脑即可使用。Settings 里仍可以改成其他路径。程序的查找顺序是：Settings 里的路径、程序旁边的 `ffmpeg.exe`、`F:\ffmpeg\bin\ffmpeg.exe`、PATH。`ffprobe.exe` 要和所用的 `ffmpeg.exe` 在同一目录。

## 开始使用

```bat
run.bat
```

或只编译：

```bat
cmake -S . -B build -G "Visual Studio 17 2022" -A x64 -DCMAKE_PREFIX_PATH=C:/Qt/6.10.1/msvc2022_64
cmake --build build --config Release --parallel
build\Release\EasyRecord.exe
```

## 用法

EasyRecord 有三个界面：**主菜单**、屏幕上的**录制框**，以及用来预览、裁切和导出的 **Play** 窗口。

### 常用流程

1. 点 **Record**（或按 `F7`）显示录制框。
2. 拖四角或边缘调整大小。靠近显示器边缘会吸附，拖边时会出现放大镜。
3. 点录制框上的 **Record F7**（或再按一次 `F7`）开始；**Stop F8** 或 `F8` 停止。
4. 录完默认打开 **Play**。设置倍速，在时间轴上裁切，选择格式和画质，然后 **Save**。
5. 也可以先打开空的 **Play**，再 **Import Video**，或把视频拖到主窗口 / Play 窗口上。

支持导入 mp4、gif、mov、mkv、avi、webm、m4v、wmv、flv、mpeg、mpg、ts。

### 热键

| 按键 | 作用 |
|------|------|
| `F7` | 没有录制框时打开它；录制框已打开时开始录制 |
| `F8` | 停止录制 |
| `Esc` | 未在录制时关闭录制框 |

### MP4 画质

| 档位 | 效果 |
|------|------|
| Low | 编码更快、文件更小，不超过 1280×720 |
| Medium | 默认，均衡，不超过 1920×1080 |
| High | 更清晰，同样不超过 1920×1080 |

三档都不会超过 1080p。High 和 Medium 的分辨率上限相同，High 压缩得更清晰。GIF 不使用画质档，也不包含声音，分辨率同样不超过 1080p。

## 界面

### 主菜单

<p align="center">
  <img src="docs/main-menu.png" alt="EasyRecord main menu" width="480">
</p>

| 元素 | 作用 |
|------|------|
| **Record** | 打开录制框（和没有录制框时按 `F7` 一样） |
| **Play** | 打开预览。有刚录完的内容就直接预览，否则用来导入视频 |
| **Tools → Settings** | 采集帧率、默认倍速、FFmpeg、输出目录、录完是否自动预览、是否录系统声音 |
| **Tools → Create Desktop Shortcut** | 在桌面创建快捷方式 |
| 状态行 | 就绪、正在录制、已保存、录不到声音等原因 |
| 拖入视频 | 把视频文件拖到主窗口上，会打开 Play 并开始导入 |

### 录制框

<p align="center">
  <img src="docs/record-region.png" alt="EasyRecord record region" width="640">
</p>

浮在其他窗口之上，上面是工具条，下面是细橙色边框。边框在取景区域外面，不会被录进去。

| 元素 | 作用 |
|------|------|
| **Record F7** | 开始录框内区域 |
| **Stop F8** | 停止。全局 `F8` 同样有效 |
| **四角 / 边缘** | 拖拽改变大小；靠近显示器边缘会吸附 |
| **工具条** | 拖工具条可移动整个录制框 |
| **放大镜** | 拉边时显示放大画面，方便对齐像素 |
| **框内空白** | 点击会穿透到下面的窗口，方便操作正在被录的内容 |
| **录制中** | 边框变红，显示 REC、计时和帧数。此时不能关闭录制框 |

<p align="center">
  <img src="docs/loupe.png" alt="Resize loupe" width="240">
</p>

### Play 窗口

<p align="center">
  <img src="docs/play-window.png" alt="EasyRecord play window" width="640">
</p>

停止录制后（或导入文件后）在这里回看和导出。导入、导出时会弹出可取消的进度框。

| 区域 | 作用 |
|------|------|
| **预览** | 点击画面播放 / 暂停 |
| **Import Video** | 打开已有视频，也可以把文件拖进窗口 |
| **时间轴** | 一条胶片上有入点和出点。拖两端裁切，拖中间平移选区，悬停有小预览 |
| **Full / In=here / Out=here / Preview clip** | 恢复全长、把当前帧设为入点或出点、只预览选中片段 |
| **Play rate** | 预设从 `0.125x` 到 `128x`，也可以手输。预览会马上按新倍速走 |
| **Format / Quality** | MP4 或 GIF。MP4 可选 Low / Medium / High，默认 Medium |
| **Save to / Save** | 选择路径并保存当前片段。文件名带倍速，例如 `rec_20261207_120000_2x.mp4` |

有系统声音时，MP4 会按裁切区间截取，并按当前倍速调整音速。GIF 只导出画面。

## 配置

设置在程序旁边的 `config.json` 里，可以用 Settings 改，也可以直接编辑文件。主要包括 FFmpeg 路径、输出目录、上次保存目录、采集帧率、默认倍速、画质、是否录系统声音、录完是否自动打开预览、窗口位置和上次录制区域。

## 说明

- 静止画面走 DXGI Desktop Duplication，只在桌面有变化时拷贝；DXGI 不可用时（远程桌面、权限失败）改用 GDI。
- 缓存文件在本机临时目录的 `EasyRecord` 文件夹（一般是 `%TEMP%\EasyRecord`）。内存里只保留正在读写的约 64 MB。录制长度受这块磁盘的剩余空间限制，不再受原来的 4096 MB 内存上限限制。
- 导入默认最多 3600 帧，并且缩放到 1920×1080 以内。播放帧率超过 60fps 的 MP4 会抽到 60fps。
- 保存或导入还没结束时，不要用 `F7` 开始新的录制。
