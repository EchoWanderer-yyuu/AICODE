#include "wsvideoserver.h"
#include <QDebug>

WsVideoServer::WsVideoServer(QObject* parent)
    : QObject(parent)
    , m_server(new QWebSocketServer(
        QStringLiteral("VideoMonitor"),
        QWebSocketServer::NonSecureMode, this))
{
    connect(m_server, &QWebSocketServer::newConnection,
            this, &WsVideoServer::onNewConnection);
}

WsVideoServer::~WsVideoServer()
{
    stopCapture();
    m_server->close();
    qDeleteAll(m_clients);
}

bool WsVideoServer::listen(quint16 port)
{
    if (!m_server->listen(QHostAddress::Any, port)) {
        qCritical() << "[WsServer] 端口" << port << "监听失败";
        return false;
    }
    qDebug() << "[WsServer] 监听 ws://0.0.0.0:" << port;
    return true;
}

bool WsVideoServer::startCapture(int deviceId, int w, int h, int fps)
{
    if (m_capturer) return true;
    m_capturer = new VideoCapturer(this);
    m_capturer->setDevice(deviceId);
    m_capturer->setResolution(w, h);
    m_capturer->setTargetFPS(fps);
    connect(m_capturer, &VideoCapturer::frameReady,
            this, &WsVideoServer::broadcastFrame);
    connect(m_capturer, &VideoCapturer::error,
            this, [](const QString& e){ qCritical() << e; });
    return m_capturer->start();
}

void WsVideoServer::stopCapture()
{
    if (m_capturer) {
        m_capturer->stop();
        delete m_capturer;
        m_capturer = nullptr;
    }
}

void WsVideoServer::onNewConnection()
{
    QWebSocket* ws = m_server->nextPendingConnection();
    m_clients.insert(ws);
    qDebug() << "[WsServer] 新客户端" << ws->peerAddress().toString()
             << "共" << m_clients.size() << "个";

    connect(ws, &QWebSocket::textMessageReceived,
            this, &WsVideoServer::onTextMessage);
    connect(ws, &QWebSocket::disconnected,
            this, &WsVideoServer::onDisconnected);

    emit clientConnected();
}

void WsVideoServer::onTextMessage(const QString& msg)
{
    QWebSocket* ws = qobject_cast<QWebSocket*>(sender());
    // 简单控制协议
    if (msg == "GET_INFO") {
        if (m_capturer) {
            ws->sendTextMessage(QString("{\"type\":\"info\",\"quality\":%1}")
                                .arg(80)); // TODO: 从 capturer 读取
        }
    }
}

void WsVideoServer::onDisconnected()
{
    QWebSocket* ws = qobject_cast<QWebSocket*>(sender());
    m_clients.remove(ws);
    ws->deleteLater();
    qDebug() << "[WsServer] 客户端断开，剩余" << m_clients.size();
    emit clientDisconnected();
}

void WsVideoServer::broadcastFrame(const FramePackage& frame)
{
    if (m_clients.isEmpty()) return;

    // 二进制消息直接发送 JPEG
    for (QWebSocket* ws : m_clients) {
        if (ws->state() == QAbstractSocket::ConnectedState) {
            ws->sendBinaryMessage(frame.jpegData);
        }
    }
    emit frameSent(frame.jpegData.size() * m_clients.size());
}
