// ====================================================================
//  WebRTC Video Monitor — Qt 主程序入口
//  功能：启动 Qt Widgets GUI + OpenCV 采集 + WebRTC 信令 + HTTP 服务器
// ====================================================================

#include <QApplication>
#include <QCoreApplication>
#include <QCommandLineParser>
#include <QDebug>

#include "videocapturer.h"
#include "websocketserver.h"
#include "signaling.h"

#include <opencv2/opencv.hpp>

#include <thread>
#include <csignal>

// ---------------------------------------------------------------------------
// 全局指针，用于信号处理
// ---------------------------------------------------------------------------
static VideoCapturer* g_capturer = nullptr;

// ---------------------------------------------------------------------------
// SIGINT / SIGTERM 处理，避免退出时崩溃
// ---------------------------------------------------------------------------
void signalHandler(int)
{
    qDebug() << "[Main] Caught signal, shutting down...";
    if (g_capturer) g_capturer->stop();
    QCoreApplication::quit();
}

// ---------------------------------------------------------------------------
// 简易 HTTP 服务器：提供前端 HTML / JS / CSS
// ---------------------------------------------------------------------------
#include <QTcpServer>
#include <QTcpSocket>
#include <QFile>

class HttpServer : public QObject
{
    Q_OBJECT
public:
    explicit HttpServer(quint16 port, QObject* parent = nullptr)
        : QObject(parent), m_server(new QTcpServer(this))
    {
        // 尝试绑定端口，不行则自动换端口
        for (quint16 p = port; p < port + 20; ++p) {
            if (m_server->listen(QHostAddress::Any, p)) {
                qDebug() << "[HttpServer] Listening on" << p;
                break;
            }
        }
        connect(m_server, &QTcpServer::newConnection,
                this, &HttpServer::onNewConnection);
    }

private slots:
    void onNewConnection()
    {
        QTcpSocket* sock = m_server->nextPendingConnection();
        connect(sock, &QTcpSocket::readyRead, this, [sock, this]() {
            QByteArray req = sock->readAll();
            QString path = QString::fromLatin1(req).split(' ')[1];

            // 简单路由
            if (path == "/" || path == "/index.html")
                serveFile(sock, ":/web/index.html", "text/html");
            else if (path == "/style.css")
                serveFile(sock, ":/web/style.css", "text/css");
            else if (path == "/client.js")
                serveFile(sock, ":/web/client.js", "application/javascript");
            else
                send404(sock);
        });
        connect(sock, &QTcpSocket::disconnected, sock, &QTcpSocket::deleteLater);
    }

private:
    void serveFile(QTcpSocket* sock, const QString& resPath, const QString& mime)
    {
        QFile f(resPath);
        if (!f.open(QIODevice::ReadOnly)) {
            send404(sock);
            return;
        }
        QByteArray data = f.readAll();
        QString resp = QString(
            "HTTP/1.1 200 OK\r\n"
            "Content-Type: %1\r\n"
            "Content-Length: %2\r\n"
            "Connection: close\r\n"
            "\r\n"
        ).arg(mime).arg(data.size());
        sock->write(resp.toLatin1());
        sock->write(data);
        sock->flush();
        sock->close();
    }

    void send404(QTcpSocket* sock)
    {
        const char* body = "<h1>404 Not Found</h1>";
        QString resp = QString(
            "HTTP/1.1 404 OK\r\n"
            "Content-Type: text/html\r\n"
            "Content-Length: %1\r\n"
            "Connection: close\r\n"
            "\r\n%2"
        ).arg(strlen(body)).arg(body);
        sock->write(resp.toLatin1());
        sock->close();
    }

    QTcpServer* m_server;
};

