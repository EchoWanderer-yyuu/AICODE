/**
 * WebRTC Video Monitor — 浏览器客户端
 *
 * 连接流程：
 *  1. WebSocket 连接到信令服务器（8080）
 *  2. 浏览器创建 RTCPeerConnection（作为 Offer 方）
 *  3. 通过 WebSocket 交换 SDP / ICE 信令
 *  4. DataChannel 建立后，直接传输 JPEG 视频帧
 */

'use strict';

// ─────────────────────────────────────────────────────────────────────────────
// 全局状态
// ─────────────────────────────────────────────────────────────────────────────
const state = {
    ws:            null,
    pc:            null,
    dc:            null,
    connected:     false,
    dcReady:       false,
    startTime:     null,
    frameCount:    0,
    droppedFrames: 0,
    lastFrameIdx:  -1,
    lastTimestamp: 0,
    bytesTotal:    0,
    fpsSamples:    [],
};

// ─────────────────────────────────────────────────────────────────────────────
// DOM 引用
// ─────────────────────────────────────────────────────────────────────────────
const $ = id => document.getElementById(id);
const dom = {
    connStatus:   $('conn-status'),
    fpsDisplay:   $('fps-display'),
    resDisplay:   $('resolution-display'),
    bitrateDisp:  $('bitrate-display'),
    serverUrl:    $('server-url'),
    jpegQuality:  $('jpeg-quality'),
    btnConnect:   $('btn-connect'),
    btnDc:        $('btn-disconnect'),
    btnFullscreen:$('btn-fullscreen'),
    btnScreenshot:$('btn-screenshot'),
    videoCanvas:  $('video-canvas'),
    overlay:      $('overlay'),
    loading:      $('loading'),
    statsPanel:   $('stats-panel'),
    statFrames:   $('stat-frames'),
    statDropped:  $('stat-dropped'),
    statLatency:  $('stat-latency'),
    statBitrate:  $('stat-bitrate'),
    statTotal:    $('stat-total'),
    statDuration: $('stat-duration'),
    logContent:   $('log-content'),
};

// ─────────────────────────────────────────────────────────────────────────────
// 日志
// ─────────────────────────────────────────────────────────────────────────────
function log(msg, level = 'info') {
    const now = new Date().toLocaleTimeString('zh-CN', { hour12: false });
    const entry = document.createElement('div');
    entry.className = `log-entry log-${level}`;
    entry.innerHTML = `<span class="log-time">[${now}]</span><span>${escHtml(msg)}</span>`;
    dom.logContent.appendChild(entry);
    dom.logContent.scrollTop = dom.logContent.scrollHeight;
    console.log(`[${level}]`, msg);
}

function escHtml(s) {
    return String(s)
        .replace(/&/g,'&amp;')
        .replace(/</g,'&lt;')
        .replace(/>/g,'&gt;');
}

// ─────────────────────────────────────────────────────────────────────────────
// UI 状态更新
// ─────────────────────────────────────────────────────────────────────────────
function setStatus(text, cls) {
    dom.connStatus.textContent = text;
    dom.connStatus.className = `badge badge-${cls}`;
}

function setLoading(on) {
    dom.loading.style.display = on ? 'flex' : 'none';
}

function setConnected(on) {
    dom.btnConnect.disabled   =  on;
    dom.btnDc.disabled        = !on;
    dom.btnFullscreen.disabled= !on;
    dom.btnScreenshot.disabled= !on;
}

// ─────────────────────────────────────────────────────────────────────────────
// RTCPeerConnection — STUN 配置
// ─────────────────────────────────────────────────────────────────────────────
const rtcConfig = {
    iceServers: [
        { urls: 'stun:stun.l.google.com:19302' },
        { urls: 'stun:stun1.l.google.com:19302' },
    ],
};

// ─────────────────────────────────────────────────────────────────────────────
// WebSocket 连接
// ─────────────────────────────────────────────────────────────────────────────
function connect() {
    const url = dom.serverUrl.value.trim();
    if (!url) { log('请输入信令服务器地址', 'warn'); return; }

    log(`正在连接 ${url}…`);
    setLoading(true);

    state.ws = new WebSocket(url);
    state.ws.binaryType = 'arraybuffer';

    state.ws.onopen = () => {
        log('WebSocket 已连接，开始创建 WebRTC 连接…');
        createPeerConnection();
    };

    state.ws.onmessage = async evt => {
        try {
            const msg = JSON.parse(evt.data);
            await handleSignalingMessage(msg);
        } catch(e) {
            log('消息解析失败: ' + e.message, 'warn');
        }
    };

    state.ws.onerror = () => {
        log('WebSocket 错误', 'err');
        setLoading(false);
    };

    state.ws.onclose = () => {
        log('WebSocket 已断开', 'warn');
        teardown();
    };
}

