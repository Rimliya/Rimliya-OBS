// SPDX-License-Identifier: GPL-2.0-only
// Test only. NDI_CONFIG_DIR restricts the SDK to loopback, a temporary private
// group and a per-run test machine name. Only a generated color is transmitted.
static void loopNdi(){
    const auto key=qEnvironmentVariable("RIMLIYA_QA_NDI");
    const auto local=QDir(QCoreApplication::applicationDirPath()+"/../../ndi-test").canonicalPath();
    if(key.isEmpty()||local.isEmpty()||local!=QDir(qEnvironmentVariable("NDI_CONFIG_DIR")).canonicalPath()){
        check(false,"missing loopback configuration");finish();return;
    }
    press("tab2");
    for(int i=1;i<3;i++){
        press(QString("channel%1").arg(i));change(i,i==1?"RIMTESTPGM":"RIMTESTPVW");
        panel->findChild<QLineEdit*>(QString("groups%1").arg(i))->setText(key);
    }
    press("saveRoutes");press("tab0");press("route1");
    QTimer::singleShot(1900,host,[key]{
        check(outputActive("NDI Main Output"),"NDI main output started");
        auto *cfg=obs_data_create();
        obs_data_set_string(cfg,"ndi_source_name",(key+" (RIMTESTPGM)").toUtf8().constData());
        receiver=obs_source_create_private("ndi_source","QA-local-only",cfg);
        obs_data_release(cfg);
        if(receiver){obs_source_inc_showing(receiver);obs_source_inc_active(receiver);}
        check(receiver,"NDI private receiver created");
    });
    QTimer::singleShot(7200,host,[]{
        const auto w=receiver?obs_source_get_width(receiver):0,h=receiver?obs_source_get_height(receiver):0;
        check(w==1920&&h==1080,QString("NDI receiver %1 x %2").arg(w).arg(h));
        if(w==1920&&h==1080){
            auto c=readReceiver();check(c.isValid()&&c.red()>150&&c.blue()<80,"NDI red "+c.name());
        }
        if(receiver){obs_source_dec_active(receiver);obs_source_dec_showing(receiver);obs_source_release(receiver);receiver=nullptr;}
        if(outputActive("NDI Main Output"))press("route1");
    });
    QTimer::singleShot(8950,host,[]{
        check(!outputActive("NDI Main Output"),"NDI main stopped");press("route2");
    });
    QTimer::singleShot(11500,host,[]{
        auto *o=obs_get_output_by_name("NDI Preview Output");
        check(o&&obs_output_active(o)&&obs_output_get_total_frames(o)>45,"NDI preview frames");
        obs_output_release(o);
        snap("preview-output");if(outputActive("NDI Preview Output"))press("route2");
    });
    QTimer::singleShot(13600,host,[]{
        check(!outputActive("NDI Preview Output"),"NDI preview stopped");
        obs_sceneitem_remove(colorItem);obs_source_release(swatch);swatch=nullptr;
        QTimer::singleShot(400,host,finish);
    });
}
