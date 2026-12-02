#pragma once
#include <QByteArray>
#include <QImage>
#include <QString>
#include <QVector>

struct SaveSlot {
    int block = 0;               // 1..15
    quint8 state = 0xA0;         // allocation state from directory frame
    quint32 size = 0;
    quint16 next = 0xFFFF;
    QString region, productCode, identifier, title;
    QVector<QImage> icons;       // 16x16, up to 3 frames
    QVector<quint16> palette;    // 16 x BGR555
    QVector<QByteArray> pixels;  // per frame: 256 palette indices

    int kind() const { return state & 0x0F; }                 // 1 first, 2 middle, 3 last
    bool isFree() const { return state == 0xA0; }
    bool isUsed() const { return (state & 0xF0) == 0x50; }
    bool isDeleted() const { return (state & 0xF0) == 0xA0 && kind() != 0; }
    bool isFirst() const { return (isUsed() || isDeleted()) && kind() == 1; }
};

class MemoryCard {
public:
    enum Format { Raw, Gme, Vgs, Vmp };
    static constexpr int CardSize = 131072, FrameSize = 128, BlockSize = 8192, Blocks = 15;

    MemoryCard() { createBlank(); }
    void createBlank();

    bool load(const QString &path, QString *error);
    bool save(const QString &path, Format fmt, QString *error);
    static Format formatForSuffix(const QString &suffix);
    Format format() const { return m_format; }

    const QByteArray &data() const { return m_data; }
    bool setRawData(const QByteArray &raw128k, QString *error);   // e.g. from the PS3 adapter

    SaveSlot slot(int block) const;
    QVector<int> chain(int firstBlock) const;
    bool headerChecksumOk(int block) const;

    bool deleteSave(int firstBlock);
    bool restoreSave(int firstBlock);
    bool formatSave(int firstBlock);

    // Editing
    bool setHeader(int firstBlock, const QString &regionCode, const QString &product, const QString &ident);
    bool setIcon(int firstBlock, const QVector<quint16> &palette, const QVector<QByteArray> &frames);
    QString comment(int block) const { return m_comments[block]; }
    void setComment(int block, const QString &c) { m_comments[block] = c.left(255); }

    // MCS single-save container: 128-byte directory frame followed by the blocks
    QByteArray exportSave(int firstBlock) const;
    QByteArray exportRawSave(int firstBlock) const;               // blocks only
    bool importSave(const QByteArray &mcs, QString *error, int startBlock = 0);

private:
    void writeFreeDir(int block);
    void fixDirChecksum(int block);
    static QByteArray makeHeader(Format f);

    QByteArray m_data, m_header;
    Format m_format = Raw;
    QString m_comments[16];      // DexDrive (.gme) per-slot comments
};
