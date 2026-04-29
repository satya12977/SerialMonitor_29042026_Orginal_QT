#ifndef SERIALHANDLER_H
#define SERIALHANDLER_H

#include <QObject>
#include <QSerialPort>
#include <QSerialPortInfo>
#include <QByteArray>
#include <QTimer>
#include <QFile>
#include <QDateTime>
#include <QTextStream>
#include <QDir>
#include <QApplication>

class SerialHandler : public QObject
{
    Q_OBJECT
public:
    static const quint8 START_BYTE_1 = 0x0D;
    static const quint8 START_BYTE_2 = 0x0A;
    static const quint8 END_BYTE = 0xAB;
    static const int FRAME_SIZE = 26;

    explicit SerialHandler(QObject *parent = nullptr);
    ~SerialHandler();

    bool openPort(const QString &portName, qint32 baudRate);
    void closePort();
    bool isOpen() const;
    bool writeData(const QByteArray &data);

    static QStringList availablePorts();
    static QList<qint32> supportedBaudRates();

public slots:
    void Write26BytesDatatoFile(QByteArray m_data);
    void StopSaveData();
    void Createofflinedatafile();

signals:
    void frameReceived(const QByteArray &frame);   // 26-byte valid frame
    void rawDataReceived(const QByteArray &data);
    void errorOccurred(const QString &error);
    void portOpened();
    void portClosed();
    void bytesWritten(qint64 bytes);

private slots:
    void onReadyRead();
    void onError(QSerialPort::SerialPortError error);

private:
    QSerialPort *m_serial;
    QByteArray m_buffer;
    QFile        *m_logFile;
    QTextStream  *m_logStream;
    bool m_isLogging;  // Flag to track if logging is active

    void processBuffer();
    void writeFrameToFile(const QByteArray &frame);  // Helper function
};

#endif // SERIALHANDLER_H