// ---------------------------------------------------------------------------
// 主函数
// ---------------------------------------------------------------------------
int main(int argc, char* argv[])
{
    qDebug() << "============================================";
    qDebug() << "  WebRTC Video Monitor 启动中...";
    qDebug() << "============================================";

    // ── 命令行参数 ──────────────────────────────────────────────────────────
    QCoreApplication::setApplicationName("WebRTC Video Monitor");
    QCoreApplication::setApplicationVersion("1.0");

    QCommandLineParser parser;
    parser.setApplicationDescription("实时视频监控系统（WebRTC + Qt + OpenCV）");
    parser.addHelpOption();
    parser.addVersionOption();

    QCommandLineOption deviceOpt(
        {"d", "device"}, "摄像头设备编号 (default: 0)",
        "device", "0"
    );
    QCommandLineOption wsPortOpt(
        {"p", "wsport"}, "WebSocket 信令端口 (default: 8080)",
        "port", "8080"
    );
    QCommandLineOption httpPortOpt(
        {"H", "httpport"}, "HTTP 页面服务端口 (default: 8088)",
        "port", "8088"
    );
    QCommandLineOption widthOpt(
        {"W", "width"}, "视频分辨率宽度 (default: 640)",
        "width", "640"
    );
    QCommandLineOption heightOpt(
        {"h", "height"}, "视频分辨率高度 (default: 480)",
        "height", "480"
    );
    QCommandLineOption fpsOpt(
        {"f", "fps"}, "帧率上限 (default: 30)",
        "fps", "30"
    );

    parser.addOption(deviceOpt);
    parser.addOption(wsPortOpt);
    parser.addOption(httpPortOpt);
    parser.addOption(widthOpt);
    parser.addOption(heightOpt);
    parser.addOption(fpsOpt);
    parser.process(QCoreApplication::arguments());

    int deviceId   = parser.value(deviceOpt).toInt();
    quint16 wsPort = parser.value(wsPortOpt).toUShort();
    quint16 httpPort = parser.value(httpPortOpt).toUShort();
    int frameW     = parser.value(widthOpt).toInt();
    int frameH     = parser.value(heightOpt).toInt();
    int targetFPS  = parser.value(fpsOpt).toInt();

    qDebug() << "[Main] 配置:";
    qDebug() << "  设备 ID   :" << deviceId;
    qDebug() << "  分辨率    :" << frameW << "x" << frameH;
    qDebug() << "  目标帧率  :" << targetFPS;
    qDebug() << "  WebSocket :" << wsPort;
    qDebug() << "  HTTP      :" << httpPort;

    // ── Qt 应用（无 GUI 窗口，使用纯后台模式） ───────────────────────────────
    // 如需桌面窗口，换用 QApplication
    QCoreApplication app(argc, argv);

    // ── 全局信号处理 ─────────────────────────────────────────────────────────
    std::signal(SIGINT,  signalHandler);
    std::signal(SIGTERM, signalHandler);

    // ── 视频采集器（OpenCV） ─────────────────────────────────────────────────
    VideoCapturer capturer;
    capturer.setDevice(deviceId);
    capturer.setResolution(frameW, frameH);
    capturer.setTargetFPS(targetFPS);
    g_capturer = &capturer;

    // ── WebRTC 信令服务器（WebSocket） ──────────────────────────────────────
    SignalingServer signaling;
    signaling.listen(QHostAddress::Any, wsPort);
    qDebug() << "[Main] 信令服务器监听" << wsPort;

    // ── 将采集器帧连接到信令服务器（推送给各 peer）──────────────────────────
    QObject::connect(&capturer, &VideoCapturer::frameReady,
                     &signaling, &SignalingServer::broadcastFrame);

    // ── HTTP 服务器（提供前端页面）─────────────────────────────────────────
    HttpServer httpServer(httpPort);

    // ── 启动视频采集 ─────────────────────────────────────────────────────────
    if (!capturer.start()) {
        qCritical() << "[Main] 致命错误: 无法启动摄像头，程序退出。";
        return 1;
    }

    qDebug() << "[Main] 系统运行中，按 Ctrl+C 退出...";

    // ── 进入事件循环 ─────────────────────────────────────────────────────────
    int ret = app.exec();

    qDebug() << "[Main] 关闭视频采集...";
    capturer.stop();
    qDebug() << "[Main] 退出，代码:" << ret;
    return ret;
}

#include "main.moc"
