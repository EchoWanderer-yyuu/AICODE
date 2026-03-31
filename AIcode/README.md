# Video Monitor — 实时视频监控（WebSocket MJPEG）

Ubuntu 下运行的实时视频监控系统，使用 **Qt + OpenCV + WebSocket**，无需 WebRTC。

---

## 依赖

- Ubuntu 20.04 / 22.04
- OpenCV 4
- Qt5 (Core, Network, WebSockets)

```bash
sudo apt install -y build-essential cmake libopencv-dev \
    qtbase5-dev libqt5websockets5-dev
```

---

## 编译

```bash
cd ~/Desktop/AIcode
mkdir -p build && cd build
cmake .. -DCMAKE_BUILD_TYPE=Release
make -j$(nproc)
```

---

## 运行

```bash
./monitor_app
```

默认配置：
- 摄像头: `/dev/video0`
- 分辨率: 640x480
- WebSocket: `ws://0.0.0.0:8080`

命令行参数：

```bash
./monitor_app -d 0 -w 1280 -h 720 -f 30 -p 8080
```

| 参数 | 说明 |
|-----|------|
| `-d` | 摄像头设备编号 |
| `-w` | 视频宽度 |
| `-h` | 视频高度 |
| `-f` | 帧率 |
| `-p` | WebSocket 端口 |

---

## 查看视频

浏览器打开 `web/index.html`，输入 WebSocket 地址后点击连接。

本机访问：
```
ws://localhost:8080
```

局域网访问（从其他设备）：
```
ws://<服务器IP>:8080
```

---

## 架构

```
[OpenCV 采集] → JPEG 编码 → WebSocket 广播 → 浏览器 Canvas 渲染
```

简单高效，无需 STUN/TURN/ICE，延迟 < 100ms。
