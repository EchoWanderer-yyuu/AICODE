// ====================================================================
//  VideoCapturer 实现
// ====================================================================

#include "videocapturer.h"
#include <QDateTime>
#include <QDebug>
#include <QThread>
#include <QWaitCondition>

#include <opencv2/opencv.hpp>

// ---------------------------------------------------------------------------
// 构造 / 析构
// ---------------------------------------------------------------------------
VideoCapturer::VideoCapturer(QObject* parent)
    : QObject(parent)
{}

VideoCapturer::~VideoCapturer()
{
    stop();
}

// ---------------------------------------------------------------------------
// 配置
// ---------------------------------------------------------------------------
void VideoCapturer::setDevice(int deviceId)
{
    QMutexLocker locker(&m_mutex);
    m_deviceId = deviceId;
}

void VideoCapturer::setResolution(int width, int height)
{
    QMutexLocker locker(&m_mutex);
    m_width  = width;
    m_height = height;
}

void VideoCapturer::setTargetFPS(int fps)
{
    QMutexLocker locker(&m_mutex);
    m_targetFPS = fps > 0 ? fps : 30;
}

// ---------------------------------------------------------------------------
// 启动采集
// ---------------------------------------------------------------------------
bool VideoCapturer::start()
{
    QMutexLocker locker(&m_mutex);

    if (m_running) {
        qWarning() << "[Capturer] 已经运行中";
        return true;
    }

    // 尝试打开摄像头
    bool ok = m_cap.open(m_deviceId, cv::CAP_V4L2);   // Linux V4L2
    if (!ok) {
        // Windows 或未找到 V4L2 时降级
        qWarning() << "[Capturer] V4L2 打开失败，尝试默认后端...";
        m_cap.release();
        ok = m_cap.open(m_deviceId);
    }

    if (!ok || !m_cap.isOpened()) {
        // 尝试 DShow (Windows) 或任何可用后端
        m_cap.release();
        m_cap.open(m_deviceId + cv::CAP_ANY);
        if (!m_cap.isOpened()) {
            emit errorOccurred(QString("无法打开摄像头设备 %1").arg(m_deviceId));
            return false;
        }
    }

    // 设置分辨率
    m_cap.set(cv::CAP_PROP_FRAME_WIDTH,  m_width);
    m_cap.set(cv::CAP_PROP_FRAME_HEIGHT, m_height);
    m_cap.set(cv::CAP_PROP_FPS,          m_targetFPS);
    // MJPEG 格式（大幅降低 CPU 占用）
    m_cap.set(cv::CAP_PROP_FOURCC,
              cv::VideoWriter::fourcc('M', 'J', 'P', 'G'));

    // 读取实际值
    m_width  = static_cast<int>(m_cap.get(cv::CAP_PROP_FRAME_WIDTH));
    m_height = static_cast<int>(m_cap.get(cv::CAP_PROP_FRAME_HEIGHT));

    qDebug() << "[Capturer] 摄像头已打开:"
             << m_width << "x" << m_height
             << "@" << m_cap.get(cv::CAP_PROP_FPS) << "fps";

    m_running  = true;
    m_frameIdx = 0;
    m_startMs  = QDateTime::currentMSecsSinceEpoch();

    // 启动采集线程
    m_thread = QThread::create([this]() { captureLoop(); });
    m_thread->setObjectName("VideoCaptureThread");
    m_thread->start();

    emit statusChanged(QString("摄像头运行中 %1x%2 @%3fps")
                           .arg(m_width).arg(m_height).arg(m_targetFPS));
    return true;
}

// ---------------------------------------------------------------------------
// 停止采集
// ---------------------------------------------------------------------------
void VideoCapturer::stop()
{
    {
        QMutexLocker locker(&m_mutex);
        if (!m_running) return;
        m_running = false;
    }

    qDebug() << "[Capturer] 停止采集线程...";
    if (m_thread) {
        m_thread->quit();
        if (!m_thread->wait(3000)) {
            qWarning() << "[Capturer] 线程未能在 3s 内退出，强行终止";
            m_thread->terminate();
            m_thread->wait();
        }
        m_thread->deleteLater();
        m_thread = nullptr;
    }

    QMutexLocker locker(&m_mutex);
    m_cap.release();
    qDebug() << "[Capturer] 已停止";
}

// ---------------------------------------------------------------------------
// 采集线程主循环（工作线程，非主线程）
// ---------------------------------------------------------------------------
void VideoCapturer::captureLoop()
{
    qDebug() << "[Capturer] 采集线程开始";

    cv::Mat frame;
    int fpsCounter = 0;
    qint64 fpsTimerStart = QDateTime::currentMSecsSinceEpoch();
    qint64 lastEmit = 0;

    // 帧间隔（ms）
    const int frameIntervalMs = qRound(1000.0 / m_targetFPS);

    while (true) {
        {
            QMutexLocker locker(&m_mutex);
            if (!m_running) break;
        }

        // ── 读取帧 ──────────────────────────────────────────────────────────
        if (!m_cap.read(frame) || frame.empty()) {
            QThread::msleep(10);
            continue;
        }

        // ── FPS 统计 ─────────────────────────────────────────────────────────
        ++fpsCounter;
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - fpsTimerStart >= 1000) {
            {
                QMutexLocker locker(&m_mutex);
                m_currentFPS = fpsCounter;
            }
            qDebug() << "[Capturer] 实际 FPS:" << fpsCounter;
            fpsCounter = 0;
            fpsTimerStart = now;
        }

        // ── 限帧（避免发送过快）──────────────────────────────────────────────
        if (now - lastEmit < frameIntervalMs)
            continue;
        lastEmit = now;

        // ── JPEG 编码（在工作线程完成，减少主线程压力）───────────────────────
        std::vector<uchar> jpegBuf;
        std::vector<int> params = { cv::IMWRITE_JPEG_QUALITY, 85 };
        bool encoded = cv::imencode(".jpg", frame, jpegBuf, params);

        if (!encoded || jpegBuf.empty()) {
            qWarning() << "[Capturer] JPEG 编码失败";
            continue;
        }

        // ── 打包并发射信号（复制数据，确保线程安全）──────────────────────────
        FramePackage pkg;
        {
            QMutexLocker locker(&m_mutex);
            pkg.timestamp = (now - m_startMs) * 1000; // 微秒
            pkg.width    = m_width;
            pkg.height   = m_height;
            pkg.frameIdx = m_frameIdx++;
        }
        pkg.jpegData = QByteArray(reinterpret_cast<const char*>(jpegBuf.data()),
                                   static_cast<int>(jpegBuf.size()));

        // 用 QueuedConnection 把信号切换到主线程
        emit frameReady(pkg);
    }

    qDebug() << "[Capturer] 采集线程退出";
}
