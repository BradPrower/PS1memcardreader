#pragma once
#include <QByteArray>
#include <QString>
#include <QStringList>
#include <functional>

struct libusb_context;
struct libusb_device_handle;

// PlayStation 3 Memory Card Adapter (CECHZM1, USB 054c:02ea).
// The adapter's USB framing is not publicly documented, so this class discovers the endpoints
// from the descriptors, tries several candidate framings on frame 0 and remembers the one that
// returns a valid PS1 SIO reply. Everything is written to log() for troubleshooting.
class Ps3Adapter {
public:
    static constexpr quint16 Vid = 0x054C, Pid = 0x02EA;
    using Progress = std::function<bool(int done, int total)>;   // return false to cancel

    ~Ps3Adapter() { close(); }

    bool open(QString *err);
    void close();
    bool probe(QString *err);                    // read frame 0 and detect the framing
    void explore();                              // low-level experiments, results go to log()
    bool readCard(QByteArray &out, const Progress &progress, QString *err);
    bool writeCard(const QByteArray &card, const Progress &progress, QString *err);
    QString log() const { return m_log.join('\n'); }

private:
    void note(const QString &s) { m_log << s; }
    static QString hex(const QByteArray &b, int max = 48);
    bool sendRaw(const QByteArray &data, QString *err);
    bool pollStatus(int timeoutMs, QByteArray *out = nullptr);   // 1-byte status on interrupt EP 0x83
    bool queryCardType(QString *err);                            // AA 40 -> 55 xx
    bool recvRaw(QByteArray &out, int minBytes, int timeoutMs, QString *err);
    void drain();
    QByteArray buildRequest(int variant, const QByteArray &sio) const;
    bool exchange(int variant, const QByteArray &sio, QByteArray &raw, QString *err);
    bool readFrameVariant(int variant, int frame, char *dst, QString *err);
    bool readFrame(int frame, char *dst, QString *err);
    bool writeFrame(int frame, const char *src, QString *err);

    libusb_context *m_ctx = nullptr;
    libusb_device_handle *m_dev = nullptr;
    int m_iface = -1, m_alt = 0;
    unsigned char m_epIn = 0, m_epOut = 0, m_typeIn = 0, m_typeOut = 0;
    int m_maxIn = 64, m_maxOut = 64;
    int m_variant = -1, m_respOffset = -1, m_trace = 16;
    QStringList m_log;
};
