#include "Ps3Adapter.h"
#include <libusb.h>
#include <cstring>

static const int kVariants = 3;

static int usbIo(libusb_device_handle *h, unsigned char ep, unsigned char type,
                 unsigned char *buf, int len, int *n, unsigned timeout)
{
    return type == LIBUSB_TRANSFER_TYPE_BULK ? libusb_bulk_transfer(h, ep, buf, len, n, timeout)
                                             : libusb_interrupt_transfer(h, ep, buf, len, n, timeout);
}

QString Ps3Adapter::hex(const QByteArray &b, int max)
{
    QString s = QString::fromLatin1(b.left(max).toHex(' '));
    if (b.size() > max) s += QString(" ... (%1 bytes)").arg(b.size());
    return s;
}

bool Ps3Adapter::open(QString *err)
{
    close();
    m_log.clear(); m_variant = -1; m_respOffset = -1; m_trace = 16;
    if (libusb_init(&m_ctx) != 0) { if (err) *err = "libusb init failed"; return false; }
    // Enumerate Sony devices ourselves so we can tell "not plugged in" from "no permission".
    libusb_device **list = nullptr;
    const ssize_t cnt = libusb_get_device_list(m_ctx, &list);
    int openErr = 0;
    bool sawSony = false;
    for (ssize_t i = 0; i < cnt && !m_dev; ++i) {
        libusb_device_descriptor d{};
        if (libusb_get_device_descriptor(list[i], &d) != 0 || d.idVendor != Vid) continue;
        sawSony = true;
        note(QString("Found Sony USB device %1:%2 (bus %3, address %4)")
                 .arg(d.idVendor, 4, 16, QChar('0')).arg(d.idProduct, 4, 16, QChar('0'))
                 .arg(libusb_get_bus_number(list[i])).arg(libusb_get_device_address(list[i])));
        libusb_device_handle *h = nullptr;
        const int orc = libusb_open(list[i], &h);
        if (orc != 0) { note(QString("  open failed: %1").arg(libusb_error_name(orc))); openErr = orc; continue; }
        unsigned char prod[128] = {0};
        if (d.iProduct) libusb_get_string_descriptor_ascii(h, d.iProduct, prod, sizeof(prod));
        const QString name = QString::fromLatin1(reinterpret_cast<char *>(prod));
        note("  product string: " + name);
        if (d.idProduct == Pid || name.contains("Memory Card", Qt::CaseInsensitive)) m_dev = h;
        else libusb_close(h);
    }
    libusb_free_device_list(list, 1);
    if (!m_dev) {
        if (openErr == LIBUSB_ERROR_ACCESS)
            { if (err) *err = "The adapter is plugged in but this user has no permission to open it. "
                              "Install 70-ps3mca.rules (README), reload udev, then unplug and re-plug the adapter."; }
        else if (!sawSony)
            { if (err) *err = "No Sony USB device found. Is the adapter plugged in? Check with: lsusb | grep -i 054c"; }
        else
            { if (err) *err = "A Sony USB device was found but it is not recognised as the memory card adapter (see log)."; }
        note(*err); close(); return false;
    }
    libusb_device *dev = libusb_get_device(m_dev);
    libusb_device_descriptor dd{};
    libusb_get_device_descriptor(dev, &dd);
    note(QString("Device %1:%2, class 0x%3, speed code %4")
             .arg(dd.idVendor, 4, 16, QChar('0')).arg(dd.idProduct, 4, 16, QChar('0'))
             .arg(dd.bDeviceClass, 2, 16, QChar('0')).arg(libusb_get_device_speed(dev)));

    libusb_config_descriptor *cfg = nullptr;
    int rc = libusb_get_active_config_descriptor(dev, &cfg);
    if (rc != 0) {
        note(QString("get_active_config failed (%1), trying set_configuration(1)").arg(libusb_error_name(rc)));
        libusb_set_configuration(m_dev, 1);
        rc = libusb_get_active_config_descriptor(dev, &cfg);
    }
    if (rc != 0) { if (err) *err = "Could not read USB configuration descriptor."; note(*err); close(); return false; }

    for (int i = 0; i < cfg->bNumInterfaces; ++i) {
        const libusb_interface &itf = cfg->interface[i];
        for (int a = 0; a < itf.num_altsetting; ++a) {
            const libusb_interface_descriptor &alt = itf.altsetting[a];
            note(QString("Interface %1 alt %2: class 0x%3, %4 endpoint(s)")
                     .arg(alt.bInterfaceNumber).arg(alt.bAlternateSetting)
                     .arg(alt.bInterfaceClass, 2, 16, QChar('0')).arg(alt.bNumEndpoints));
            unsigned char in = 0, out = 0, tin = 0, tout = 0;
            int min = 64, mout = 64;
            for (int e = 0; e < alt.bNumEndpoints; ++e) {
                const libusb_endpoint_descriptor &ep = alt.endpoint[e];
                const int type = ep.bmAttributes & 3;
                note(QString("  endpoint 0x%1 type %2 maxpacket %3")
                         .arg(ep.bEndpointAddress, 2, 16, QChar('0')).arg(type).arg(ep.wMaxPacketSize & 0x7FF));
                if (type != LIBUSB_TRANSFER_TYPE_BULK && type != LIBUSB_TRANSFER_TYPE_INTERRUPT) continue;
                if ((ep.bEndpointAddress & 0x80) && !in) { in = ep.bEndpointAddress; tin = type; min = ep.wMaxPacketSize & 0x7FF; }
                if (!(ep.bEndpointAddress & 0x80) && !out) { out = ep.bEndpointAddress; tout = type; mout = ep.wMaxPacketSize & 0x7FF; }
            }
            if (in && out && m_iface < 0) {
                m_iface = alt.bInterfaceNumber; m_alt = alt.bAlternateSetting;
                m_epIn = in; m_epOut = out; m_typeIn = tin; m_typeOut = tout;
                m_maxIn = min ? min : 64; m_maxOut = mout ? mout : 64;
            }
        }
    }
    libusb_free_config_descriptor(cfg);
    if (m_iface < 0) {
        if (err) *err = "No usable IN/OUT endpoint pair found on the adapter (see log).";
        note(*err); close(); return false;
    }
    libusb_set_auto_detach_kernel_driver(m_dev, 1);
    rc = libusb_claim_interface(m_dev, m_iface);
    if (rc != 0) {
        if (err) *err = QString("Could not claim interface %1: %2").arg(m_iface).arg(libusb_error_name(rc));
        note(*err); close(); return false;
    }
    if (m_alt != 0) libusb_set_interface_alt_setting(m_dev, m_iface, m_alt);
    libusb_clear_halt(m_dev, m_epOut);
    libusb_clear_halt(m_dev, m_epIn);
    note(QString("Using interface %1, OUT 0x%2 (max %3), IN 0x%4 (max %5)")
             .arg(m_iface).arg(m_epOut, 2, 16, QChar('0')).arg(m_maxOut).arg(m_epIn, 2, 16, QChar('0')).arg(m_maxIn));
    return true;
}

