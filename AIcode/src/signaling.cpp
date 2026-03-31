// ====================================================================
//  SignalingServer — WebSocket 信令 + WebRTC Peer 管理
// ====================================================================

#include "signaling.h"
#include "videocapturer.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QDateTime>
#include <QDebug>
#include <QUuid>

// ---------------------------------------------------------------------------
// PeerConnection 实现
// ---------------------------------------------------------------------------
PeerConnection::PeerConnection(bool isOfferSide, QObject* parent)
    : QObject(parent), m_isOffer(isOfferSide)
{
    // STUN 服务器（公共）
    m_config.iceServers.push_back(
        rtc::IceServer{"stun:stun.l.google.com:19302"}
    );
    m_config.iceServers.push_back(
        rtc::IceServer{"stun:stun1.l.google.com:19302"}
    );
}

PeerConnection::~PeerConnection()
{
    if (m_dc) m_dc->close();
    if (m_pc) m_pc->close();
}

// ---------------------------------------------------------------------------
// PeerConnection::setSocket — 关联 WebSocket 用于信令通信
// ---------------------------------------------------------------------------
void PeerConnection::setSocket(QWebSocket* sock)
{
    m_socket = sock;
    connect(sock, &QWebSocket::textMessageReceived,
            this, &PeerConnection::onWebSocketTextMessage);
    connect(sock, &QWebSocket::binaryMessageReceived,
            this, &PeerConnection::onWebSocketBinaryMessage);
    connect(sock, &QWebSocket::errorOccurred,
            this, &PeerConnection::onWebSocketError);
    connect(sock, &QWebSocket::disconnected,
            this, &PeerConnection::onWebSocketDisconnected);
}

// ---------------------------------------------------------------------------
// PeerConnection::onServerMessage — 处理从 WebSocket 收到的信令消息
// ---------------------------------------------------------------------------
void PeerConnection::onServerMessage(const QByteArray& raw)
{
    QJsonParseError err;
    QJsonDocument doc = QJsonDocument::fromJson(raw, &err);
    if (err.error != QJsonParseError::NoError) {
        qWarning() << "[Peer] JSON 解析错误:" << err.errorString();
        return;
    }
    QJsonObject msg = doc.object();
    QString type = msg["type"].toString();

    qDebug() << "[Peer] 收到信令消息 type=" << type;

    if (type == QLatin1String("offer")) {
        QString sdp = msg["sdp"].toString();
        if (sdp.isEmpty()) return;
        // 创建 Answer
        m_pc = std::make_shared<rtc::PeerConnection>(m_config);
        setupDataChannel();

        m_pc->onLocalDescription([this](rtc::Description desc) {
            QJsonObject resp;
            resp["type"] = desc.type() == rtc::Description::Type::Answer
                               ? QString("answer") : QString("pranswer");
            resp["sdp"]  = QString::fromLatin1(desc.generateSdp());
            sendWebSocketMessage(QJsonDocument(resp).toJson(QJsonDocument::Compact));
        });

        m_pc->onLocalCandidate([this](rtc::Candidate cand) {
            QJsonObject obj;
            obj["type"]     = "candidate";
            obj["candidate"] = QString::fromLatin1(cand.generateCandidate());
            sendWebSocketMessage(QJsonDocument(obj).toJson(QJsonDocument::Compact));
        });

        m_pc->setRemoteDescription(rtc::Description(
            sdp.toStdString(), "application"
        ));

    } else if (type == QLatin1String("answer")) {
        QString sdp = msg["sdp"].toString();
        if (m_pc && !sdp.isEmpty()) {
            m_pc->setRemoteDescription(rtc::Description(
                sdp.toStdString(), "application"
            ));
        }
    } else if (type == QLatin1String("candidate")) {
        QString cand = msg["candidate"].toString();
        if (m_pc && !cand.isEmpty()) {
            m_pc->addRemoteCandidate(rtc::Candidate(cand.toStdString()));
        }
    }
}

// ---------------------------------------------------------------------------
// PeerConnection::setupDataChannel — 建立 DataChannel 回调
// ---------------------------------------------------------------------------
void PeerConnection::setupDataChannel()
{
    if (!m_pc) return;

    // Offer 方负责创建 DataChannel，Answer 方在 onDataChannel 回调获取
    if (m_isOffer) {
        m_dc = m_pc->createDataChannel("video", rtc::Reliability());
        if (m_dc) {
            m_dc->onOpen([this]() {
                qDebug() << "[Peer] DataChannel 已打开（发起方）";
                m_connected = true;
                emit dataChannelReady();
            });
            m_dc->onClosed([this]() {
                qDebug() << "[Peer] DataChannel 已关闭";
                m_connected = false;
            });
        }
    }

    // Answer 方接受 DataChannel
    m_pc->onDataChannel([this](std::shared_ptr<rtc::DataChannel> dc) {
        qDebug() << "[Peer] 收到 DataChannel（接受方）";
        m_dc = dc;
        dc->onOpen([this]() {
            qDebug() << "[Peer] DataChannel 已打开（接受方）";
            m_connected = true;
            emit dataChannelReady();
        });
        dc->onClosed([this]() {
            qDebug() << "[Peer] DataChannel 已关闭";
            m_connected = false;
        });
    });

    // ICE 状态
    m_pc->onStateChange([this](rtc::PeerConnection::State state) {
        qDebug() << "[Peer] PC 状态:" << static_cast<int>(state);
        if (state == rtc::PeerConnection::State::Failed) {
            emit errorOccurred("ICE 连接失败");
        }
    });
}

