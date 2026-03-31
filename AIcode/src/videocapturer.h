#pragma once
#include <QObject>
#include <QThread>
#include <QMutex>
#include <opencv2/videoio.hpp>

struct FramePackage {
    QByteArray jpegData;
    int width  = 0;
    int height = 0;
    int index  = 0;
};

class VideoCapturer : public QObject
{
    Q_OBJECT
public:
    explicit VideoCapturer(QObject* parent = nullptr);
    ~VideoCapturer();

    void setDevice(int id)               { m_deviceId = id; }
    void setResolution(int w, int h)     { m_width = w; m_height = h; }
    void setTargetFPS(int fps)           { m_fps = fps; }
    void setJpegQuality(int q)           { QMutexLocker l(&m_mutex); m_quality = q; }

    bool start();
    void stop();

signals:
    void frameReady(const FramePackage& frame);
    void error(const QString& msg);

private:
    void captureLoop();

    QThread*         m_thread   = nullptr;
    cv::VideoCapture m_cap;
    QMutex           m_mutex;

    bool m_running  = false;
    int  m_deviceId = 0;
    int  m_width    = 640;
    int  m_height   = 480;
    int  m_fps      = 25;
    int  m_quality  = 80;
    int  m_index    = 0;
};