void Ps3Adapter::close()
{
    if (m_dev) {
        if (m_iface >= 0) libusb_release_interface(m_dev, m_iface);
        libusb_close(m_dev); m_dev = nullptr;
    }
    if (m_ctx) { libusb_exit(m_ctx); m_ctx = nullptr; }
    m_iface = -1;
}

bool Ps3Adapter::sendRaw(const QByteArray &data, QString *err)
{
    // Split into endpoint-sized packets: oversized interrupt transfers are rejected by the kernel.
    for (int off = 0; off < data.size(); off += m_maxOut) {
        const int len = qMin(m_maxOut, int(data.size()) - off);
        int n = 0;
        QByteArray chunk = data.mid(off, len);
        const int rc = usbIo(m_dev, m_epOut, m_typeOut, reinterpret_cast<unsigned char *>(chunk.data()), len, &n, 1500);
        if (rc != 0) {
            if (err) *err = QString("USB OUT failed at byte %1 (%2 byte(s) accepted): %3")
                                .arg(off).arg(n).arg(libusb_error_name(rc));
            note(*err); return false;
        }
    }
    return true;
}

bool Ps3Adapter::recvRaw(QByteArray &out, int minBytes, int timeoutMs, QString *err)
{
    out.clear();
    QByteArray buf(qMax(m_maxIn, 64), '\0');
    for (int guard = 0; guard < 64; ++guard) {
        int n = 0;
        const int rc = usbIo(m_dev, m_epIn, m_typeIn, reinterpret_cast<unsigned char *>(buf.data()), buf.size(), &n, timeoutMs);
        if (n > 0) out.append(buf.constData(), n);
        if (rc == LIBUSB_ERROR_TIMEOUT) break;
        if (rc != 0) { if (err) *err = QString("USB IN failed: %1").arg(libusb_error_name(rc)); note(*err); return false; }
        if (out.size() >= minBytes) break;
    }
    if (out.isEmpty()) { if (err) *err = "Adapter did not reply (timeout)."; note(*err); return false; }
    return true;
}

void Ps3Adapter::drain()
{
    QByteArray buf(qMax(m_maxIn, 64), '\0');
    for (int i = 0; i < 8; ++i) {
        int n = 0;
        if (usbIo(m_dev, m_epIn, m_typeIn, reinterpret_cast<unsigned char *>(buf.data()), buf.size(), &n, 10) != 0) break;
    }
}

