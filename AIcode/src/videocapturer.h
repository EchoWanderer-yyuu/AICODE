// ====================================================================
//  VideoCapturer — OpenCV 视频帧采集 + 编码 + 信号发射
//  支持 V4L2 摄像头，输出 JPEG 压缩后的二进制帧（用于 WebRTC DataChannel）
// ====================================================================

#pragma once

#include <QObject>
#include <QImage>
#include <QByteArray>
#include <QTimer>
#include <QMutex>
#include <QQueue>

#include <opencv2/videoio.hpp>
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>

// ---------------------------------------------------------------------------
// FramePackage：携带元数据的单帧
// ---------------------------------------------------------------------------
struct FramePackage
{
    quint64 timestamp;   // 微秒级时间戳（相对启动时刻）
    int     width;
    int     height;
    int     frameIdx;   // 帧序号
    QByteArray jpegData;// JPEG 压缩后的数据
};

// ---------------------------------------------------------------------------
// VideoCapturer
// ---------------------------------------------------------------------------
class VideoCapturer : public QObject
{
    Q_OBJECT

public:
    explicit VideoCapturer(QObject* parent = nullptr);
    ~VideoCapturer();

    // 配置
    void setDevice(int deviceId);             // 设备编号（默认 0 → /dev/video0）
    void setResolution(int width, int height);
    void setTargetFPS(int fps);

    // 生命周期
    bool start();   // 启动采集线程
    void stop();    // 停止采集

    // 状态查询
    bool isRunning() const { return m_running; }
    int currentFPS() const { return m_currentFPS; }

signals:
    // 每当一帧完成 JPEG 编码后发出（主线程）
    void frameReady(const FramePackage& frame);

    // 错误信号
    void errorOccurred(const QString& msg);
    void statusChanged(const QString& msg);

private:
    void captureLoop();   // 采集线程主循环
    cv::VideoCapture m_cap;
    QThread* m_thread = nullptr;

    QMutex m_mutex;
    bool   m_running = false;

    // 配置参数
    int    m_deviceId    = 0;
    int    m_width       = 640;
    int    m_height      = 480;
    int    m_targetFPS   = 30;

    // 统计
    int    m_currentFPS  = 0;
    int    m_frameIdx    = 0;
    qint64 m_startMs     = 0;   // 启动时刻（ms）

    // JPEG 编码质量参数
    std::vector<int> m_jpegParams = {
        cv::IMWRITE_JPEG_QUALITY, 85
    };

    // OpenCV Mat 缓冲区（避免每次分配）
    cv::Mat m_frame;
};
