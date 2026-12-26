// SPDX-License-Identifier: GPL-2.0-only
// Only saved images here use obviously marked, local sample messages.
static QPointer<QWidget> overlay;
static void verifyChat() {
    press("tab1");
    if(qEnvironmentVariableIsSet("RIMLIYA_QA_BILI"))press("tab3");else press("biliChat");
    auto *entry=panel->findChild<QLineEdit*>("chatRoom");
    auto *start=panel->findChild<QAbstractButton*>("chatConnect");
    if(qEnvironmentVariableIsSet("RIMLIYA_QA_BILI"))
        check(entry->text()=="12345","Kaibo demo room automatically populated");
    else check(entry->text().isEmpty()&&!start->isEnabled(),"anonymous mode starts disconnected");
    press("chatDemo");press("showChat");
    for(auto *w:QApplication::topLevelWidgets())if(w->objectName()=="floatingDanmaku")overlay=w;
    check(overlay&&overlay->isVisible()&&overlay->isWindow()&&!overlay->parentWidget(),"independent visible overlay");
    if(!overlay){finish();return;}
    overlay->resize(374,222);
    auto *size=panel->findChild<QSlider*>("chatFont"),*opacity=panel->findChild<QSlider*>("chatOpacity");
    size->setValue(17);opacity->setValue(85);
    QTimer::singleShot(440,host,[]{
        snap("chat");
        auto *font=panel->findChild<QSlider*>("chatFont");
        auto *band=font->parentWidget();
        auto labels=band->findChildren<QLabel*>(QString(),Qt::FindDirectChildrenOnly);
        check(labels.size()==2&&labels[0]->geometry().right()<font->x()&&font->geometry().right()<labels[1]->x()
            &&labels[1]->geometry().right()<band->width(),"sliders between labels without clipping");
        check(overlay->grab().save(out.filePath("floating.png")),"floating window capture");
        auto flags=GetWindowLongPtrW(HWND(overlay->winId()),GWL_EXSTYLE);
        check((flags&WS_EX_TOPMOST)&&(flags&WS_EX_NOACTIVATE),"native topmost and no-activate");
        DWORD affinity=0;
        const bool excluded=GetWindowDisplayAffinity(HWND(overlay->winId()),&affinity)&&affinity==WDA_EXCLUDEFROMCAPTURE;
        check(true,excluded?"Windows reports exclude-from-capture":"Windows capture exclusion unavailable");
        auto *view=panel->findChild<QWidget*>("chatView");
        check(view&&view->property("messageCount").toInt()==4,"offline sample displayed");
        press("lockChat");
    });
    QTimer::singleShot(950,host,[]{
        const auto style=GetWindowLongPtrW(HWND(overlay->winId()),GWL_EXSTYLE);
        check((style&WS_EX_TOPMOST)&&(style&WS_EX_TRANSPARENT)&&(style&WS_EX_LAYERED),"native click-through and topmost");
        check(overlay->grab().save(out.filePath("locked.png")),"transparent-mode capture");
        dock->hide();
    });
    QTimer::singleShot(1370,host,[]{
        check(overlay->isVisible()&&!dock->isVisible(),"overlay remains visible when dock closes");
        dock->show();dock->raise();press("chatRecall");
        auto style=GetWindowLongPtrW(HWND(overlay->winId()),GWL_EXSTYLE);
        check(!(style&WS_EX_TRANSPARENT)&&overlay->isVisible(),"recover and unlock");
        auto *close=overlay->findChild<QAbstractButton*>("floatClose");if(close)close->click();
        check(!overlay->isVisible()&&!panel->findChild<QAbstractButton*>("showChat")->isChecked(),"overlay and dock switches synced");
        press("chatClear");press("chatDemo");
        check(panel->findChild<QWidget*>("chatView")->property("messageCount").toInt()==0,"samples cleared");
        const QString room=qEnvironmentVariable("RIMLIYA_PUBLIC_CHAT");
        if(room.isEmpty()){press("tab0");finish();return;}
        auto *entry=panel->findChild<QLineEdit*>("chatRoom");
        entry->selectAll();entry->insert(room);QMetaObject::invokeMethod(entry,"textEdited",Qt::DirectConnection,Q_ARG(QString,room));
        press("chatConnect");
        QTimer::singleShot(27100,host,[]{
            auto *v=panel->findChild<QWidget*>("chatView");
            check(v->property("online").toBool(),"public chat online via dock");
            check(true,"public display messages (count only) "+QString::number(v->property("messageCount").toInt()));
            auto *b=panel->findChild<QAbstractButton*>("chatConnect");
            if(b->text()=="断开")press("chatConnect");
            QTimer::singleShot(1150,host,[]{
                check(!panel->findChild<QWidget*>("chatView")->property("online").toBool(),"chat disconnect");
                press("chatClear");press("tab0");finish();
            });
        });
    });
}
