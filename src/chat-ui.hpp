// SPDX-License-Identifier: GPL-2.0-only
#pragma once
class QVBoxLayout;
class QWidget;
namespace kaibo { class LiveController; }
namespace studio {
void createChatPage(QVBoxLayout *page,kaibo::LiveController *controller);
void closeChatWindow(QWidget *panel);
}