QByteArray Ps3Adapter::buildRequest(int variant, const QByteArray &sio) const
{
    QByteArray p;
    switch (variant) {
    case 0: p.append(char(0xAA)); p.append(char(0x42)); p.append(char(sio.size() & 0xFF)); p.append(char(sio.size() >> 8)); break;
    case 2: p.append(char(0xAA)); p.append(char(0x42)); break;
    default: break;                       // variant 1: bare SIO bytes
    }
    return p + sio;
}

bool Ps3Adapter::pollStatus(int timeoutMs, QByteArray *out)
{
    bool got = false;
    for (int i = 0; i < 4; ++i) {
        unsigned char b = 0;
        int n = 0;
        const int rc = libusb_interrupt_transfer(m_dev, 0x83, &b, 1, &n, timeoutMs);
        if (rc != 0 || n < 1) break;
        got = true;
        if (out) out->append(char(b));
        if (m_trace > 0) note(QString("status 0x83: %1").arg(b, 2, 16, QChar('0')));
    }
    return got;
}

bool Ps3Adapter::queryCardType(QString *err)
{
    pollStatus(30);
    drain();
    if (!sendRaw(QByteArray::fromHex("aa400000"), err)) return false;
    QByteArray rx;
    if (!recvRaw(rx, 2, 1000, err)) return false;
    note(QString("Card type query (AA 40) reply: %1").arg(hex(rx)));
    return true;
}

bool Ps3Adapter::exchange(int variant, const QByteArray &sio, QByteArray &raw, QString *err)
{
    pollStatus(30);        // the adapter keeps NAKing bulk OUT until its status byte has been read
    drain();
    const QByteArray req = buildRequest(variant, sio);
    if (m_trace > 0) note(QString("[v%1] TX %2").arg(variant).arg(hex(req)));
    if (!sendRaw(req, err)) return false;
    if (!recvRaw(raw, int(sio.size()), 1500, err)) return false;
    if (m_trace > 0) { note(QString("[v%1] RX %2").arg(variant).arg(hex(raw))); --m_trace; }
    return true;
}

bool Ps3Adapter::readFrameVariant(int variant, int f, char *dst, QString *err)
{
    QByteArray tx(140, '\0'), raw;
    tx[0] = char(0x81); tx[1] = 0x52;
    tx[4] = char(f >> 8); tx[5] = char(f & 0xFF);
    if (!exchange(variant, tx, raw, err)) return false;
    // The reply may be preceded by an unknown-length header: locate the SIO reply by its checksum + 0x47 end byte.
    for (int k = 0; k + 140 <= raw.size(); ++k) {
        if (quint8(raw[k + 139]) != 0x47) continue;
        quint8 chk = quint8(tx[4]) ^ quint8(tx[5]);
        for (int i = 0; i < 128; ++i) chk ^= quint8(raw[k + 10 + i]);
        if (chk != quint8(raw[k + 138])) continue;
        std::memcpy(dst, raw.constData() + k + 10, 128);
        m_respOffset = k;
        return true;
    }
    if (err) *err = QString("No valid PS1 SIO reply for frame %1 (got %2 bytes).").arg(f).arg(raw.size());
    note(*err);
    return false;
}

bool Ps3Adapter::readFrame(int f, char *dst, QString *err)
{
    if (m_variant >= 0) return readFrameVariant(m_variant, f, dst, err);
    QString last;
    for (int v = 0; v < kVariants; ++v) {
        note(QString("Trying framing variant %1 ...").arg(v));
        if (readFrameVariant(v, f, dst, &last)) {
            m_variant = v;
            note(QString("Framing variant %1 works (reply offset %2).").arg(v).arg(m_respOffset));
            return true;
        }
    }
    if (err) *err = "The adapter answered none of the known framings. " + last;
    return false;
}

bool Ps3Adapter::probe(QString *err)
{
    char buf[128];
    QString ignored;
    queryCardType(&ignored);
    if (!readFrame(0, buf, err)) return false;
    note(QString("Frame 0 starts with: %1").arg(hex(QByteArray(buf, 8))));
    if (buf[0] != 'M' || buf[1] != 'C') {
        if (err) *err = "Adapter replies, but frame 0 is not a PS1 card header (is a PS1 card inserted? PS2 cards are not supported).";
        note(*err); return false;
    }
    return true;
}

bool Ps3Adapter::writeFrame(int f, const char *src, QString *err)
{
    QByteArray tx(138, '\0'), raw;
    tx[0] = char(0x81); tx[1] = 0x57;
    tx[4] = char(f >> 8); tx[5] = char(f & 0xFF);
    quint8 chk = quint8(tx[4]) ^ quint8(tx[5]);
    for (int i = 0; i < 128; ++i) { tx[6 + i] = src[i]; chk ^= quint8(src[i]); }
    tx[134] = char(chk);
    if (!exchange(m_variant, tx, raw, err)) return false;
    const int pos = m_respOffset + 137;
    if (pos >= raw.size() || quint8(raw[pos]) != 0x47) {
        if (err) *err = QString("Card rejected write of frame %1 (status 0x%2).").arg(f)
                            .arg(pos < raw.size() ? quint8(raw[pos]) : 0, 2, 16, QChar('0'));
        note(*err); return false;
    }
    return true;
}

