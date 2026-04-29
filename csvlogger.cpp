#include "csvlogger.h"

CsvLogger::CsvLogger(const QString &prefix, QObject *parent)
    : QObject(parent)
    , m_prefix(prefix)
    , m_file(nullptr)
    , m_stream(nullptr)
    , m_rowCount(0)  // ✅ INITIALIZE
{

}

CsvLogger::~CsvLogger()
{
    close();
}

bool CsvLogger::startNewLog(const QStringList &headers)
{
    close();

    QString logDir = qApp->applicationDirPath() + "/Logs";
    QDir().mkpath(logDir);

    QString timestamp = QDateTime::currentDateTime().toString("yyyyMMdd_HHmmss");
    m_fileName = logDir + "/" + m_prefix + "_" + timestamp + ".csv";

    m_file = new QFile(m_fileName);
    if (!m_file->open(QIODevice::WriteOnly | QIODevice::Text))
    {  // ✅ REMOVED Append
        delete m_file;
        m_file = nullptr;
        return false;
    }

    m_stream = new QTextStream(m_file);
    m_stream->setCodec("UTF-8");
    m_rowCount = 0;  // ✅ RESET counter

    // Write headers
    QStringList escaped;
    for (const QString &h : headers)
    {
        escaped << "\"" + h + "\"";
    }
    *m_stream << escaped.join(",") << "\n";

    // ✅ FIX: Flush header immediately
    flush();

    return true;
}

void CsvLogger::logRow(const QStringList &values)
{
    if (!m_stream) return;

    QStringList escaped;
    for (const QString &v : values)
    {
        QString val = v;
        val.replace("\"", "\"\"");
        escaped << "\"" + val + "\"";
    }
    *m_stream << escaped.join(",") << "\n";
    // ✅ FIX: Auto-flush every 50 rows instead of every row
    m_rowCount++;
    if (m_rowCount % 50 == 0)
    {
        flush();
    }
}

// ✅ ADD THIS METHOD
void CsvLogger::flush()
{
    if (m_stream)
    {
        m_stream->flush();
    }
    if (m_file)
    {
        m_file->flush();
    }
}

void CsvLogger::close()
{
    // ✅ FIX: Final flush before closing
    flush();

    if (m_stream)
    {
        delete m_stream;
        m_stream = nullptr;
    }
    if (m_file)
    {
        m_file->close();
        delete m_file;
        m_file = nullptr;
    }
    m_rowCount = 0;  // ✅ RESET counter
}