// ─────────────────────────────────────────────────────────────────────────────
// 创建 RTCPeerConnection（Offer 方）
// ─────────────────────────────────────────────────────────────────────────────
function createPeerConnection() {
    state.pc = new RTCPeerConnection(rtcConfig);

    state.pc.onicecandidate = ({ candidate }) => {
        if (candidate && state.ws && state.ws.readyState === WebSocket.OPEN) {
            state.ws.send(JSON.stringify({
                type:     'candidate',
                candidate: candidate.toJSON(),
            }));
        }
    };

    state.pc.oniceconnectionstatechange = () => {
        log(`ICE 状态: ${state.pc.iceConnectionState}`, 'info');
        if (state.pc.iceConnectionState === 'connected') {
            setStatus('已连接', 'ok');
        } else if (state.pc.iceConnectionState === 'disconnected' ||
                   state.pc.iceConnectionState === 'failed') {
            setStatus('连接断开', 'err');
        }
    };

    state.pc.on_datachannel = evt => {
        log('收到 DataChannel（接受方）', 'ok');
        setupDataChannel(evt.channel);
    };

    // 创建 DataChannel（发起方）
    const dc = state.pc.createDataChannel('video', {
        ordered: false,  // 无序，更低延迟
    });
    setupDataChannel(dc);

    // 生成 Offer SDP
    createOffer();
}

function setupDataChannel(channel) {
    state.dc = channel;

    channel.onopen = () => {
        log('✅ DataChannel 已打开！开始接收视频…', 'ok');
        state.dcReady = true;
        state.startTime = Date.now();
        setStatus('视频接收中', 'ok');
        setLoading(false);
        dom.overlay.style.display = 'none';
        dom.statsPanel.style.display = 'grid';
    };

    channel.onclose = () => {
        log('❌ DataChannel 已关闭', 'warn');
        state.dcReady = false;
        setStatus('连接断开', 'err');
    };

    channel.onerror = err => {
        log(`DataChannel 错误: ${err}`, 'err');
    };

    channel.onmessage = evt => {
        if (typeof evt.data === 'string') {
            // JSON 元数据消息（首帧分辨率等）
            try {
                const meta = JSON.parse(evt.data);
                if (meta.type === 'stream-info') {
                    dom.resDisplay.textContent = `${meta.width}×${meta.height}`;
                    dom.videoCanvas.width  = meta.width;
                    dom.videoCanvas.height = meta.height;
                    // 通知服务器端质量偏好（通过 DataChannel 回传）
                    if (state.dc && state.dc.readyState === 'open') {
                        state.dc.send(JSON.stringify({
                            type: 'quality-preference',
                            quality: parseInt(dom.jpegQuality.value),
                        }));
                    }
                }
            } catch {}
        } else {
            // 二进制 JPEG 数据
            handleBinaryFrame(evt.data);
        }
    };
}

