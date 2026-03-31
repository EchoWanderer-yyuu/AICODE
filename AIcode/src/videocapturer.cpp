#include "videocapturer.h"
#include <QDebug>
#include <QDateTime>
#include <opencv2/imgproc.hpp>
#include <opencv2/imgcodecs.hpp>

VideoCapturer::VideoCapturer(QObject* parent) : QObject(parent) {}

VideoCapturer::~VideoCapturer() { stop(); }

bool VideoCapturer::start()
{
    // 尝试 V4L2，失败则用默认后端
    m_cap.open(m_deviceId, cv::CAP_V4L2);
    if (!m_cap.isOpened()) m_cap.open(m_deviceId);
    if (!m_cap.isOpened()) {
        emit error(QString("无法打开摄像头 /dev/video%1").arg(m_deviceId));
        return false;
    }

    m_cap.set(cv::CAP_PROP_FRAME_WIDTH,  m_width);
    m_cap.set(cv::CAP_PROP_FRAME_HEIGHT, m_height);
    m_cap.set(cv::CAP_PROP_FPS,          m_fps);
    m_cap.set(cv::CAP_PROP_FOURCC, cv::VideoWriter::fourcc('M','J','P','G'));

    m_width  = (int)m_cap.get(cv::CAP_PROP_FRAME_WIDTH);
    m_height = (int)m_cap.get(cv::CAP_PROP_FRAME_HEIGHT);

    qDebug() << "[Capturer] 已打开摄像头" << m_width << "x" << m_height;

    m_running = true;
    m_thread  = QThread::create([this]{ captureLoop(); });
    m_thread->setObjectName("CaptureThread");
    m_thread->start();
    return true;
}

void VideoCapturer::stop()
{
    { QMutexLocker l(&m_mutex); m_running = false; }
    if (m_thread) {
        m_thread->wait(3000);
        m_thread->deleteLater();
        m_thread = nullptr;
    }
    m_cap.release();
}

void VideoCapturer::captureLoop()
{
    cv::Mat frame;
    const int intervalMs = 1000 / m_fps;
    qint64 lastTime = 0;
    int fpsCount = 0;
    qint64 fpsTimer = QDateTime::currentMSecsSinceEpoch();

    while (true) {
        { QMutexLocker l(&m_mutex); if (!m_running) break; }

        if (!m_cap.read(frame) || frame.empty()) {
            QThread::msleep(5);
            continue;
        }

        // 限帧
        qint64 now = QDateTime::currentMSecsSinceEpoch();
        if (now - lastTime < intervalMs) continue;
        lastTime = now;

        // FPS 统计
        if (++fpsCount % 30 == 0) {
            qDebug() << "[Capturer] FPS ~"
                     << (30000.0 / (now - fpsTimer + 1));
            fpsTimer = now;
        }

        // JPEG 编码
        int q;
        { QMutexLocker l(&m_mutex); q = m_quality; }
        std::vector<uchar> buf;
        cv::imencode(".jpg", frame, buf, {cv::IMWRITE_JPEG_QUALITY, q});

        FramePackage pkg;
        pkg.jpegData = QByteArray(
            reinterpret_cast<const char*>(buf.data()), (int)buf.size());
        pkg.width  = m_width;
        pkg.height = m_height;
        pkg.index  = m_index++;

        emit frameReady(pkg);
    }
    qDebug() << "[Capturer] 线程退出";
}
