#include <QCoreApplication>
#include <QDebug>
#include <csignal>
#include "videocapturer.h"
#include "wsvideoserver.h"

static WsVideoServer* g_server = nullptr;
static void onSignal(int) {
    qDebug() << "\n[Main] 收到退出信号...";
    if (g_server) g_server->stopCapture();
    QCoreApplication::quit();
}

int main(int argc, char* argv[])
{
    QCoreApplication app(argc, argv);
    qDebug() << "====================================";
    qDebug() << "  Video Monitor (WebSocket MJPEG)";
    qDebug() << "====================================";

    std::signal(SIGINT, onSignal);
    std::signal(SIGTERM, onSignal);

    WsVideoServer server;
    g_server = &server;

    quint16 wsPort = 8080;
    if (!server.listen(wsPort)) return 1;

    int deviceId = 0;
    int width    = 640;
    int height   = 480;
    int fps      = 25;

    // 简单命令行参数
    QStringList args = app.arguments();
    for (int i = 1; i < args.size(); ++i) {
        if (args[i] == "-d" && i+1 < args.size())
            deviceId = args[++i].toInt();
        else if (args[i] == "-w" && i+1 < args.size())
            width = args[++i].toInt();
        else if (args[i] == "-h" && i+1 < args.size())
            height = args[++i].toInt();
        else if (args[i] == "-f" && i+1 < args.size())
            fps = args[++i].toInt();
        else if (args[i] == "-p" && i+1 < args.size())
            wsPort = args[++i].toUShort();
    }

    qDebug() << "[Main] 摄像头设备:" << deviceId;
    qDebug() << "[Main] 分辨率:" << width << "x" << height;
    qDebug() << "[Main] 帧率:" << fps;
    qDebug() << "[Main] WebSocket 端口:" << wsPort;

    if (!server.startCapture(deviceId, width, height, fps)) {
        qCritical() << "[Main] 启动摄像头失败，退出";
        return 1;
    }

    qDebug() << "[Main] 系统运行中，浏览器打开 ws://<IP>:8080";

    int ret = app.exec();
    server.stopCapture();
    qDebug() << "[Main] 退出";
    return ret;
}
