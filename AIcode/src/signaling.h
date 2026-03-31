// ====================================================================
//  SignalingServer — WebSocket 信令服务器 + WebRTC Peer 连接管理
//  使用 libdatachannel 处理媒体通道（基于 SCTP/DTLS/UDP）
// ====================================================================

#pragma once

#include <QObject>
#include <QWebSocketServer>
#include <QWebSocket>
#include <QSet>
#include <QMap>

#include <rtc/rtc.hpp>

// ---------------------------------------------------------------------------
// PeerConnection：管理一个远端浏览器的 WebRTC 连接
// ---------------------------------------------------------------------------
class PeerConnection : public QObject
{
    Q_OBJECT
public:
    PeerConnection(bool isOfferSide, QObject* parent = nullptr);
    ~PeerConnection() override;

    // 对端 WebSocket（发送 SDP / ICE 用）
    void setSocket(QWebSocket* sock);

    // 信令入口（收到信令数据时调用）
    void onServerMessage(const QByteArray& data);

    // 发送二进制帧数据（VideoCapturer → PeerConnection → 浏览器）
    void sendFrame(const QByteArray& jpegData);

    bool isConnected() const { return m_connected; }

signals:
    void connected();
    void disconnected();
    void errorOccurred(const QString& msg);
    // DataChannel 就绪，可以开始传输视频帧
    void dataChannelReady();

private slots:
    void onWebSocketTextMessage(const QString& msg);
    void onWebSocketBinaryMessage(const QByteArray& msg);
    void onWebSocketError(QWebSocket::QWebSocketError err);
    void onWebSocketDisconnected();

private:
    void setupDataChannel();
    void sendWebSocketMessage(const QByteArray& data);

    QWebSocket*        m_socket  = nullptr;
    bool               m_isOffer = false;
    bool               m_connected = false;

    // libdatachannel
    std::shared_ptr<rtc::PeerConnection> m_pc;
    std::shared_ptr<rtc::DataChannel>    m_dc;
    rtc::Configuration                    m_config;
};

// ---------------------------------------------------------------------------
// SignalingServer — WebSocket 服务器，维护多个 PeerConnection
// ---------------------------------------------------------------------------
class SignalingServer : public QObject
{
    Q_OBJECT
public:
    explicit SignalingServer(QObject* parent = nullptr);
    ~SignalingServer() override;

    // 继承 QWebSocketServer::listen
    bool listen(QHostAddress address, quint16 port);

signals:
    // 有客户端连接/断开
    void clientConnected(const QString& id);
    void clientDisconnected(const QString& id);

    // 统计
    void peerCountChanged(int count);

public slots:
    // 从 VideoCapturer 接收帧，广播给所有已连接 peer
    void broadcastFrame(const struct FramePackage& frame);

private slots:
    void onNewConnection();
    void onPeerDataChannelReady(const QString& peerId);
    void onPeerDisconnected(const QString& peerId);

private:
    void broadcastFrameData(const QByteArray& jpegData);

    QWebSocketServer*                          m_server    = nullptr;
    QMap<QWebSocket*, QString>                 m_peers;    // socket → peerId
    QMap<QString, PeerConnection*>             m_conns;    // peerId → PeerConnection
    QSet<QString>                              m_readyPeers; // DataChannel 已就绪
    int                                        m_peerCounter = 0;
};
