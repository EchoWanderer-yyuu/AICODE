# =====================================================================
#  WebRTC Video Monitor — Ubuntu Build Guide
# =====================================================================

## 1 · 系统要求

- **Ubuntu 20.04 / 22.04** (LTS)
- GCC / G++ 9+
- CMake ≥ 3.16
- Git

## 2 · 基础依赖

```bash
sudo apt update
sudo apt install -y \
    build-essential cmake pkg-config \
    libopencv-dev libopencv-videoio-dev \
    libqt5websockets5-dev qtbase5-dev qtbase5-dev-tools \
    libssl-dev libsrtp2-dev libnice-dev libusrsctp-dev \
    libavahi-common-dev libasound2-dev
```

## 3 · 安装 libdatachannel (v0.18+)

```bash
git clone --depth 1 --branch v0.18.2 https://github.com/paullouisageneau/libdatachannel.git
cd libdatachannel
git submodule update --init --recursive

mkdir build && cd build
cmake .. -DUSE_NICE=ON -DUSE_SRTP=ON -DUSE_SCTP=ON \
         -DUSE_OPENSSL_SSL=ON -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
sudo make install
sudo ldconfig
```

## 4 · 构建项目

```bash
cd ~/Desktop/AIcode          # 项目根目录
mkdir build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

## 5 · 运行

```bash
./monitor_app
```

运行时确保：
- 摄像头已连接（V4L2 设备，如 `/dev/video0`）
- 端口 **8080**（WebSocket 信令）和 **8088**（HTTP 页面服务）未被占用

## 6 · 架构说明

```
┌──────────────────────────────────────────────────────────────┐
│                      monitor_app (Qt 主进程)                 │
│  ┌────────────────┐  ┌──────────────┐  ┌────────────────┐  │
│  │  VideoCapturer │→ │ WebRTC Server │  │ WebSocket Server│ │
│  │  (OpenCV)      │  │ (libdatachannel)│ │ :8080 (信令)   │ │
│  └────────────────┘  └──────────────┘  └────────────────┘  │
│                                          │                  │
└──────────────────────────────────────────┼──────────────────┘
                                           │ WebSocket
                                  ┌────────▼────────┐
                                  │  Browser (Qt WebEngine)│
                                  │  localhost:8088       │
                                  └───────────────────────┘
```

帧流向：

```
OpenCV(cv::VideoCapture)
  → cv::Mat 帧
  → jpeg 编码 (imencode)
  → WebRTC DataChannel (binary)
  → Browser WebRTC DataChannel
  → Canvas / <img> 显示
```

## 7 · 常见问题

| 问题 | 解决方案 |
|------|----------|
| `Could not open video device` | 检查 `/dev/video0` 是否存在，更换设备编号 |
| `libdatachannel not found` | 确认执行了 `sudo ldconfig` |
| 浏览器无法连接 | 确认防火墙开放了 8080/8088 |
| 编译 OOM | 将 `make -j$(nproc)` 改为 `make -j2` |