bool Ps3Adapter::readCard(QByteArray &out, const Progress &progress, QString *err)
{
    if (!m_dev) { if (err) *err = "Adapter not open."; return false; }
    out = QByteArray(131072, '\0');
    for (int f = 0; f < 1024; ++f) {
        if (!readFrame(f, out.data() + f * 128, err)) return false;
        if (progress && !progress(f + 1, 1024)) { if (err) *err = "Cancelled."; return false; }
    }
    return true;
}

bool Ps3Adapter::writeCard(const QByteArray &card, const Progress &progress, QString *err)
{
    if (!m_dev) { if (err) *err = "Adapter not open."; return false; }
    if (card.size() != 131072) { if (err) *err = "Card image must be 128 KB."; return false; }
    if (m_variant < 0 && !probe(err)) return false;          // read-only detection of the framing first
    for (int f = 0; f < 1024; ++f) {
        if (!writeFrame(f, card.constData() + f * 128, err)) return false;
        if (progress && !progress(f + 1, 1024)) { if (err) *err = "Cancelled."; return false; }
    }
    return true;
}

void Ps3Adapter::explore()
{
    if (!m_dev) return;
    auto name = [](int rc) { return rc < 0 ? QString(libusb_error_name(rc)) : QString("ok (%1)").arg(rc); };
    note("--- low-level exploration ---");

    for (unsigned char ep : {m_epOut, m_epIn, (unsigned char)0x83}) {
        unsigned char st[2] = {0xFF, 0xFF};
        int rc = libusb_control_transfer(m_dev, 0x82, 0x00, 0, ep, st, 2, 500);      // GET_STATUS(endpoint)
        note(QString("GET_STATUS ep 0x%1: %2, status bytes %3 %4")
                 .arg(ep, 2, 16, QChar('0')).arg(name(rc)).arg(st[0], 2, 16, QChar('0')).arg(st[1], 2, 16, QChar('0')));
        rc = libusb_clear_halt(m_dev, ep);
        note(QString("CLEAR_HALT ep 0x%1: %2").arg(ep, 2, 16, QChar('0')).arg(name(rc == 0 ? 0 : rc)));
    }

    {   // status interrupt endpoint (1 byte)
        unsigned char b[8] = {0};
        int n = 0;
        int rc = libusb_interrupt_transfer(m_dev, 0x83, b, 1, &n, 800);
        note(QString("INT IN 0x83: %1, %2 byte(s): %3").arg(name(rc < 0 ? rc : 0)).arg(n)
                 .arg(hex(QByteArray(reinterpret_cast<char *>(b), n))));
    }
    {   // anything the adapter sends unprompted?
        QByteArray b(64, '\0');
        int n = 0;
        int rc = usbIo(m_dev, m_epIn, m_typeIn, reinterpret_cast<unsigned char *>(b.data()), 64, &n, 500);
        note(QString("Unsolicited bulk IN: %1, %2 byte(s): %3").arg(name(rc < 0 ? rc : 0)).arg(n).arg(hex(b.left(n))));
    }

    const QList<QByteArray> probes = {
        QByteArray(1, '\0'),
        QByteArray::fromHex("aa400000"),
        QByteArray::fromHex("aa4204008152000000").left(8),                       // len 4, 4 payload bytes
        QByteArray::fromHex("aa420a0081520000000000000000"),                     // len 10, 10 payload bytes
        QByteArray::fromHex("aa428c008152") + QByteArray(138, '\0'),             // len 140, 140 payload bytes
    };
    for (const QByteArray &p : probes) {
        pollStatus(100);
        QByteArray pk = p;
        int n = 0;
        int rc = usbIo(m_dev, m_epOut, m_typeOut, reinterpret_cast<unsigned char *>(pk.data()), pk.size(), &n, 500);
        note(QString("OUT %1 -> %2, %3 byte(s) accepted").arg(hex(p)).arg(name(rc < 0 ? rc : 0)).arg(n));
        QByteArray in(64, '\0');
        int m = 0;
        rc = usbIo(m_dev, m_epIn, m_typeIn, reinterpret_cast<unsigned char *>(in.data()), 64, &m, 500);
        note(QString("   IN -> %1, %2 byte(s): %3").arg(name(rc < 0 ? rc : 0)).arg(m).arg(hex(in.left(m))));
        QByteArray st;
        pollStatus(100, &st);
        note("   status after: " + hex(st));
    }
    note("--- end of exploration ---");
}
