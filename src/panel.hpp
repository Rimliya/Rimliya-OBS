// SPDX-License-Identifier: GPL-2.0-only
#pragma once
#include <QString>
class QWidget;
namespace kaibo { class LiveController; }
struct Capabilities {
    QString ndiVersion;
    bool spoutVideo = false;
};
QWidget *createPanel(kaibo::LiveController *, const Capabilities &);
QWidget *buildBili(kaibo::LiveController *, QWidget *);
void stopBili(bool);
bool startSpoutModule();
void stopSpoutModule(bool);
bool spout_output_start(const char *);
bool spout_output_active();
void spout_output_stop();
QString startNdiModule();
void stopNdiModule();
bool outputsReady();