// ─────────────────────────────────────────────────────────────────────────────
// 生成 Offer SDP
// ─────────────────────────────────────────────────────────────────────────────
async function createOffer() {
    try {
        const offer = await state.pc.createOffer();
        await state.pc.setLocalDescription(offer);

        state.ws.send(JSON.stringify({
            type: 'offer',
            sdp:  offer.sdp,
        }));
        log('已发送 Offer SDP', 'ok');
    } catch(e) {
        log('创建 Offer 失败: ' + e.message, 'err');
        setLoading(false);
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 处理信令消息
// ─────────────────────────────────────────────────────────────────────────────
async function handleSignalingMessage(msg) {
    const type = msg.type;

    if (type === 'answer') {
        log('收到 Answer SDP，设置远端描述…', 'info');
        await state.pc.setRemoteDescription(
            new RTCSessionDescription({ type: 'answer', sdp: msg.sdp })
        );
    } else if (type === 'candidate') {
        if (msg.candidate) {
            try {
                await state.pc.addIceCandidate(
                    new RTCIceCandidate(msg.candidate)
                );
            } catch(e) {
                // ignore
            }
        }
    } else if (type === 'dc-open') {
        // 远端通知 DataChannel 已开（服务器转发）
        log('远端 DataChannel 已就绪', 'ok');
    } else {
        log(`未知信令类型: ${type}`, 'warn');
    }
}

// ─────────────────────────────────────────────────────────────────────────────
// 处理二进制视频帧
// ─────────────────────────────────────────────────────────────────────────────
function handleBinaryFrame(arrayBuffer) {
    const now = performance.now();
    const blob = new Blob([arrayBuffer], { type: 'image/jpeg' });
    const url  = URL.createObjectURL(blob);

    const img = new Image();
    img.onload = () => {
        const ctx = dom.videoCanvas.getContext('2d');
        ctx.drawImage(img, 0, 0);
        URL.revokeObjectURL(url);

        // 帧序号（从 JPEG blob 大小隐含推断，简单用时间戳）
        const ts = now;
        if (state.lastTimestamp && ts - state.lastTimestamp > 200) {
            // 超过 200ms 没收到帧，认为丢帧
            state.droppedFrames++;
        }
        state.lastTimestamp = ts;

        // 码率统计
        state.bytesTotal += arrayBuffer.byteLength;

        // FPS
        state.fpsSamples.push(ts);
        state.fpsSamples = state.fpsSamples.filter(t => ts - t < 1000);
        state.frameCount++;

        // 每秒更新一次 UI
        if (state.frameCount % 30 === 0) updateStats();
    };
    img.src = url;
}

// ─────────────────────────────────────────────────────────────────────────────
// 更新统计面板
// ─────────────────────────────────────────────────────────────────────────────
function updateStats() {
    const elapsed = Math.floor((Date.now() - state.startTime) / 1000);
    const secs = elapsed % 60;
    const mins = Math.floor(elapsed / 60);

    const fps  = state.fpsSamples.length;
    const kbps = Math.round(state.bytesTotal / elapsed / 1024 * 8);
    const mbs  = (state.bytesTotal / 1024 / 1024).toFixed(1);

    dom.fpsDisplay.textContent  = `FPS: ${fps}`;
    dom.statFrames.textContent  = state.frameCount;
    dom.statDropped.textContent = state.droppedFrames;
    dom.statBitrate.textContent = `${kbps} KB/s`;
    dom.statTotal.textContent   = `${mbs} MB`;
    dom.statDuration.textContent = `${String(mins).padStart(2,'0')}:${String(secs).padStart(2,'0')}`;
    dom.bitrateDisp.textContent = `${kbps} KB/s`;
}

// ─────────────────────────────────────────────────────────────────────────────
// 截图
// ─────────────────────────────────────────────────────────────────────────────
function takeScreenshot() {
    const link = document.createElement('a');
    link.download = `capture-${Date.now()}.jpg`;
    link.href = dom.videoCanvas.toDataURL('image/jpeg', 0.95);
    link.click();
    log('截图已保存', 'ok');
}

// ─────────────────────────────────────────────────────────────────────────────
// 清理
// ─────────────────────────────────────────────────────────────────────────────
function teardown() {
    state.dcReady = false;

    if (state.dc) {
        state.dc.onopen = state.dc.onclose = state.dc.onmessage = null;
        state.dc.close();
        state.dc = null;
    }
    if (state.pc) {
        state.pc.onicecandidate = state.pc.oniceconnectionstatechange =
            state.pc.on_datachannel = null;
        state.pc.close();
        state.pc = null;
    }
    if (state.ws) {
        state.ws.onopen = state.ws.onmessage = state.ws.onerror =
            state.ws.onclose = null;
        if (state.ws.readyState === WebSocket.OPEN ||
            state.ws.readyState === WebSocket.CONNECTING) {
            state.ws.close();
        }
        state.ws = null;
    }

    // 重置 UI
    setStatus('未连接', 'off');
    setConnected(false);
    setLoading(false);
    dom.overlay.style.display = 'flex';
    dom.statsPanel.style.display = 'none';
    dom.resDisplay.textContent   = '--';
    dom.bitrateDisp.textContent  = '-- KB/s';
    dom.fpsDisplay.textContent   = 'FPS: --';
}

// ─────────────────────────────────────────────────────────────────────────────
// 事件绑定
// ─────────────────────────────────────────────────────────────────────────────
dom.btnConnect.addEventListener('click', connect);
dom.btnDc.addEventListener('click', () => {
    log('用户断开连接', 'warn');
    teardown();
});
dom.btnFullscreen.addEventListener('click', () => {
    dom.videoCanvas.requestPictureInPicture?.() ||
        dom.videoCanvas.webkitRequestFullScreen?.();
});
dom.btnScreenshot.addEventListener('click', takeScreenshot);

// 质量变化时通知服务器（通过 DataChannel）
dom.jpegQuality.addEventListener('change', () => {
    if (state.dc && state.dc.readyState === 'open') {
        state.dc.send(JSON.stringify({
            type:    'quality-preference',
            quality: parseInt(dom.jpegQuality.value),
        }));
    }
});

// 回车键连接
dom.serverUrl.addEventListener('keydown', e => {
    if (e.key === 'Enter') connect();
});

// ─────────────────────────────────────────────────────────────────────────────
// 启动
// ─────────────────────────────────────────────────────────────────────────────
log('📹 WebRTC 视频监控客户端已就绪', 'ok');
setStatus('未连接', 'off');