// ---------------------------------------------------------------------------
// PeerConnection::sendFrame — 通过 DataChannel 发送 JPEG 帧
// ---------------------------------------------------------------------------
void PeerConnection::sendFrame(const QByteArray& jpegData)
{
    if (!m_dc || m_dc->state() != rtc::DataChannel::State::Open) return;

    // 使用 binary message，浏览器直接可用
    rtc::Message msg;
    msg.type = rtc::Message::Binary;
    msg.setPayload(reinterpret_cast<const std::byte*>(jpegData.constData()),
                   jpegData.size());
    m_dc->send(msg);
}

// ---------------------------------------------------------------------------
// PeerConnection::sendWebSocketMessage — 通过 WebSocket 发送信令
// ---------------------------------------------------------------------------
void PeerConnection::sendWebSocketMessage(const QByteArray& data)
{
    if (m_socket && m_socket->isValid()) {
        m_socket->sendBinaryMessage(data);
    }
}

// ---------------------------------------------------------------------------
// WebSocket 槽函数
// ---------------------------------------------------------------------------
void PeerConnection::onWebSocketTextMessage(const QString& msg)
{
    onServerMessage(msg.toLatin1());
}

void PeerConnection::onWebSocketBinaryMessage(const QByteArray& msg)
{
    onServerMessage(msg);
}

void PeerConnection::onWebSocketError(QWebSocket::QWebSocketError err)
{
    Q_UNUSED(err)
    qWarning() << "[Peer] WebSocket 错误:" << err;
}

void PeerConnection::onWebSocketDisconnected()
{
    emit disconnected();
    m_connected = false;
}

// ---------------------------------------------------------------------------
// SignalingServer 实现
// ---------------------------------------------------------------------------
SignalingServer::SignalingServer(QObject* parent)
    : QObject(parent)
{
    m_server = new QWebSocketServer(
        QStringLiteral("WebRTC Signaling Server"),
        QWebSocketServer::NonSecureMode,
        this
    );
    connect(m_server, &QWebSocketServer::newConnection,
            this, &SignalingServer::onNewConnection);
}

SignalingServer::~SignalingServer()
{
    for (auto* conn : m_conns) delete conn;
    m_server->close();
}

bool SignalingServer::listen(QHostAddress address, quint16 port)
{
    return m_server->listen(address, port);
}

// ---------------------------------------------------------------------------
// SignalingServer::onNewConnection — 浏览器接入，创建 PeerConnection
// ---------------------------------------------------------------------------
void SignalingServer::onNewConnection()
{
    QWebSocket* socket = m_server->nextPendingConnection();
    if (!socket) return;

    QString peerId = QUuid::createUuid().toString();
    m_peerCounter++;

    // 默认当 Offer 方（浏览器发起）
    PeerConnection* conn = new PeerConnection(/*isOffer=*/ true, this);
    conn->setSocket(socket);

    connect(conn, &PeerConnection::dataChannelReady, this,
            [this, peerId]() { onPeerDataChannelReady(peerId); });
    connect(conn, &PeerConnection::disconnected, this,
            [this, peerId]() { onPeerDisconnected(peerId); });
    connect(conn, &PeerConnection::errorOccurred, this,
            [this, peerId](const QString& e) {
                qWarning() << "[Signaling]" << peerId << "错误:" << e;
            });

    m_peers[socket]  = peerId;
    m_conns[peerId]  = conn;

    qDebug() << "[Signaling] 新客户端连接:" << peerId
             << "（共" << m_peerCounter << "个）";

    emit clientConnected(peerId);
    emit peerCountChanged(m_conns.size());
}

// ---------------------------------------------------------------------------
// SignalingServer::broadcastFrame — 广播 JPEG 帧给所有已就绪的 peer
// ---------------------------------------------------------------------------
void SignalingServer::broadcastFrame(const FramePackage& frame)
{
    broadcastFrameData(frame.jpegData);
}

void SignalingServer::broadcastFrameData(const QByteArray& jpegData)
{
    for (PeerConnection* conn : m_conns) {
        if (m_readyPeers.contains(m_peers.key(conn))) {
            conn->sendFrame(jpegData);
        }
    }
}

// ---------------------------------------------------------------------------
// DataChannel 就绪
// ---------------------------------------------------------------------------
void SignalingServer::onPeerDataChannelReady(const QString& peerId)
{
    m_readyPeers.insert(peerId);
    qDebug() << "[Signaling] Peer DataChannel 就绪:" << peerId
             << "（已就绪:" << m_readyPeers.size() << "个）";
}

// ---------------------------------------------------------------------------
// Peer 断开
// ---------------------------------------------------------------------------
void SignalingServer::onPeerDisconnected(const QString& peerId)
{
    // 找到 socket
    QWebSocket* sock = nullptr;
    for (auto it = m_peers.begin(); it != m_peers.end(); ++it) {
        if (it.value() == peerId) {
            sock = it.key();
            break;
        }
    }
    if (sock) {
        sock->deleteLater();
        m_peers.remove(sock);
    }

    PeerConnection* conn = m_conns.take(peerId);
    if (conn) delete conn;
    m_readyPeers.remove(peerId);

    qDebug() << "[Signaling] Peer 断开:" << peerId
             << "（剩余:" << m_conns.size() << "个）";
    emit peerCountChanged(m_conns.size());
    emit clientDisconnected(peerId);
}
