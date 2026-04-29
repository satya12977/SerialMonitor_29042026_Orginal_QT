#include "serialhandler.h"

SerialHandler::SerialHandler(QObject *parent)
    : QObject(parent),
      m_serial(new QSerialPort(this)),
      m_logFile(nullptr),
      m_logStream(nullptr),
      m_isLogging(false)
{
    connect(m_serial, &QSerialPort::readyRead, this, &SerialHandler::onReadyRead);
    connect(m_serial, &QSerialPort::errorOccurred, this, &SerialHandler::onError);
    connect(m_serial, &QSerialPort::bytesWritten, this, &SerialHandler::bytesWritten);
}

SerialHandler::~SerialHandler()
{
    StopSaveData();  // Ensure file is closed properly
    closePort();
}

bool SerialHandler::openPort(const QString &portName, qint32 baudRate)
{
    closePort();
    m_buffer.clear();
    m_serial->setPortName(portName);
    m_serial->setBaudRate(baudRate);
    m_serial->setDataBits(QSerialPort::Data8);
    m_serial->setParity(QSerialPort::NoParity);
    m_serial->setStopBits(QSerialPort::OneStop);
    m_serial->setFlowControl(QSerialPort::NoFlowControl);
    m_serial->setReadBufferSize(1024 * 1024);

    if (m_serial->open(QIODevice::ReadWrite))
    {
        emit portOpened();
        return true;
    }

    emit errorOccurred("Failed to open port: " + m_serial->errorString());
    return false;
}

void SerialHandler::Createofflinedatafile()
{
    // Close existing file if open
    StopSaveData();

    // Create log directory
    QString logDir = qApp->applicationDirPath() + "/RxCompareLogs";
    QDir().mkpath(logDir);

    // Create filename with timestamp
    QString logFileName = QString("%1/RXData_frames_%2.txt")
            .arg(logDir)
            .arg(QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss"));

    m_logFile = new QFile(logFileName);

    if (m_logFile->open(QIODevice::Append | QIODevice::Text))
    {
        m_logStream = new QTextStream(m_logFile);
        m_isLogging = true;

        // Optional: Write header
        *m_logStream << "================================================\n";
        *m_logStream << "  Logging Start : "
                     << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")
                     << "\n";
        *m_logStream << "  Frame Size    : " << FRAME_SIZE << " bytes\n";
        *m_logStream << "================================================\n";
        m_logStream->flush();
    }
    else
    {
        emit errorOccurred("Failed to create log file: " + m_logFile->errorString());
        delete m_logFile;
        m_logFile = nullptr;
        m_isLogging = false;
    }
}

void SerialHandler::onReadyRead()
{
    QByteArray data = m_serial->readAll();
    emit rawDataReceived(data);
    m_buffer.append(data);
    processBuffer();
}

void SerialHandler::closePort()
{
    if (m_serial->isOpen())
    {
        m_serial->close();
        m_buffer.clear();
        emit portClosed();
    }
}

void SerialHandler::StopSaveData()
{
    if (m_logStream)
    {
        // Write footer
        *m_logStream << "================================================\n";
        *m_logStream << "  Logging End : "
                     << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss")
                     << "\n";
        *m_logStream << "================================================\n";
        m_logStream->flush();
        delete m_logStream;
        m_logStream = nullptr;
    }

    if (m_logFile)
    {
        m_logFile->close();
        delete m_logFile;
        m_logFile = nullptr;
    }

    m_isLogging = false;
}

bool SerialHandler::isOpen() const
{
    return m_serial->isOpen();
}

bool SerialHandler::writeData(const QByteArray &data)
{
    if (!m_serial->isOpen()) return false;
    qint64 written = m_serial->write(data);
    return written == data.size();
}

QStringList SerialHandler::availablePorts()
{
    QStringList ports;
    for (const QSerialPortInfo &info : QSerialPortInfo::availablePorts()) {
        ports << info.portName() + " - " + info.description();
    }
    return ports;
}

QList<qint32> SerialHandler::supportedBaudRates()
{
    return {4800, 9600, 19200, 38400, 57600, 115200, 230400, 460800, 921600};
}

void SerialHandler::Write26BytesDatatoFile(QByteArray m_data)
{
    // Validate frame
    if (m_data.size() != FRAME_SIZE)
    {
        emit errorOccurred(QString("Invalid frame size: %1 bytes (expected %2)")
                          .arg(m_data.size()).arg(FRAME_SIZE));
        return;
    }

    // Check start and end bytes
    if (static_cast<quint8>(m_data.at(0)) != START_BYTE_1 ||
        static_cast<quint8>(m_data.at(1)) != START_BYTE_2 ||
        static_cast<quint8>(m_data.at(FRAME_SIZE - 1)) != END_BYTE)
    {
        emit errorOccurred("Invalid frame format (start/end bytes mismatch)");
        return;
    }

    // Write to file
    writeFrameToFile(m_data);
}

void SerialHandler::writeFrameToFile(const QByteArray &frame)
{
    if (!m_isLogging || !m_logStream)
    {
        return;  // Logging not active
    }

    // Write timestamp (optional)
    QString timestamp = QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss.zzz");

    // Option 1: With timestamp
    *m_logStream << "[" << timestamp << "] " << frame.toHex(' ').toUpper() << "\n";

    // Option 2: Without timestamp (uncomment if you prefer this)
    // *m_logStream << frame.toHex(' ').toUpper() << "\n";

    m_logStream->flush();
}

void SerialHandler::processBuffer()
{
    while (m_buffer.size() >= FRAME_SIZE)
    {
        // Find start bytes
        int idx = -1;
        for (int i = 0; i <= m_buffer.size() - FRAME_SIZE; ++i)
        {
            if (static_cast<quint8>(m_buffer.at(i)) == START_BYTE_1 &&
                static_cast<quint8>(m_buffer.at(i + 1)) == START_BYTE_2)
            {
                // Check end byte
                if (static_cast<quint8>(m_buffer.at(i + FRAME_SIZE - 1)) == END_BYTE)
                {
                    idx = i;
                    break;
                }
            }
        }

        if (idx < 0)
        {
            // Keep last FRAME_SIZE-1 bytes in case partial frame at end
            if (m_buffer.size() > FRAME_SIZE - 1)
            {
                m_buffer = m_buffer.right(FRAME_SIZE - 1);
            }
            break;
        }

        // Extract frame
        QByteArray frame = m_buffer.mid(idx, FRAME_SIZE);
        m_buffer.remove(0, idx + FRAME_SIZE);

        // Emit signal
        emit frameReceived(frame);

        // Write to file if logging is active
        writeFrameToFile(frame);
    }
}

void SerialHandler::onError(QSerialPort::SerialPortError error)
{
    if (error != QSerialPort::NoError)
    {
        emit errorOccurred(m_serial->errorString());
    }
}
