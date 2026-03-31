QT += core gui widgets network websockets

CONFIG += c++17
CONFIG += qtquickcompiler

# 关闭 qtquickcompiler 因为我们用的是纯 HTML/JS，不嵌 Qt WebEngine
CONFIG -= qtquickcompiler

greaterThan(QT_MAJOR_VERSION, 4) {
    QT += widgets
}

TARGET = monitor_app
TEMPLATE = app

# ── 源文件 ────────────────────────────────────────────────────────────────
SOURCES += \
    src/main.cpp \
    src/videocapturer.cpp \
    src/signaling.cpp

HEADERS += \
    src/videocapturer.h \
    src/signaling.h

# ── Qt 资源（嵌入会把 HTML/CSS/JS 编译进可执行文件，启动更快）───────────────
RESOURCES += qrc.qrc

# ── OpenCV ─────────────────────────────────────────────────────────────────
INCLUDEPATH += /usr/local/include/opencv4
LIBS += -lopencv_core -lopencv_videoio -lopencv_imgproc -lopencv_imgcodecs

# ── libdatachannel ──────────────────────────────────────────────────────────
LIBS += -ldatachannel-static
INCLUDEPATH += /usr/local/include/datachannel

# ── 其他库 ─────────────────────────────────────────────────────────────────
LIBS += -lpthread

# ── 安装 ───────────────────────────────────────────────────────────────────
target.path = /usr/local/bin
INSTALLS += target
