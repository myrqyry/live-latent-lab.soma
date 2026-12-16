#include <obs-module.h>
#include <obs-frontend-api.h>
#include <QApplication>
#include <QMainWindow>
#include <QDockWidget>
#include <QTabWidget>
#include <QCheckBox>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QStackedWidget>
#include <QComboBox>
#include <QSpinBox>
#include <QSlider>
#include <QMouseEvent>
#include <QPushButton>
#include <QLabel>
#include <QTimer>
#include <QEventLoop>
#include <QTest>
#include <QTemporaryDir>
#include <QFileDialog>
#include <QDialogButtonBox>
#include <QImage>
#include <QTcpServer>
#include <QTcpSocket>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <util/bmem.h>

OBS_DECLARE_MODULE()
static bool exited=false;
static void check(const char *name,bool ok){blog(ok?LOG_INFO:LOG_ERROR,"FBPROBE %s=%d",name,ok);}
static bool until(const std::function<bool()> &fn,int ms=4000){
    for(int i=0;i<ms;i+=50){if(fn())return true;QTest::qWait(50);}return fn();
}
static bool pixel(){
    calldata_t d;calldata_init(&d);calldata_set_int(&d,"x",10);calldata_set_int(&d,"y",10);
    bool ok=proc_handler_call(obs_get_proc_handler(),"soma_framebuffer_get_pixel",&d) &&
        calldata_int(&d,"r")>240 && calldata_int(&d,"g")<10 && calldata_int(&d,"b")<10;
    calldata_free(&d);return ok;
}
static bool masked(){
    QTemporaryDir dir;
    if(!dir.isValid())return false;
    QImage img(2,1,QImage::Format_RGBA8888);
    img.setPixelColor(0,0,QColor(255,0,0,255));
    img.setPixelColor(1,0,QColor(0,0,255,0));
    auto path=dir.filePath("mask.png");
    if(!img.save(path))return false;
    calldata_t d;calldata_init(&d);
    calldata_set_string(&d,"id","fixture");
    calldata_set_string(&d,"path",qPrintable(path));
    bool ok=proc_handler_call(obs_get_proc_handler(),"soma_framebuffer_load_reference",&d)&&calldata_int(&d,"success")==1;
    calldata_clear(&d);calldata_set_string(&d,"ref_id","fixture");
    calldata_set_int(&d,"x",0);calldata_set_int(&d,"y",0);calldata_set_int(&d,"w",2);calldata_set_int(&d,"h",1);
    ok=ok&&proc_handler_call(obs_get_proc_handler(),"soma_framebuffer_compare_region",&d)&&calldata_float(&d,"similarity")<1;
    ok=ok&&proc_handler_call(obs_get_proc_handler(),"soma_framebuffer_compare_region_masked",&d)&&calldata_float(&d,"similarity")==1;
    calldata_clear(&d);calldata_set_string(&d,"id","fixture");
    proc_handler_call(obs_get_proc_handler(),"soma_framebuffer_unload_reference",&d);
    calldata_free(&d);return ok;
}
static bool legacy_ready(){
    calldata_t d;calldata_init(&d);
    bool ok=proc_handler_call(obs_get_proc_handler(),"framebuffer_is_ready",&d) && calldata_int(&d,"ready")==1;
    calldata_free(&d);return ok;
}
static QJsonObject observation(){
    calldata_t d;calldata_init(&d);
    QJsonObject result;
    if(proc_handler_call(obs_get_proc_handler(),"soma_framebuffer_observation_v1",&d))
        result=QJsonDocument::fromJson(calldata_string(&d,"json")).object();
    calldata_free(&d);return result;
}
static QJsonObject watchers(){
    calldata_t d;calldata_init(&d);
    QJsonObject result;
    if(proc_handler_call(obs_get_proc_handler(),"soma_visual_watchers_v1",&d))
        result=QJsonDocument::fromJson(calldata_string(&d,"json")).object();
    calldata_free(&d);return result;
}
static QJsonArray captureStats(){
    calldata_t d;calldata_init(&d);QJsonArray rows;
    if(proc_handler_call(obs_get_proc_handler(),"soma_visual_capture_stats_v1",&d))
        rows=QJsonDocument::fromJson(calldata_string(&d,"json")).array();
    calldata_free(&d);return rows;
}
static bool states(const QString &state,int count=3){
    auto rows=watchers().value("watchers").toArray();
    if(rows.size()!=count)return false;
    for(auto row:rows)if(row.toObject().value("state")!=state)return false;
    return true;
}
static void setColor(obs_source_t *source,long long color){
    auto *settings=obs_data_create();obs_data_set_int(settings,"color",color);
    obs_source_update(source,settings);obs_data_release(settings);
}
static bool ready(){
    calldata_t d;calldata_init(&d);
    const bool ok=proc_handler_call(obs_get_proc_handler(),"soma_framebuffer_is_ready",&d) && calldata_int(&d,"ready")==1;
    calldata_free(&d);return ok;
}
static QString collection(){
    char *p=obs_frontend_get_current_scene_collection();auto s=QString::fromUtf8(p);bfree(p);return s;
}
static bool selectView(QTabWidget *tabs,const QString &name){
    if(!tabs)return false;
    for(int i=0;i<tabs->count();++i){
        auto *selector=tabs->widget(i)->findChild<QComboBox *>("soma-workspace-view");
        if(!selector)continue;
        const int at=selector->findText(name);
        if(at>=0){tabs->setCurrentIndex(i);selector->setCurrentIndex(at);return true;}
    }
    return false;
}
static bool copilotVisual(QDockWidget *dock,QTabWidget *tabs,const QString &uuid){
    QTcpServer server;
    if(!server.listen(QHostAddress::LocalHost))return false;
    bool advertised=false,receipt=false,authorAdvertised=false,authorMetadata=false,noGrant=false;
    int requests=0;
    QObject::connect(&server,&QTcpServer::newConnection,&server,[&]{
        auto *socket=server.nextPendingConnection();
        QObject::connect(socket,&QTcpSocket::readyRead,&server,[&,socket]{
            if(socket->property("answered").toBool())return;
            auto bytes=socket->property("request").toByteArray()+socket->readAll();
            socket->setProperty("request",bytes);
            const int split=bytes.indexOf("\r\n\r\n");
            if(split<0)return;
            int len=0;
            for(auto line:bytes.left(split).split('\n')){
                if(line.toLower().startsWith("content-length:"))
                    len=line.mid(15).trimmed().toInt();
            }
            if(len<0 || len>200000 || bytes.size()<split+4+len)return;
            socket->setProperty("answered",true);
            QByteArray body=R"({"data":[{"id":"visual-fixture"}]})";
            if(bytes.startsWith("POST /v1/chat/completions ")){
                ++requests;
                const auto req=QJsonDocument::fromJson(bytes.mid(split+4,len)).object();
                const auto msgs=req.value("messages").toArray();
                const auto last=msgs.last().toObject();
                if(last.value("role")=="tool"){
                    const auto data=QJsonDocument::fromJson(last.value("content").toString().toUtf8()).object();
                    const auto rgb=data.value("rgb").toArray();
                    receipt=last.value("tool_call_id")=="visual-1" && data.value("family")=="Visual" &&
                        data.value("status")=="received" && data.value("source_uuid")==uuid &&
                        rgb.size()==3 && rgb[0].toDouble()>240 && rgb[2].toDouble()<10 &&
                        !data.contains("pixels") && !data.contains("image_url");
                    body=receipt?R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"VISUAL_FIXTURE_OK"}}]})":
                        R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"BAD_VISUAL_RECEIPT"}}]})";
                }else if(last.value("content").toString().startsWith("Create a visual watcher")){
                    bool offered=false;
                    for(const auto &row:req.value("tools").toArray())
                        if(row.toObject().value("function").toObject().value("name")=="create_visual_watcher")offered=true;
                    const auto policy=msgs.first().toObject().value("content").toString();
                    const auto at=policy.indexOf("Current catalog: ");
                    const auto catalog=QJsonDocument::fromJson(policy.mid(at+17).toUtf8()).object().value("visual_authoring").toObject();
                    if(!offered){
                        noGrant=catalog.isEmpty();
                        body=R"({"choices":[{"finish_reason":"stop","message":{"role":"assistant","content":"VISUAL_NO_GRANT"}}]})";
                    }else{
                        authorAdvertised=true;
                        authorMetadata=catalog.value("target")=="v1"&&catalog.value("modes").toArray().contains("color")&&
                            catalog.value("region").toArray().size()==4&&catalog.value("baseline_rgb").toArray()[0].toInt()>240&&
                            !catalog.contains("pixels")&&!catalog.contains("descriptor")&&!catalog.contains("token");
                        body=R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"author-1","type":"function","function":{"name":"create_visual_watcher","arguments":"{\"target\":\"v1\",\"value\":{\"name\":\"Chat red\",\"mode\":\"color\",\"enter\":95,\"leave\":85,\"confirm\":2}}"}}]}}]})";
                    }
                }else{
                    for(const auto &row:req.value("tools").toArray()){
                        auto fn=row.toObject().value("function").toObject();
                        if(fn.value("name")=="read_perception")
                            advertised=fn.value("parameters").toObject().value("properties").toObject()
                                .value("family").toObject().value("enum").toArray().contains("Visual");
                    }
                    body=R"({"choices":[{"finish_reason":"tool_calls","message":{"role":"assistant","tool_calls":[{"id":"visual-1","type":"function","function":{"name":"read_perception","arguments":"{\"family\":\"Visual\"}"}}]}}]})";
                }
            }
            socket->write("HTTP/1.1 200 OK\r\nContent-Type: application/json\r\nConnection: close\r\nContent-Length: "+
                QByteArray::number(body.size())+"\r\n\r\n"+body);
            socket->disconnectFromHost();
        });
        QObject::connect(socket,&QTcpSocket::disconnected,socket,&QObject::deleteLater);
    });
    if(!selectView(tabs,"Connections"))return false;
    auto *port=dock->findChild<QSpinBox *>("soma-generation-port");
    auto *model=dock->findChild<QLineEdit *>("soma-generation-model");
    auto *handoff=dock->findChild<QPushButton *>("soma-server-external");
    auto *composer=dock->findChild<QPlainTextEdit *>("soma-copilot-composer");
    auto *send=dock->findChild<QPushButton *>("soma-copilot-send");
    auto *tools=dock->findChild<QCheckBox *>("soma-copilot-tools");
    if(!port || !model || !handoff || !composer || !send || !tools)return false;
    port->setValue(server.serverPort());model->setText("visual-fixture");
    if(!handoff->isEnabled())return false;
    handoff->click();tools->setChecked(true);
    composer->setPlainText("Read the selected visual region color.");
    if(!until([&]{return send->isEnabled();}))return false;
    send->click();
    const bool answered=until([&]{
        for(auto *label:dock->findChildren<QLabel *>("soma-copilot-message"))
            if(label->text().contains("VISUAL_FIXTURE_OK"))return true;
        return false;
    },7000);
    const bool baseOk=answered&&advertised&&receipt&&requests==2;
    auto *grant=dock->findChild<QCheckBox *>("soma-visual-share-region");
    auto *arm=dock->findChild<QPushButton *>("soma-watcher-arm");
    auto *remove=dock->findChild<QPushButton *>("soma-watcher-remove");
    auto *source=obs_get_source_by_uuid(uuid.toUtf8().constData());
    if(!baseOk||!grant||!arm||!remove||!source){if(source)obs_source_release(source);return false;}
    auto ask=[&]{
        composer->setPlainText("Create a visual watcher for this red result.");
        if(!until([&]{return send->isEnabled();}))return false;
        send->click();return true;
    };
    auto card=[&]()->QPushButton*{
        for(auto *b:dock->findChildren<QPushButton *>("soma-copilot-apply"))
            if(!b->isHidden()&&b->isEnabled())return b;
        return nullptr;
    };
    grant->setChecked(false);
    check("author_no_grant",ask()&&until([&]{
        for(auto *label:dock->findChildren<QLabel *>("soma-copilot-message"))
            if(label->text().contains("VISUAL_NO_GRANT"))return noGrant;
        return false;
    })&&watchers().value("watchers").toArray().isEmpty());
    grant->setChecked(true);
    check("author_review_only",ask()&&until([&]{return card()!=nullptr;})&&authorAdvertised&&authorMetadata&&watchers().value("watchers").toArray().isEmpty());
    grant->setChecked(false);grant->setChecked(true);
    if(auto *b=card())b->click();
    QTest::qWait(150);
    check("author_stale_refused",watchers().value("watchers").toArray().isEmpty());
    const bool proposed=ask()&&until([&]{return card()!=nullptr;});
    setColor(source,0xffff0000);QTest::qWait(400);
    if(proposed)if(auto *b=card())b->click();
    const auto rows=watchers().value("watchers").toArray();
    check("author_saved_disarmed",proposed&&rows.size()==1&&rows[0].toObject().value("name")=="Chat red"&&rows[0].toObject().value("state")=="disarmed");
    selectView(tabs,"Perception");
    auto *views=dock->findChild<QTabWidget *>("soma-perception-views");if(views)views->setCurrentIndex(1);
    arm->click();
    const bool frozenBaseline=until([]{return states("lost",1);})&&watchers().value("events").toArray().isEmpty();
    setColor(source,0xff0000ff);
    check("author_frozen_baseline",frozenBaseline&&until([]{return states("matched",1);})&&watchers().value("events").toArray().size()==1);
    if(arm->isChecked())arm->click();
    if(remove->isEnabled())remove->click();
    check("author_cleanup",watchers().value("watchers").toArray().isEmpty());
    obs_source_release(source);
    return baseOk;
}
static void run(){
    auto *main=static_cast<QMainWindow *>(obs_frontend_get_main_window());
    auto *dock=main->findChild<QDockWidget *>("live-latent-lab-soma.native-dock");
    check("dock_registered",dock!=nullptr);
    if(!dock){main->close();return;}
    dock->show();dock->resize(520,700);
    auto *tabs=dock->findChild<QTabWidget *>("soma-workspaces");
    auto *views=dock->findChild<QTabWidget *>("soma-perception-views");
    bool selected=false;
    if(tabs && views){
        for(int i=0;i<tabs->count();++i){
            auto *selector=tabs->widget(i)->findChild<QComboBox *>("soma-workspace-view");
            if(!selector)continue;
            int at=selector->findText("Perception");
            if(at<0)continue;
            tabs->setCurrentIndex(i);selector->setCurrentIndex(at);
            views->setCurrentIndex(1);selected=views->tabText(1)=="Visual";break;
        }
    }
    check("embedded_visual",selected && !main->findChild<QDockWidget *>("framebridge.inspector") == !qEnvironmentVariableIsSet("FB_COEXIST"));
    QTest::qWait(150);
    auto *combo=dock->findChild<QComboBox *>("framebridge.source");
    auto *w=dock->findChild<QSpinBox *>("framebridge.width"),*h=dock->findChild<QSpinBox *>("framebridge.height"),*hz=dock->findChild<QSpinBox *>("framebridge.rate");
    auto *apply=dock->findChild<QPushButton *>("framebridge.apply");
    auto *status=dock->findChild<QLabel *>("framebridge.status"),*roi=dock->findChild<QLabel *>("framebridge.region");
    auto *canvas=dock->findChild<QWidget *>("framebridge.canvas");
    check("widgets",combo&&w&&h&&hz&&apply&&status&&roi&&canvas);
    if(!combo||!w||!h||!hz||!apply||!status||!roi||!canvas){main->close();return;}
    if(!qEnvironmentVariableIsSet("FB_RESTART")){
        check("initial_idle",!ready());
        auto *scene=obs_frontend_get_current_scene();
        auto *settings=obs_data_create();
        obs_data_set_int(settings,"color",0xff0000ff);
        obs_data_set_int(settings,"width",128);obs_data_set_int(settings,"height",72);
        auto *source=obs_source_create("color_source_v3","Inspector red",settings,nullptr);
        obs_data_release(settings);
        check("fixture",scene&&source);
        if(scene&&source){
            obs_scene_add(obs_scene_from_source(scene),source);
            for(auto *b:dock->findChildren<QPushButton *>())if(b->text()=="Refresh")b->click();
            auto uuid=QString::fromUtf8(obs_source_get_uuid(source));
            check("source_list",combo->findData(uuid)>0);
            combo->setCurrentIndex(combo->findData(uuid));w->setValue(128);h->setValue(72);hz->setValue(10);apply->click();
            check("actual_pixels",until([]{return ready()&&pixel();}));
            check("legacy_ownership",legacy_ready()!=qEnvironmentVariableIsSet("FB_COEXIST"));
            check("masked_reference",masked());
            check("live_status",until([&]{return status->text().contains("Ready")&&status->text().contains("10 Hz");}));
            auto *captureA=dock->findChild<QPushButton *>("framebridge.compareA");
            auto *compareB=dock->findChild<QPushButton *>("framebridge.compareB");
            auto *clearA=dock->findChild<QPushButton *>("framebridge.compareClear");
            check("compare_controls",captureA&&compareB&&clearA&&captureA->isEnabled()&&!compareB->isEnabled());
            if(captureA&&compareB&&clearA){
                captureA->click();
                check("compare_a_captured",compareB->isEnabled());
                setColor(source,0xffff0000);
                check("compare_b_changed",until([]{return ready()&&!pixel();}));
                QTest::qWait(200);
                compareB->click();
                auto *dialog=dock->findChild<QDialog *>("framebridge.compareDialog");
                auto *wipe=dialog?dialog->findChild<QSlider *>("framebridge.compareWipe"):nullptr;
                auto *view=dialog?dialog->findChild<QWidget *>("framebridge.compareCanvas"):nullptr;
                bool split=false,ends=false;
                if(view&&wipe){
                    wipe->setValue(50);QTest::qWait(100);
                    auto image=view->grab().toImage();
                    auto a=image.pixelColor(image.width()/4,image.height()/2),b=image.pixelColor(image.width()*3/4,image.height()/2);
                    split=a.red()>240&&a.blue()<10&&b.blue()>240&&b.red()<10;
                    if(qEnvironmentVariableIsSet("SOMA_COMPARE_SCREENSHOT"))dialog->grab().save(qEnvironmentVariable("SOMA_COMPARE_SCREENSHOT"));
                    wipe->setValue(0);QTest::qWait(50);auto bOnly=view->grab().toImage();
                    wipe->setValue(100);QTest::qWait(50);auto aOnly=view->grab().toImage();
                    ends=bOnly.pixelColor(bOnly.width()/2,bOnly.height()/2).blue()>240&&aOnly.pixelColor(aOnly.width()/2,aOnly.height()/2).red()>240;
                }
                check("compare_real_split",split);
                check("compare_wipe_endpoints",ends);
                auto *mode=dialog?dialog->findChild<QComboBox *>("framebridge.compareMode"):nullptr;
                auto *zoom=dialog?dialog->findChild<QComboBox *>("framebridge.compareZoom"):nullptr;
                auto *readout=dialog?dialog->findChild<QLabel *>("framebridge.comparePixel"):nullptr;
                check("compare_inspection_controls",mode&&zoom&&readout&&mode->findData("difference")>=0&&zoom->findData(2)>=0);
                bool delta=false,zoomed=false,pixels=false,panned=false;
                if(mode&&zoom&&readout&&view&&wipe){
                    mode->setCurrentIndex(mode->findData("difference"));QTest::qWait(100);
                    auto image=view->grab().toImage();
                    delta=image.pixelColor(image.width()/2,image.height()/2)==QColor(255,255,255);
                    zoom->setCurrentIndex(zoom->findData(2));QTest::qWait(100);
                    mode->setCurrentIndex(mode->findData("wipe"));wipe->setValue(50);QTest::qWait(100);
                    image=view->grab().toImage();
                    auto a=image.pixelColor(image.width()/4,10),b=image.pixelColor(image.width()*3/4,10);
                    zoomed=a.red()>240&&a.blue()<10&&b.blue()>240&&b.red()<10;
                    QTest::mouseMove(view,view->rect().center());
                    pixels=until([&]{return readout->text().contains("A: 255, 0, 0, 255")&&readout->text().contains("B: 0, 0, 255, 255")&&readout->text().contains("Δ: 255, 0, 255, 0");});
                    auto beforePan=readout->text().section('\n',0,0);
                    const auto center=view->rect().center();
                    // Explicit widget-local delivery keeps Xvfb's synthetic pointer
                    // motion from being coalesced or routed to the host window.
                    auto mouse=[&](QEvent::Type type,QPoint pos,Qt::MouseButton button,Qt::MouseButtons held){
                        QMouseEvent event(type,QPointF(pos),QPointF(view->mapToGlobal(pos)),button,held,Qt::NoModifier);
                        QApplication::sendEvent(view,&event);
                    };
                    mouse(QEvent::MouseButtonPress,center,Qt::LeftButton,Qt::LeftButton);
                    mouse(QEvent::MouseMove,center+QPoint(view->width()/5,0),Qt::NoButton,Qt::LeftButton);
                    mouse(QEvent::MouseButtonRelease,center+QPoint(view->width()/5,0),Qt::LeftButton,Qt::NoButton);
                    mouse(QEvent::MouseMove,center,Qt::NoButton,Qt::NoButton);QTest::qWait(80);
                    blog(LOG_INFO,"COMPARE_PAN before=%s after=%s",qPrintable(beforePan),qPrintable(readout->text().section('\n',0,0)));
                    panned=readout->text().startsWith("X ")&&readout->text().section('\n',0,0)!=beforePan&&readout->text().contains("Δ: 255, 0, 255, 0");
                    if(qEnvironmentVariableIsSet("SOMA_COMPARE_SCREENSHOT")){
                        auto path=qEnvironmentVariable("SOMA_COMPARE_SCREENSHOT");
                        dialog->grab().save(path+".zoom.png");
                        zoom->setCurrentIndex(zoom->findData(1));mode->setCurrentIndex(mode->findData("difference"));QTest::qWait(80);
                        dialog->grab().save(path+".difference.png");
                    }
                }
                check("compare_difference_pixels",delta);
                check("compare_shared_zoom",zoomed);
                check("compare_pixel_readout",pixels);
                check("compare_pan",panned);
                if(dialog)dialog->close();
                clearA->click();check("compare_clear",!compareB->isEnabled());
                setColor(source,0xff0000ff);until([]{return ready()&&pixel();});QTest::qWait(200);
                captureA->click();compareB->click();
                auto *sameDialog=dock->findChild<QDialog *>("framebridge.compareDialog");
                auto *sameMode=sameDialog?sameDialog->findChild<QComboBox *>("framebridge.compareMode"):nullptr;
                auto *sameView=sameDialog?sameDialog->findChild<QWidget *>("framebridge.compareCanvas"):nullptr;
                bool zero=false;
                if(sameMode&&sameView){sameMode->setCurrentIndex(sameMode->findData("difference"));QTest::qWait(100);auto image=sameView->grab().toImage();zero=image.pixelColor(image.width()/2,image.height()/2)==QColor(0,0,0);}
                check("compare_identical_black",zero);
                if(sameDialog)sameDialog->close();
                w->setValue(64);h->setValue(36);apply->click();
                check("compare_size_guard",until([&]{return ready()&&captureA->isEnabled()&&!compareB->isEnabled()&&clearA->isEnabled();}));
                w->setValue(128);h->setValue(72);apply->click();
                check("compare_size_restored",until([&]{return ready()&&pixel()&&compareB->isEnabled();}));
                clearA->click();
            }else for(const auto *name:{"compare_a_captured","compare_b_changed","compare_real_split","compare_wipe_endpoints","compare_clear","compare_size_guard","compare_size_restored","compare_inspection_controls","compare_difference_pixels","compare_shared_zoom","compare_pixel_readout","compare_identical_black","compare_pan"})check(name,false);
            QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,canvas->rect().center()-QPoint(12,8));
            QTest::mouseMove(canvas,canvas->rect().center()+QPoint(12,8));
            QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,canvas->rect().center()+QPoint(12,8));
            check("roi_selection",roi->text().contains("×"));
            auto *grant=dock->findChild<QCheckBox *>("soma-visual-share-region");
            check("visual_private_default",grant && !grant->isChecked() &&
                observation().value("status")=="not-authorized");
            if(grant)grant->setChecked(true);
            auto evidence=observation();
            check("visual_numeric_observation",evidence.value("status")=="received" &&
                evidence.value("rgb").toArray().size()==3 &&
                evidence.value("rgb").toArray()[0].toDouble()>240 &&
                evidence.value("rgb").toArray()[2].toDouble()<10 &&
                evidence.value("source_uuid")==uuid && !evidence.contains("pixels"));
            views->setCurrentIndex(0);QTest::qWait(200);
            check("visual_hidden_read",observation().value("status")=="received");
            check("copilot_visual_roundtrip",copilotVisual(dock,tabs,uuid));
            selectView(tabs,"Perception");
            views->setCurrentIndex(1);QTest::qWait(150);
            if(grant)grant->setChecked(false);
            check("visual_revoke",observation().value("status")=="not-authorized");
            auto *refName=dock->findChild<QLineEdit *>("soma-reference-name");
            auto *refList=dock->findChild<QComboBox *>("soma-reference-list");
            auto *crop=dock->findChild<QPushButton *>("soma-reference-crop");
            auto *import=dock->findChild<QPushButton *>("soma-reference-import");
            auto *use=dock->findChild<QPushButton *>("soma-reference-watcher");
            auto *removeRef=dock->findChild<QPushButton *>("soma-reference-remove");
            check("reference_controls",refName&&refList&&crop&&import&&use&&removeRef);
            if(refName&&refList&&crop&&import&&use&&removeRef){
                refName->setText("Red crop");crop->click();
                check("reference_crop_saved",refList->count()==1&&refList->currentText()=="Red crop");
                QTemporaryDir dir;
                QImage icon(4,4,QImage::Format_RGBA8888);icon.fill(QColor(0,0,255,0));
                for(int y=0;y<2;++y)for(int x=0;x<4;++x)icon.setPixelColor(x,y,QColor(255,0,0,255));
                auto path=dir.filePath("icon.png");
                bool saved=icon.save(path);
                refName->setText("Masked red");
                QTimer::singleShot(100,dock,[path]{
                    if(auto *file=qobject_cast<QFileDialog *>(QApplication::activeModalWidget())){
                        file->selectFile(path);
                        static_cast<QDialog *>(file)->accept();
                    }
                });
                if(saved)import->click();
                check("reference_png_import",saved&&refList->count()==2&&refList->currentText()=="Masked red");
                auto *editMask=dock->findChild<QPushButton *>("soma-reference-mask");
                auto *preview=dock->findChild<QLabel *>("soma-reference-preview");
                bool edited=false;
                QTimer::singleShot(100,dock,[&]{
                    auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    auto *grid=dialog?dialog->findChild<QWidget *>("soma-mask-canvas"):nullptr;
                    auto *count=dialog?dialog->findChild<QLabel *>("soma-mask-count"):nullptr;
                    if(!grid||!count){if(dialog)dialog->reject();return;}
                    const int side=qMin(grid->width(),grid->height());
                    const auto pt=grid->rect().center()-QPoint(side*3/8,side*3/8);
                    QTest::mouseClick(grid,Qt::LeftButton,Qt::NoModifier,pt);
                    edited=count->text().startsWith("7 / 16");
                    dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
                });
                if(editMask&&editMask->isEnabled())editMask->click();
                const auto maskedPreview=preview?preview->pixmap().toImage():QImage();
                check("reference_mask_edit",edited&&!maskedPreview.isNull()&&maskedPreview.pixelColor(6,6).alpha()==0);
                QTimer::singleShot(100,dock,[&]{
                    auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                    auto *grid=dialog?dialog->findChild<QWidget *>("soma-mask-canvas"):nullptr;
                    if(grid){
                        const int side=qMin(grid->width(),grid->height());
                        QTest::mouseClick(grid,Qt::LeftButton,Qt::NoModifier,grid->rect().center()-QPoint(side*3/8,side*3/8));
                    }
                    if(dialog)dialog->reject();
                });
                if(editMask&&editMask->isEnabled())editMask->click();
                check("reference_mask_cancel",preview&&preview->pixmap().toImage()==maskedPreview);

            }
            auto *name=dock->findChild<QLineEdit *>("soma-watcher-name");
            auto *saveColor=dock->findChild<QPushButton *>("soma-watcher-color");
            auto *savePattern=dock->findChild<QPushButton *>("soma-watcher-pattern");
            auto *arm=dock->findChild<QPushButton *>("soma-watcher-arm");
            check("watcher_controls",name&&saveColor&&savePattern&&arm);
            if(name&&saveColor&&savePattern&&arm){
                name->setText("Red color");saveColor->click();
                name->setText("Red pattern");savePattern->click();
                if(use&&refList&&removeRef){
                    name->setText("Masked icon");use->click();
                    check("reference_watcher_created",watchers().value("watchers").toArray().size()==3);
                    removeRef->click();
                    check("reference_removal_keeps_watcher",refList->count()==1&&watchers().value("watchers").toArray().size()==3);
                }
                check("watcher_saved",watchers().value("watchers").toArray().size()==3&&!watchers().value("armed").toBool());
                arm->click();
                check("watcher_baseline",until([]{return states("matched");})&&watchers().value("events").toArray().isEmpty());
                const auto epoch=watchers().value("epoch");
                views->setCurrentIndex(0);
                setColor(source,0xffff0000);
                QTest::qWait(1100);
                auto lost=watchers();
                check("watcher_hidden_lost",states("lost")&&lost.value("events").toArray().size()==3&&lost.value("epoch")==epoch);
                setColor(source,0xff0000ff);
                check("watcher_match_edge",until([]{return states("matched")&&watchers().value("events").toArray().size()==6;}));
                QTest::qWait(500);
                check("watcher_no_repeat",watchers().value("events").toArray().size()==6);
                views->setCurrentIndex(1);
                arm->click();
                check("watcher_disarm",!watchers().value("armed").toBool()&&watchers().value("events").toArray().isEmpty()&&watchers().value("epoch")!=epoch);
            }
            auto *secondSettings=obs_data_create();
            obs_data_set_int(secondSettings,"color",0xff0000ff);
            obs_data_set_int(secondSettings,"width",128);obs_data_set_int(secondSettings,"height",72);
            auto *second=obs_source_create("color_source_v3","Second watcher source",secondSettings,nullptr);
            obs_data_release(secondSettings);
            check("multi_fixture",second!=nullptr);
            if(second&&scene&&name&&saveColor&&arm){
                obs_scene_add(obs_scene_from_source(scene),second);
                const auto secondUuid=QString::fromUtf8(obs_source_get_uuid(second));
                for(auto *b:dock->findChildren<QPushButton *>())if(b->text()=="Refresh")b->click();
                combo->setCurrentIndex(combo->findData(secondUuid));apply->click();
                check("multi_second_preview",until([&]{return status->text().startsWith("Ready")&&status->text().contains("Second watcher source")&&ready()&&pixel();}));
                QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,canvas->rect().center()-QPoint(12,8));
                QTest::mouseMove(canvas,canvas->rect().center()+QPoint(12,8));
                QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,canvas->rect().center()+QPoint(12,8));
                name->setText("Second source color");
                check("multi_second_roi",until([&]{return roi->text().contains("×")&&saveColor->isEnabled();}));
                saveColor->click();
                check("multi_saved",watchers().value("watchers").toArray().size()==4);
                arm->click();
                check("multi_baseline",until([]{return states("matched",4);})&&watchers().value("events").toArray().isEmpty());
                const auto multiEpoch=watchers().value("epoch");
                combo->setCurrentIndex(combo->findData(uuid));apply->click();
                check("multi_preview_independent",until([&]{return ready()&&pixel()&&states("matched",4);})&&watchers().value("epoch")==multiEpoch);
                views->setCurrentIndex(0);
                setColor(second,0xffff0000);
                auto mixed=[&](const QString &first,const QString &last){
                    const auto rows=watchers().value("watchers").toArray();
                    if(rows.size()!=4)return false;
                    for(int i=0;i<4;++i)
                        if(rows[i].toObject().value("state")!=(i==3?last:first))return false;
                    return true;
                };
                check("multi_independent_second_edge",until([&]{return mixed("matched","lost");})&&
                    watchers().value("events").toArray().size()==1&&watchers().value("epoch")==multiEpoch);
                setColor(source,0xffff0000);
                check("multi_independent_first_edges",until([]{return states("lost",4);})&&watchers().value("events").toArray().size()==4);
                setColor(source,0xff0000ff);
                check("multi_independent_recovery",until([&]{return mixed("matched","lost");})&&watchers().value("events").toArray().size()==7);
                // Explicitly disabling a monitored source must invalidate the shared event history.
                obs_source_set_enabled(second,false);
                check("multi_unavailable_disarms",until([]{return states("disarmed",4);})&&
                    watchers().value("events").toArray().isEmpty()&&watchers().value("epoch")!=multiEpoch);
                obs_source_set_enabled(second,true);setColor(second,0xff0000ff);
                views->setCurrentIndex(1);
            }
            if(second)obs_source_release(second);
            obs_source_set_name(source,"Inspector renamed");
            check("rename_uuid",until([&]{return status->text().contains("Inspector renamed")&&pixel();}));
            if(auto *arm=dock->findChild<QPushButton *>("soma-watcher-arm")){
                arm->click();
                check("watcher_rearmed_before_switch",until([]{return states("matched",4);}));
            }
            if(captureA)captureA->click();
            if(compareB)compareB->click();
            check("compare_before_collection",compareB&&compareB->isEnabled()&&dock->findChild<QDialog *>("framebridge.compareDialog"));
            const auto first=collection();
            obs_source_release(source);source=nullptr;
            obs_source_release(scene);scene=nullptr;
            obs_frontend_save();QTest::qWait(400);
            check("new_collection",obs_frontend_add_scene_collection("FrameBridge empty"));
            dock->show();QTest::qWait(400);
            check("collection_empty",until([&]{return !ready()&&status->text().contains("No capture");}));
            check("compare_collection_cleared",until([&]{return clearA&&!clearA->isEnabled()&&compareB&&!compareB->isEnabled()&&!dock->findChild<QDialog *>("framebridge.compareDialog");}));
            check("reference_empty_collection",refList&&refList->count()==0);
            check("watcher_empty_collection",watchers().value("watchers").toArray().isEmpty()&&!watchers().value("armed").toBool());
            // A nonuniform, asymmetric real source exposes flipped/shifted GPU
            // crop coordinates that uniform-color tests cannot detect.
            QTemporaryDir roiDir;
            QImage original(128,72,QImage::Format_RGBA8888),changed(128,72,QImage::Format_RGBA8888);
            for(int y=0;y<72;++y)for(int x=0;x<128;++x){
                QColor c((x*7+y*3)%256,(y*11+x*2)%256,(x*3+y*13)%256,255);
                original.setPixelColor(x,y,c);
                changed.setPixelColor(x,y,QColor(255-c.red(),255-c.green(),255-c.blue(),255));
            }
            const auto firstImage=roiDir.filePath("original.png"),secondImage=roiDir.filePath("changed.png");
            const bool imageFiles=original.save(firstImage)&&changed.save(secondImage);
            auto *roiScene=obs_frontend_get_current_scene();
            auto *roiSettings=obs_data_create();obs_data_set_string(roiSettings,"file",qPrintable(firstImage));
            auto *roiSource=imageFiles?obs_source_create("image_source","ROI asymmetric image",roiSettings,nullptr):nullptr;
            obs_data_release(roiSettings);
            check("roi_asymmetric_fixture",roiScene&&roiSource);
            if(roiScene&&roiSource){
                obs_scene_add(obs_scene_from_source(roiScene),roiSource);
                const auto roiUuid=QString::fromUtf8(obs_source_get_uuid(roiSource));
                for(auto *b:dock->findChildren<QPushButton *>())if(b->text()=="Refresh")b->click();
                combo->setCurrentIndex(combo->findData(roiUuid));w->setValue(128);h->setValue(72);hz->setValue(10);apply->click();
                check("roi_asymmetric_ready",until([&]{return ready()&&status->text().startsWith("Ready")&&status->text().contains("ROI asymmetric image");}));
                QSizeF fit(128,72);fit.scale(canvas->size(),Qt::KeepAspectRatio);
                const QRectF area((canvas->width()-fit.width())/2,(canvas->height()-fit.height())/2,fit.width(),fit.height());
                auto at=[&](int x,int y){return QPoint(qRound(area.x()+fit.width()*(x+.5)/128),qRound(area.y()+fit.height()*(y+.5)/72));};
                QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,at(19,7));
                QTest::mouseMove(canvas,at(44,19));
                QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,at(44,19));
                if(name&&savePattern&&arm){
                    name->setText("Offset asymmetric pattern");
                    check("roi_selected",until([&]{return roi->text().contains("×")&&savePattern->isEnabled();}));
                    savePattern->click();
                    check("roi_rule_saved",watchers().value("watchers").toArray().size()==1);
                    arm->click();
                    blog(LOG_INFO,"ROI fixture: %s, canvas %dx%d, rule %s",qPrintable(roi->text()),
                        canvas->width(),canvas->height(),QJsonDocument(watchers()).toJson(QJsonDocument::Compact).constData());
                    check("roi_exact_pattern",until([]{
                        auto rows=watchers().value("watchers").toArray();
                        return rows.size()==1&&rows[0].toObject().value("state")=="matched"&&
                            rows[0].toObject().value("score").toDouble()>=.999;
                    }));
                    blog(LOG_INFO,"ROI final: %s; stats: %s",QJsonDocument(watchers()).toJson(QJsonDocument::Compact).constData(),QJsonDocument(captureStats()).toJson(QJsonDocument::Compact).constData());
                    auto stats=captureStats();auto row=stats.isEmpty()?QJsonObject():stats.first().toObject();
                    const auto cropBytes=qint64(row.value("width").toInt())*row.value("height").toInt()*4;
                    check("roi_actual_storage",stats.size()==1&&row.value("x").toInt()>0&&row.value("y").toInt()>0&&
                        row.value("logical_width")==128&&row.value("logical_height")==72&&cropBytes>0&&
                        cropBytes<128*72*4/4&&row.value("snapshot_bytes").toInteger()==cropBytes);
                    const auto mapped=row.value("mapped_bytes").toString().toULongLong();
                    const auto published=row.value("publications").toString().toULongLong();
                    QTest::qWait(750);
                    stats=captureStats();row=stats.isEmpty()?QJsonObject():stats.first().toObject();
                    auto db=row.value("mapped_bytes").toString().toULongLong()-mapped;
                    auto dp=row.value("publications").toString().toULongLong()-published;
                    check("roi_mapped_byte_delta",dp>=2&&cropBytes>0&&db%quint64(cropBytes)==0&&
                        db>=quint64(cropBytes)*(dp-1)&&db<=quint64(cropBytes)*(dp+1)&&db<128*72*4*dp);
                    auto *update=obs_data_create();obs_data_set_string(update,"file",qPrintable(secondImage));
                    obs_source_update(roiSource,update);
                    check("roi_changed_pattern_edge",until([]{return states("lost",1);})&&watchers().value("events").toArray().size()==1);
                    obs_data_set_string(update,"file",qPrintable(firstImage));obs_source_update(roiSource,update);obs_data_release(update);
                    check("roi_restored_pattern_edge",until([]{return states("matched",1);})&&watchers().value("events").toArray().size()==2);
                    arm->click();
                }
            }
            if(qEnvironmentVariableIsSet("FB_OPENCV")&&roiSource&&roiScene){
                auto *search=dock->findChild<QPushButton *>("soma-reference-search");
                auto *removeRule=dock->findChild<QPushButton *>("soma-watcher-remove");
                check("opencv_controls",search&&removeRule&&refName&&crop&&refList&&name&&arm);
                if(search&&removeRule&&refName&&crop&&refList&&name&&arm){
                    removeRule->click();
                    QImage icon(8,8,QImage::Format_RGBA8888);
                    for(int y=0;y<8;++y)for(int x=0;x<8;++x)
                        icon.setPixelColor(x,y,QColor(80+x*23,60+y*25,90+(x+y)*11,x==0?0:255));
                    auto picture=[&](int x0,int y0,int side){
                        QImage frame(128,72,QImage::Format_RGBA8888);frame.fill(QColor(0,0,0,255));
                        for(int y=0;y<side;++y)for(int x=0;x<side;++x){
                            auto c=icon.pixelColor(x*8/side,y*8/side);
                            frame.setPixelColor(x+x0,y+y0,c.alpha()?c:(side==8?QColor(0,0,255,255):QColor(255,255,0,255)));
                        }
                        return frame;
                    };
                    const auto iconPath=roiDir.filePath("search-icon.png"),aPath=roiDir.filePath("search-a.png"),
                        bPath=roiDir.filePath("search-b.png"),emptyPath=roiDir.filePath("search-empty.png");
                    QImage empty(128,72,QImage::Format_RGBA8888);empty.fill(QColor(0,0,0,255));
                    check("opencv_images",icon.save(iconPath)&&picture(21,17,8).save(aPath)&&picture(35,25,12).save(bPath)&&empty.save(emptyPath));
                    auto *update=obs_data_create();
                    auto setImage=[&](const QString &path){obs_data_set_string(update,"file",qPrintable(path));obs_source_update(roiSource,update);};
                    setImage(aPath);QTest::qWait(400);
                    auto at=[&](int x,int y){
                        QSizeF fit(128,72);fit.scale(canvas->size(),Qt::KeepAspectRatio);
                        const QRectF area((canvas->width()-fit.width())/2,(canvas->height()-fit.height())/2,fit.width(),fit.height());
                        return QPoint(qRound(area.x()+fit.width()*(x+.5)/128),qRound(area.y()+fit.height()*(y+.5)/72));
                    };
                    auto selectRegion=[&](int x,int y,int right,int bottom){
                        QTest::mousePress(canvas,Qt::LeftButton,Qt::NoModifier,at(x,y));
                        QTest::mouseMove(canvas,at(right,bottom));
                        QTest::mouseRelease(canvas,Qt::LeftButton,Qt::NoModifier,at(right,bottom));
                    };
                    selectRegion(21,17,28,24);
                    refName->setText("Moving icon");
                    crop->click();
                    check("opencv_reference",refList->currentText()=="Moving icon");
                    auto *edit=dock->findChild<QPushButton *>("soma-reference-mask");
                    bool maskOk=false;
                    QTimer::singleShot(150,dock,[&]{
                        auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                        auto *grid=dialog?dialog->findChild<QWidget *>("soma-mask-canvas"):nullptr;
                        auto *count=dialog?dialog->findChild<QLabel *>("soma-mask-count"):nullptr;
                        if(!grid||!count){if(dialog)dialog->reject();return;}
                        const int side=qMin(grid->width(),grid->height());
                        const int left=(grid->width()-side)/2,top=(grid->height()-side)/2;
                        for(int y=0;y<8;++y)QTest::mouseClick(grid,Qt::LeftButton,Qt::NoModifier,
                            QPoint(left+side/16,top+(2*y+1)*side/16));
                        maskOk=count->text().startsWith("56 / 64");
                        dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
                    });
                    if(edit&&edit->isEnabled())edit->click();
                    check("opencv_mask",maskOk);
                    selectRegion(9,5,110,60);
                    name->setText("Moving search");
                    check("opencv_search_region",search->isEnabled());
                    search->click();
                    check("opencv_search_saved",watchers().value("watchers").toArray().size()==1);
                    auto boxIs=[](int x,int y,int size){
                        const auto rows=watchers().value("watchers").toArray();
                        if(rows.size()!=1)return false;
                        const auto o=rows[0].toObject();
                        return o.value("state")=="matched"&&o.value("score").toDouble()>=.999&&
                            o.value("box").toArray()==QJsonArray({x,y,size,size});
                    };
                    arm->click();
                    check("opencv_initial_box",until([&]{return boxIs(21,17,8);})&&watchers().value("events").toArray().isEmpty());
                    views->setCurrentIndex(0);setImage(bPath);
                    check("opencv_moved_scaled_hidden",until([&]{return boxIs(35,25,12);})&&watchers().value("events").toArray().isEmpty());
                    setImage(emptyPath);
                    check("opencv_lost_edge",until([]{return states("lost",1);})&&watchers().value("events").toArray().size()==1);
                    setImage(aPath);
                    check("opencv_matched_edge",until([&]{return boxIs(21,17,8);})&&watchers().value("events").toArray().size()==2);
                    views->setCurrentIndex(1);arm->click();
                    check("opencv_disarm_fence",!watchers().value("armed").toBool()&&watchers().value("events").toArray().isEmpty());
                    auto *editWatcher=dock->findChild<QPushButton *>("soma-watcher-edit");
                    const auto original=watchers().value("watchers").toArray().first().toObject();
                    check("edit_watcher_control",editWatcher&&editWatcher->isEnabled());
                    if(editWatcher){
                        bool invalidRefused=false;
                        QTimer::singleShot(100,dock,[&]{
                            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                            auto *match=dialog?dialog->findChild<QSpinBox *>("soma-edit-watcher-enter"):nullptr;
                            auto *release=dialog?dialog->findChild<QSpinBox *>("soma-edit-watcher-leave"):nullptr;
                            auto *nameEdit=dialog?dialog->findChild<QLineEdit *>("soma-edit-watcher-name"):nullptr;
                            auto *buttons=dialog?dialog->findChild<QDialogButtonBox *>():nullptr;
                            if(!match||!release||!nameEdit||!buttons){if(dialog)dialog->reject();return;}
                            match->setValue(70);release->setValue(80);
                            invalidRefused=!buttons->button(QDialogButtonBox::Save)->isEnabled();
                            nameEdit->setText("Cancelled");dialog->reject();
                        });
                        editWatcher->click();
                        check("edit_watcher_cancel_invalid",invalidRefused&&watchers().value("watchers").toArray().first().toObject()==original);
                        QTimer::singleShot(100,dock,[&]{
                            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                            if(!dialog)return;
                            auto *nameEdit=dialog->findChild<QLineEdit *>("soma-edit-watcher-name");
                            auto *bw=dialog->findChild<QSpinBox *>("soma-edit-watcher-base-width");
                            auto *bh=dialog->findChild<QSpinBox *>("soma-edit-watcher-base-height");
                            auto *confirm=dialog->findChild<QSpinBox *>("soma-edit-watcher-confirm");
                            if(!nameEdit||!bw||!bh||!confirm){dialog->reject();return;}
                            nameEdit->setText("Renamed moving search");bw->setValue(16);bh->setValue(16);confirm->setValue(2);
                            dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
                        });
                        editWatcher->click();
                        const auto edited=watchers().value("watchers").toArray().first().toObject();
                        check("edit_watcher_uuid",edited.value("id")==original.value("id")&&edited.value("name")=="Renamed moving search"&&edited.value("state")=="disarmed");
                        setImage(bPath);arm->click();
                        check("edit_watcher_new_scale",until([&]{return boxIs(35,25,12);})&&watchers().value("events").toArray().isEmpty());
                        check("edit_watcher_armed_disabled",!editWatcher->isEnabled());arm->click();
                    }
                    removeRule->click();
                    auto *hsv=dock->findChild<QPushButton *>("soma-watcher-hsv");
                    auto blobs=[&](int x0,int y0,int w,int h,bool second){
                        QImage image(128,72,QImage::Format_RGBA8888);image.fill(QColor(0,0,0,255));
                        for(int y=y0;y<y0+h;++y)for(int x=x0;x<x0+w;++x)
                            image.setPixelColor(x,y,QColor(255,16,0,255));
                        if(second)for(int y=42;y<45;++y)for(int x=70;x<72;++x)
                            image.setPixelColor(x,y,QColor(255,16,0,255));
                        return image;
                    };
                    const auto large=roiDir.filePath("hsv-large.png"),small=roiDir.filePath("hsv-small.png"),moved=roiDir.filePath("hsv-moved.png");
                    check("hsv_images",blobs(21,17,5,4,true).save(large)&&blobs(21,17,2,3,true).save(small)&&blobs(35,25,5,4,true).save(moved));
                    setImage(large);QTest::qWait(400);selectRegion(9,5,110,60);
                    name->setText("Red indicator");
                    check("hsv_control",hsv&&hsv->isEnabled());
                    if(hsv&&hsv->isEnabled()){
                        bool invalid=false;
                        QTimer::singleShot(100,dock,[&]{
                            auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                            auto *field=dialog?dialog->findChild<QLineEdit *>("soma-hsv-color"):nullptr;
                            auto *target=dialog?dialog->findChild<QSpinBox *>("soma-hsv-area"):nullptr;
                            auto *buttons=dialog?dialog->findChild<QDialogButtonBox *>():nullptr;
                            if(!field||!target||!buttons){if(dialog)dialog->reject();return;}
                            field->setText("#NO");invalid=!buttons->button(QDialogButtonBox::Save)->isEnabled();
                            field->setText("#FF0010");target->setValue(16);
                            buttons->button(QDialogButtonBox::Save)->click();
                        });
                        hsv->click();
                        const auto rows=watchers().value("watchers").toArray();
                        check("hsv_saved",invalid&&rows.size()==1&&rows.first().toObject().value("mode")=="color");
                        auto hsvBox=[](int x,int y){
                            const auto rows=watchers().value("watchers").toArray();
                            return rows.size()==1&&rows[0].toObject().value("state")=="matched"&&
                                rows[0].toObject().value("box").toArray()==QJsonArray({x,y,5,4});
                        };
                        arm->click();
                        check("hsv_hue_wrap",until([&]{return hsvBox(21,17);})&&watchers().value("events").toArray().isEmpty());
                        views->setCurrentIndex(0);setImage(small);
                        check("hsv_disconnected_lost",until([]{return states("lost",1);})&&watchers().value("events").toArray().size()==1);
                        setImage(moved);
                        check("hsv_moved_match",until([&]{return hsvBox(35,25);})&&watchers().value("events").toArray().size()==2);
                        views->setCurrentIndex(1);arm->click();
                        check("hsv_disarm",!watchers().value("armed").toBool()&&watchers().value("events").toArray().isEmpty());
                        QImage both(128,72,QImage::Format_RGBA8888);both.fill(Qt::black);
                        for(int y=5;y<61;++y)for(int x=9;x<111;++x)
                            if((x-30)*(x-30)+(y-28)*(y-28)<=144||(x>=72&&x<84&&y>=35&&y<45))
                                both.setPixelColor(x,y,QColor(255,16,0,255));
                        const auto bothPath=roiDir.filePath("shapes.png");
                        check("shape_image",both.save(bothPath));setImage(bothPath);
                        const auto id=watchers().value("watchers").toArray().first().toObject().value("id");
                        auto selectShape=[&](const QString &label){
                            QTimer::singleShot(100,dock,[&]{
                                auto *dialog=qobject_cast<QDialog *>(QApplication::activeModalWidget());
                                auto *shape=dialog?dialog->findChild<QComboBox *>("soma-hsv-shape"):nullptr;
                                if(!shape){if(dialog)dialog->reject();return;}
                                shape->setCurrentIndex(shape->findText(label));
                                dialog->findChild<QDialogButtonBox *>()->button(QDialogButtonBox::Save)->click();
                            });
                            editWatcher->click();
                        };
                        selectShape("Rectangle");
                        check("shape_edit_uuid",watchers().value("watchers").toArray().first().toObject().value("id")==id);
                        auto shapeBox=[](QJsonArray box){
                            auto rows=watchers().value("watchers").toArray();
                            return rows.size()==1&&rows[0].toObject().value("state")=="matched"&&rows[0].toObject().value("box").toArray()==box;
                        };
                        arm->click();
                        check("shape_rectangle",until([&]{return shapeBox({72,35,12,10});}));arm->click();
                        selectShape("Circle");arm->click();
                        check("shape_circle",until([&]{return shapeBox({18,16,25,25});}));arm->click();
                        selectShape("Triangle");arm->click();
                        check("shape_triangle_absent",until([]{return states("lost",1);})&&watchers().value("events").toArray().isEmpty());arm->click();

                    }
                    removeRule->click();
                    auto *learn=dock->findChild<QPushButton *>("soma-feature-learn");
                    auto *saveFeature=dock->findChild<QPushButton *>("soma-feature-save");
                    auto *featureStatus=dock->findChild<QLabel *>("soma-feature-status");
                    QImage texture(60,48,QImage::Format_RGBA8888);texture.fill(Qt::black);
                    uint32_t seed=12345;auto random=[&](unsigned max){seed^=seed<<13;seed^=seed>>17;seed^=seed<<5;return seed%max;};
                    for(int i=0;i<120;++i){
                        const int cx=3+random(54),cy=3+random(42),radius=1+random(4),v=80+random(176);
                        for(int y=std::max(0,cy-radius);y<std::min(48,cy+radius+1);++y)
                            for(int x=std::max(0,cx-radius);x<std::min(60,cx+radius+1);++x)
                                if((x-cx)*(x-cx)+(y-cy)*(y-cy)<=radius*radius)texture.setPixelColor(x,y,QColor(v,v,v,255));
                    }
                    auto textured=[&](int x0,int y0){
                        QImage f(128,72,QImage::Format_RGBA8888);f.fill(Qt::black);
                        for(int y=0;y<48;++y)for(int x=0;x<60;++x)f.setPixelColor(x+x0,y+y0,texture.pixelColor(x,y));
                        return f;
                    };
                    const auto featureA=roiDir.filePath("feature-a.png"),featureB=roiDir.filePath("feature-b.png");
                    const auto featureStep=roiDir.filePath("feature-step.png");
                    check("feature_images",textured(15,8).save(featureA)&&textured(49,10).save(featureB)&&textured(19,11).save(featureStep));
                    setImage(emptyPath);QTest::qWait(450);selectRegion(15,8,74,55);
                    check("feature_controls",learn&&saveFeature&&featureStatus&&learn->isEnabled());
                    if(learn&&saveFeature&&featureStatus){
                        learn->click();check("feature_blank_refused",featureStatus->text().contains("Not enough"));
                        setImage(featureA);QTest::qWait(500);learn->click();
                        check("feature_learned",featureStatus->text().startsWith("Learned"));
                        selectRegion(9,5,110,60);name->setText("Textured landmark");
                        check("feature_search_enabled",saveFeature->isEnabled());
                        saveFeature->click();
                        check("feature_saved",watchers().value("watchers").toArray().size()==1);
                        auto featureBox=[](int x,int y){
                            const auto rows=watchers().value("watchers").toArray();
                            if(rows.size()!=1)return false;
                            const auto o=rows.first().toObject();const auto box=o.value("box").toArray();
                            return o.value("state")=="matched"&&box.size()==4&&std::abs(box[0].toInt()-x)<=4&&
                                std::abs(box[1].toInt()-y)<=4&&std::abs(box[2].toInt()-60)<=8&&std::abs(box[3].toInt()-48)<=8;
                        };
                        arm->click();
                        check("feature_initial_box",until([&]{return featureBox(15,8);})&&watchers().value("events").toArray().isEmpty());
                        auto tracking=[]{
                            const auto rows=watchers().value("watchers").toArray();
                            return rows.size()==1&&rows[0].toObject().value("tracking").toBool();
                        };
                        check("flow_estimate",until(tracking)&&watchers().value("events").toArray().isEmpty());
                        views->setCurrentIndex(0);setImage(featureStep);
                        check("flow_moved_box",until([&]{return tracking()&&featureBox(19,11);})&&watchers().value("events").toArray().isEmpty());
                        setImage(featureB);
                        check("feature_moved_hidden",until([&]{return featureBox(49,10);})&&watchers().value("events").toArray().isEmpty());
                        setImage(emptyPath);
                        check("feature_lost",until([]{return states("lost",1);})&&watchers().value("events").toArray().size()==1);
                        setImage(featureA);
                        check("feature_recovered",until([&]{return featureBox(15,8);})&&watchers().value("events").toArray().size()==2);
                        views->setCurrentIndex(1);arm->click();
                        check("flow_disarm_clears",!tracking()&&watchers().value("events").toArray().isEmpty());
                    }
                    obs_data_release(update);
                }
            }
            if(roiSource)obs_source_release(roiSource);
            if(roiScene)obs_source_release(roiScene);

            obs_frontend_set_current_scene_collection(qPrintable(first));
            dock->show();QTest::qWait(400);
            check("collection_restored",until([&]{return ready()&&pixel()&&combo->currentData().toString()==uuid;}));
            check("reference_collection_restore",refList&&refList->count()==1&&refList->currentText()=="Red crop");
        }
        check("watcher_collection_restore",states("disarmed",4)&&watchers().value("events").toArray().isEmpty());
        if(source)obs_source_release(source);
        if(scene)obs_source_release(scene);
    }else{
        check("restart_pixels",until([]{return ready()&&pixel();}));
        auto *clearA=dock->findChild<QPushButton *>("framebridge.compareClear");
        check("compare_restart_empty",clearA&&!clearA->isEnabled());
        check("restart_settings",w->value()==128&&h->value()==72&&hz->value()==10&&combo->currentText()=="Inspector renamed");
        auto *refList=dock->findChild<QComboBox *>("soma-reference-list");
        check("reference_restart",refList&&refList->count()==1&&refList->currentText()=="Red crop");
        check("restart_private",observation().value("status")=="not-authorized");
        check("watcher_restart_disarmed",states("disarmed",4)&&watchers().value("events").toArray().isEmpty());
        auto *arm=dock->findChild<QPushButton *>("soma-watcher-arm");
        auto *second=obs_get_source_by_name("Second watcher source");
        check("multi_restart_source",second&&arm);
        if(second&&arm){
            arm->click();
            check("multi_restart_baseline",until([]{return states("matched",4);})&&watchers().value("events").toArray().isEmpty());
            setColor(second,0xffff0000);
            check("multi_restart_edge",until([]{
                auto rows=watchers().value("watchers").toArray();
                return rows.size()==4&&rows[0].toObject().value("state")=="matched"&&rows[3].toObject().value("state")=="lost";
            })&&watchers().value("events").toArray().size()==1);
            setColor(second,0xff0000ff);arm->click();obs_source_release(second);
        }

    }
    obs_frontend_save();QTest::qWait(500);main->close();
}
static void event(obs_frontend_event e,void*){
    if(e==OBS_FRONTEND_EVENT_EXIT)exited=true;
    if(e==OBS_FRONTEND_EVENT_FINISHED_LOADING)QTimer::singleShot(1800,qApp,run);
}
bool obs_module_load(){qRegisterMetaType<std::string>("std::string");obs_frontend_add_event_callback(event,nullptr);return true;}
void obs_module_unload(){if(!exited)obs_frontend_remove_event_callback(event,nullptr);}
