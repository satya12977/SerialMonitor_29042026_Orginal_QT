#ifndef CSVLOGGER_H
#define CSVLOGGER_H

#include <QObject>
#include <QFile>
#include <QTextStream>
#include <QDateTime>
#include <QDir>
#include <QStringList>
#include <QApplication>

class CsvLogger : public QObject
{
    Q_OBJECT
public:
    explicit CsvLogger(const QString &prefix, QObject *parent = nullptr);
    ~CsvLogger();

    bool startNewLog(const QStringList &headers);
    void logRow(const QStringList &values);
    void close();
    void flush();  // ✅ ADD THIS METHOD
    QString currentFileName() const { return m_fileName; }

private:
    QString m_prefix;
    QString m_fileName;
    QFile *m_file;
    QTextStream *m_stream;
    int m_rowCount;  // ✅ ADD THIS for periodic flushing
};

#endif // CSVLOGGER_H
