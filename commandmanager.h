#ifndef COMMANDMANAGER_H
#define COMMANDMANAGER_H

#include <QObject>
#include <QByteArray>
#include <QList>
#include <QString>
#include <QStringList>
#include <QDateTime>

class CommandManager : public QObject
{
    Q_OBJECT
public:
    explicit CommandManager(QObject *parent = nullptr);

    // Load 8-byte commands from file (supports spaces, dashes, commas, colons, etc.)
    bool loadFromFile(const QString &filePath);

    // Get/Set commands
    QList<QByteArray> commands() const { return m_commands; }
    void setCommands(const QList<QByteArray> &cmds) { m_commands = cmds; }
    void addCommand(const QByteArray &cmd);
    void removeCommand(int index);
    void clearCommands();
    int commandCount() const { return m_commands.size(); }
    QByteArray commandAt(int index) const;

    // Build 26-byte frame from 8-byte command
    static QByteArray buildFrame(const QByteArray &cmd8);

    // Extract 8 bytes from 26-byte frame (index 16-23)
    static QByteArray extractCommand(const QByteArray &frame26);

    // Parse hex string to bytes
    static QByteArray parseHexLine(const QString &line);

    // Format bytes to hex string
    static QString toHexString(const QByteArray &data);

    // Generate random commands
    static QList<QByteArray> generateCommands(int count);

    // Save commands to file
    bool saveToFile(const QString &filePath) const;

signals:
    void commandsChanged();
    void loadError(const QString &error);

private:
    QList<QByteArray> m_commands;
};

#endif // COMMANDMANAGER_H
