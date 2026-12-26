// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <QByteArray>
#include <QList>
#include <QString>
#include <functional>

namespace studio::chat {
struct Line {
    QString user;
    QString text;
    QString key;
};
struct Packet {
    QList<Line> lines;
    bool authenticated=false;
    bool denied=false;
    bool pong=false;
    int events=0;
};
QByteArray frame(quint32 operation,const QByteArray &data,quint16 version=1);
bool unpack(const QByteArray &data,Packet &result);
struct Client {
    std::function<bool()> cancelled;
    std::function<void(QString,bool)> status;
    std::function<void(QList<Line>)> messages;
    std::function<void()> heartbeat;
    std::function<void(int)> received;
};
// Caller owns the worker thread. No login material is accepted by this interface.
void subscribe(qint64 room,const Client &client);
}
