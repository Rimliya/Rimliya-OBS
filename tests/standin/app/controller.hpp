// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <QObject>

namespace kaibo {
class LiveController final : public QObject {
    Q_OBJECT
public:
    enum class Auth { SignedOut, SignedIn };
    struct State { Auth auth=Auth::SignedOut; qint64 roomId=0; };
    const State &state() const {return fixture;}
signals:
    void changed();
private:
    State fixture;
};
}
