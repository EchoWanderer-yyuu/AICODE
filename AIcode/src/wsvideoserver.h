#pragma once
#include <QObject>
#include <QWebSocketServer>
#include <QWebSocket>
#include <QSet>
#include "videocapturer.h"

class WsVideoServer : public QObject
{
    Q_OBJECT
public:
    explicit WsVideoServer(QObject* parent = nullptr);
    ~WsVideoServer();

    bool listen(quint16 port);
    int clientCount() const { return m_clients.size(); }

public slots:
    void broadcastFrame(const FramePackage& frame);
    void setJpegQuality(int q) { if (m_capturer) m_capturer->setJpegQuality(q); }
    bool startCapture(int deviceId = 0, int w = 640, int h = 480, int fps = 25);
    void stopCapture();

signals:
    void clientConnected();
    void clientDisconnected();
    void frameSent(int bytes);

private slots:
    void onNewConnection();
    void onTextMessage(const QString& msg);
    void onDisconnected();

private:
    QWebSocketServer* m_server = nullptr;
    QSet<QWebSocket*> m_clients;
    VideoCapturer*    m_capturer = nullptr;
};
