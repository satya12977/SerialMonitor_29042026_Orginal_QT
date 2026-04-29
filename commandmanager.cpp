#include "commandmanager.h"
#include <QFile>
#include <QTextStream>
#include <QRegularExpression>
#include <QRandomGenerator>
#include <QDebug>

CommandManager::CommandManager(QObject *parent)
    : QObject(parent)
{
}

bool CommandManager::loadFromFile(const QString &filePath)
{
    QFile file(filePath);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text)) {
        emit loadError("Cannot open file: " + filePath);
        return false;
    }

    QList<QByteArray> loaded;
    QTextStream in(&file);
    int lineNum = 0;

    while (!in.atEnd()) {
        lineNum++;
        QString line = in.readLine().trimmed();
        if (line.isEmpty() || line.startsWith('#') || line.startsWith("//"))
            continue;

        QByteArray cmd = parseHexLine(line);
        if (cmd.size() == 8) {
            loaded.append(cmd);
        } else if (cmd.size() > 0) {
            qDebug() << "Line" << lineNum << ": Expected 8 bytes, got" << cmd.size() << "bytes";
        }
    }

    file.close();

    if (loaded.isEmpty()) {
        emit loadError("No valid 8-byte commands found in file");
        return false;
    }

    m_commands = loaded;
    emit commandsChanged();
    return true;
}

QByteArray CommandManager::parseHexLine(const QString &line)
{
    // Optimized hex parser - handles any separator
    QByteArray result;
    result.reserve(26);

    int nibble = -1;
    quint8 currentByte = 0;

    for (int i = 0; i < line.length(); ++i) {
        QChar c = line.at(i);
        int value = -1;

        // Fast hex conversion
        if (c >= '0' && c <= '9') {
            value = c.unicode() - '0';
        } else if (c >= 'A' && c <= 'F') {
            value = c.unicode() - 'A' + 10;
        } else if (c >= 'a' && c <= 'f') {
            value = c.unicode() - 'a' + 10;
        }

        if (value >= 0) {
            if (nibble < 0) {
                currentByte = value << 4;
                nibble = 1;
            } else {
                currentByte |= value;
                result.append(static_cast<char>(currentByte));
                nibble = -1;
                currentByte = 0;
            }
        }
    }

    return result;
}

void CommandManager::addCommand(const QByteArray &cmd)
{
    if (cmd.size() == 8) {
        m_commands.append(cmd);
        emit commandsChanged();
    }
}

void CommandManager::removeCommand(int index)
{
    if (index >= 0 && index < m_commands.size()) {
        m_commands.removeAt(index);
        emit commandsChanged();
    }
}

void CommandManager::clearCommands()
{
    m_commands.clear();
    emit commandsChanged();
}

QByteArray CommandManager::commandAt(int index) const
{
    if (index >= 0 && index < m_commands.size())
        return m_commands.at(index);
    return QByteArray();
}

QByteArray CommandManager::buildFrame(const QByteArray &cmd8)
{
    QByteArray frame(26, 0x00);
    frame[0] = 0x0D;  // START_BYTE_1
    frame[1] = 0x0A;  // START_BYTE_2
    // Bytes 2-15: zeros
    // Copy 8-byte command to index 16-23
    for (int i = 0; i < 8 && i < cmd8.size(); ++i) {
        frame[16 + i] = cmd8.at(i);
    }
    // Byte 24: 0x00
    frame[25] = static_cast<char>(0xAB);  // END_BYTE
    return frame;
}

QByteArray CommandManager::extractCommand(const QByteArray &frame26)
{
    if (frame26.size() < 24) return QByteArray();
    return frame26.mid(16, 8);
}

QString CommandManager::toHexString(const QByteArray &data)
{
    QStringList hex;
    for (int i = 0; i < data.size(); ++i) {
        hex << QString("%1").arg(static_cast<quint8>(data.at(i)), 2, 16, QChar('0')).toUpper();
    }
    return hex.join(" ");
}

QList<QByteArray> CommandManager::generateCommands(int count)
{
    QList<QByteArray> cmds;
    for (int i = 0; i < count; ++i) {
        QByteArray cmd(8, 0x00);
        // First byte: 0x08 (fixed)
        cmd[0] = 0x08;
        // Next 2 bytes: sequence
        cmd[1] = static_cast<char>((i) & 0xFF);
        cmd[2] = static_cast<char>((i >> 8) & 0xFF);
        // Rest: random or pattern
        for (int j = 3; j < 8; ++j) {
            cmd[j] = static_cast<char>(QRandomGenerator::global()->bounded(256));
        }
        cmds.append(cmd);
    }
    return cmds;
}

bool CommandManager::saveToFile(const QString &filePath) const
{
    QFile file(filePath);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Text))
        return false;

    QTextStream out(&file);
    out << "# Commands - Generated: " << QDateTime::currentDateTime().toString("yyyy-MM-dd HH:mm:ss") << "\n";
    out << "# Total: " << m_commands.size() << "\n\n";

    for (const QByteArray &cmd : m_commands) {
        out << toHexString(cmd) << "\n";
    }
    file.close();
    return true;
}
