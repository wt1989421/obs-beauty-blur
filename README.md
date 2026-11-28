# OBS Beauty & Background Blur Plugin (`obs-beauty-blur`)

一款支持 **macOS** 和 **Windows** 的 OBS Studio 原生 C++ 视频滤镜插件，提供 **实时 GPU 美颜** 与 **AI 人像背景虚化 / 边缘虚化**，专为中端显卡（如 **AMD Radeon RX 560 4GB**）深度优化。

## 功能特性

### 1. 实时 GPU 美颜（`.effect` Shader）
- **磨皮强度**：YCbCr 肤色感知 + 保边双边滤波，平滑皮肤纹理的同时保留五官、眉毛与发丝细节。
- **美白程度**：高光保护的柔和提亮曲线，不死白、不过曝。
- **红润度**：针对肤色中间调的柔和暖色红润调节。
- **清晰度 / 锐化**：智能细节锐化，恢复眼部与轮廓清晰度。

### 2. 多种虚化模式
- **AI 人像背景虚化**：在独立后台线程异步推理（不阻塞 OBS 渲染线程，保证 60fps 流畅），配合时间域防抖平滑（EMA）+ 半分辨率两轮可分离高斯模糊，呈现自然散景虚化：
  - **macOS**：使用系统原生 **Apple Vision Framework (`VNGeneratePersonSegmentationRequest`)**，由 Metal/GPU 加速（支持 AMD Radeon RX 560），零第三方依赖，抠图精度高。
  - **Windows**：使用 **ONNX Runtime + DirectML**（兼容 AMD 显卡硬件加速）与内置轻量级 MediaPipe Selfie Segmentation 模型（256×256，仅 ~450KB），不支持 DirectML 时自动回退 CPU 多线程推理。
- **中心清晰 / 边缘虚化（低占用）**：纯 GPU Shader 景深虚化，无 AI 开销，适合高负载直播场景。
- **整画面虚化**：纯 GPU Shader 高斯模糊。

---

## 安装与使用

### macOS 安装
将编译生成的 `obs-beauty-blur.plugin` 复制到：
```bash
~/Library/Application Support/obs-studio/plugins/obs-beauty-blur.plugin
```
重启 OBS Studio 即可。

### Windows 安装
将构建产物中的 `obs-plugins` 和 `data` 目录复制到 OBS Studio 安装目录（默认 `C:\Program Files\obs-studio\`），或复制到用户插件目录：
```text
%ProgramData%\obs-studio\plugins\obs-beauty-blur\
  ├── bin\64bit\obs-beauty-blur.dll
  ├── bin\64bit\onnxruntime.dll
  └── data\...
```
重启 OBS Studio 即可。

### 在 OBS 中使用
1. 在「来源」列表中右键点击你的 **视频采集设备（摄像头）** → **滤镜**。
2. 在「效果滤镜」下方点击 **+** → 选择 **美颜与背景虚化 (Beauty & Blur)**。
3. 在右侧面板自由调节磨皮、美白、红润、锐化以及虚化模式与强度。

---

## 从源码编译

### macOS 本地编译
```bash
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
# 安装到当前用户 OBS 插件目录
mkdir -p "$HOME/Library/Application Support/obs-studio/plugins"
rm -rf "$HOME/Library/Application Support/obs-studio/plugins/obs-beauty-blur.plugin"
cp -R build/obs-beauty-blur.plugin "$HOME/Library/Application Support/obs-studio/plugins/"
```

### Windows 本地编译（Visual Studio 2022）
1. 准备 `libobs` 头文件（`third_party/obs-studio-headers/libobs`）和 `obs.lib`。
2. 下载 `Microsoft.ML.OnnxRuntime.DirectML`（支持 AMD RX 560 DirectML 加速）解压到 `third_party/onnxruntime`。
3. 执行构建：
```powershell
cmake -B build -G "Visual Studio 17 2022" -A x64 `
  -DOBS_LIB_DIR="path/to/libobs/lib" `
  -DONNXRUNTIME_DIR="third_party/onnxruntime"
cmake --build build --config Release
cmake --install build --config Release --prefix dist/obs-beauty-blur-windows-x64
```

### 自动构建双平台产物（GitHub Actions）
仓库已内置 [`.github/workflows/build.yml`](.github/workflows/build.yml)，推送到 GitHub 后可自动同时构建 **Windows x64**（含 DirectML）与 **macOS Universal** 两个平台的插件包。
