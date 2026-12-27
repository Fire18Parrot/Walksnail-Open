/*
 * qt4abi.h — hand-written declarations of the few Qt 4.8 entry points goggles-os
 * clients use, linked against the goggles' own libQtGui/libQtCore (no Qt SDK).
 *
 * Rules that keep this safe (each learnt on the goggles):
 *  - Only call NON-VIRTUAL, EXPORTED functions; every symbol is checked against
 *    the firmware's libQtGui.so.4.8.7 / libQtCore.so.4.8.7 (tools/check-qt-abi.sh).
 *  - Objects are opaque oversized buffers: class layouts never matter.
 *  - Types with a user-provided copy ctor or dtor in Qt (QFlags, QString) are
 *    declared the same way, so they are passed/returned by invisible reference
 *    exactly like GCC does. Getting this wrong crashes inside Qt.
 *  - Link with -Wl,-z,lazy: BIND_NOW segfaults the glibc 2.21 ld.so.
 */
#ifndef GXOS_QT4ABI_H
#define GXOS_QT4ABI_H

namespace Qt {
enum WindowType {};
enum WidgetAttribute {};
enum AlignmentFlag {};
enum ConnectionType {};
enum TextFormat { PlainText = 0, RichText = 1, AutoText = 2 };
}
namespace QEventLoop {
enum ProcessEventsFlag {};
}

template <typename T> struct QFlags {
    int i;
    QFlags(int v) : i(v) {}
    QFlags(const QFlags &o) : i(o.i) {}
};

struct QString {
    void *d;
    static QString fromUtf8(const char *s, int size);
    ~QString() {} /* user-provided like Qt's; leaks the tiny buffer, fine */
};
struct QRect { int x1, y1, x2, y2; };

struct QColor {
    char opaque[32];
    QColor(unsigned int rgb); /* 0xAARRGGBB (QRgb) */
};
struct QPalette {
    char opaque[32];
    QPalette(const QColor &windowText, const QColor &window);
    ~QPalette();
};

struct QObject {};
struct QWidget {
    char opaque[256];
    void setVisible(bool visible);
    void setGeometry(const QRect &r);
    void setWindowFlags(QFlags<Qt::WindowType> f);
    void setPalette(const QPalette &p);
    void setAutoFillBackground(bool on);
    void setWindowOpacity(float level); /* qreal is float on ARM Qt 4 */
    void raise();
};
struct QLabel : QWidget {
    QLabel(const QString &text, QWidget *parent, QFlags<Qt::WindowType> f);
    ~QLabel();
    void setText(const QString &text);
    void setTextFormat(Qt::TextFormat f);
    void setAlignment(QFlags<Qt::AlignmentFlag> a);
    void setMargin(int m);
};
struct QApplication {
    char opaque[256];
    QApplication(int &argc, char **argv, int version);
    ~QApplication();
};
struct QCoreApplication {
    static void processEvents(QFlags<QEventLoop::ProcessEventsFlag> flags);
};

#define QT_VERSION_487 0x040807
/* Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint */
#define GX_WINDOW_FLAGS (0x00000001 | 0x00000800 | 0x00040000)

#endif
