#include "inspection-dock.hpp"
#include "frame-capture.hpp"
#include "lua-api.hpp"
#include "visual-watchers.hpp"
#include "visual-references.hpp"
#include <memory>
#include <future>
#include <chrono>
#include <QWidget>
#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QComboBox>
#include <QSpinBox>
#include <QSlider>
#include <QImage>
#include <QLineEdit>
#include <QGroupBox>
#include <QFormLayout>
#include <QFileDialog>
#include <QFileInfo>
#include <QImageReader>
#include <QDialog>
#include <QDialogButtonBox>
#include <QCheckBox>
#include <QPushButton>
#include <QLabel>
#include <QTimer>
#include <QPainter>
#include <QMouseEvent>
#include <QPointer>
#include <QClipboard>
#include <QApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QThread>
#include <util/platform.h>
#include <obs.hpp>
#include <QSignalBlocker>
#include <QElapsedTimer>
#include <algorithm>
#include <functional>

namespace {
constexpr const char *settings_key="soma_framebridge_inspector_v1";
constexpr const char *watchers_key="soma_visual_watchers_v1";
constexpr const char *references_key="soma_visual_references_v1";

class Canvas final : public QWidget {
public:
    explicit Canvas(QWidget *parent=nullptr):QWidget(parent){
        setMinimumHeight(100);setMouseTracking(true);
        setObjectName("framebridge.canvas");
    }
    PixelSnapshots::Readable frame;
    QRect region;
    QList<QPair<QRect,QString>> detections;
    std::function<void(QString)> readout;
    std::function<void(QRect)> selected;
    bool frozen=false;
    void refresh(PixelSnapshots::Readable next){
        if(!next || (frame && (frame->width!=next->width || frame->height!=next->height))){
            region={};dragging=false;frozen=false;
            if(selected)selected({});
        }
        if(!frozen)frame=std::move(next);
        update();
    }
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.fillRect(rect(),palette().color(QPalette::Base));
        if(!frame){p.setPen(palette().color(QPalette::Text));p.drawText(rect(),Qt::AlignCenter,"Waiting for a frame");return;}
        QImage image(frame->pixels.data(),int(frame->width),int(frame->height),QImage::Format_RGBA8888);
        const auto area=imageRect();
        p.drawImage(area,image);
        if(!frozen)for(const auto &d:detections){
            const auto r=d.first;
            const QRectF box(area.x()+r.x()*area.width()/frame->width,
                area.y()+r.y()*area.height()/frame->height,
                r.width()*area.width()/frame->width,r.height()*area.height()/frame->height);
            p.setPen(QPen(QColor("#4ade80"),2));p.drawRect(box);
            p.drawText(box.topLeft()+QPointF(2,-3),d.second);
        }
        if(region.isValid()){
            QRectF box(area.x()+region.x()*area.width()/frame->width,
                       area.y()+region.y()*area.height()/frame->height,
                       region.width()*area.width()/frame->width,
                       region.height()*area.height()/frame->height);
            p.setPen(QPen(Qt::black,3));p.drawRect(box);
            p.setPen(QPen(QColor("#38bdf8"),1));p.drawRect(box);
        }
    }
    void mousePressEvent(QMouseEvent *e) override{
        if(e->button()!=Qt::LeftButton || !frame || !imageRect().contains(e->position()))return;
        if(selected)selected({});
        dragging=true;start=pixel(e->position());region=QRect(start,start);
        update();
    }
    void mouseMoveEvent(QMouseEvent *e) override{
        if(!frame)return;
        if(!dragging && !imageRect().contains(e->position()))return;
        const auto q=pixel(e->position());
        const auto *c=frame->pixels.data()+(size_t(q.y())*frame->width+q.x())*4;
        if(readout)readout(QString("X %1 · Y %2    RGB %3 %4 %5 · Luma %6")
            .arg(q.x()).arg(q.y()).arg(c[0]).arg(c[1]).arg(c[2]).arg(.299*c[0]+.587*c[1]+.114*c[2],0,'f',1));
        if(dragging){region=QRect(start,q).normalized();update();}
    }
    void mouseReleaseEvent(QMouseEvent *e) override{
        if(e->button()!=Qt::LeftButton || !dragging || !frame)return;
        dragging=false;region=QRect(start,pixel(e->position())).normalized();
        if(selected)selected(region);
        update();
    }
    void hideEvent(QHideEvent *e) override{
        // Hidden docks must not pin one of the three capture slots.
        frame.reset();dragging=false;frozen=false;
        QWidget::hideEvent(e);
    }
private:
    bool dragging=false;
    QPoint start;
    QRectF imageRect()const{
        if(!frame)return {};
        QSizeF fit(frame->width,frame->height);fit.scale(size(),Qt::KeepAspectRatio);
        return QRectF((width()-fit.width())/2,(height()-fit.height())/2,fit.width(),fit.height());
    }
    QPoint pixel(QPointF p)const{
        auto a=imageRect();
        return {std::clamp(int((p.x()-a.x())*frame->width/a.width()),0,int(frame->width)-1),
                std::clamp(int((p.y()-a.y())*frame->height/a.height()),0,int(frame->height)-1)};
    }
};

// Comparison images are independent copies, never retained capture-pool
// leases. The inspector and its ROI/consent state are not modified.
class ComparisonCanvas final : public QWidget {
public:
    ComparisonCanvas(QImage a,QImage b,QWidget *parent):QWidget(parent),a_(std::move(a)),b_(std::move(b)){
        setObjectName("framebridge.compareCanvas");setMinimumSize(200,120);setMouseTracking(true);
    }
    std::function<void(QString)> readout;
    void setWipe(int value){wipe_=std::clamp(value,0,100);update();}
    void setDifference(bool enabled){
        difference_=enabled;
        if(enabled&&delta_.isNull()){
            delta_=QImage(a_.size(),QImage::Format_RGBA8888);
            if(!delta_.isNull())for(int y=0;y<a_.height();++y){
                const auto *a=a_.constScanLine(y),*b=b_.constScanLine(y);
                auto *out=delta_.scanLine(y);
                for(int x=0;x<a_.width();++x,a+=4,b+=4,out+=4){
                    const int d=std::max({std::abs(int(a[0])-b[0]),std::abs(int(a[1])-b[1]),
                        std::abs(int(a[2])-b[2]),std::abs(int(a[3])-b[3])});
                    out[0]=std::min(255,3*d);out[1]=std::clamp(3*d-255,0,255);
                    out[2]=std::clamp(3*d-510,0,255);out[3]=255;
                }
            }
        }
        update();
    }
    void setZoom(int value){zoom_=std::clamp(value,1,8);center_={.5,.5};update();}
protected:
    void paintEvent(QPaintEvent *) override {
        QPainter p(this);p.fillRect(rect(),palette().color(QPalette::Base));
        const auto area=imageRect(),visible=area.intersected(QRectF(rect()));
        if(visible.isEmpty())return;
        p.setRenderHint(QPainter::SmoothPixmapTransform,zoom_==1);
        if(difference_){
            if(delta_.isNull()){p.setPen(palette().color(QPalette::Text));p.drawText(rect(),Qt::AlignCenter,"Difference image unavailable");}
            else p.drawImage(area,delta_);
            return;
        }
        const double split=visible.left()+visible.width()*wipe_/100.;
        p.save();p.setClipRect(QRectF(visible.left(),visible.top(),split-visible.left(),visible.height()));p.drawImage(area,a_);p.restore();
        p.save();p.setClipRect(QRectF(split,visible.top(),visible.right()-split,visible.height()));p.drawImage(area,b_);p.restore();
        if(wipe_>0&&wipe_<100){
            p.setPen(QPen(Qt::black,3));p.drawLine(QPointF(split,visible.top()),QPointF(split,visible.bottom()));
            p.setPen(QPen(Qt::white,1));p.drawLine(QPointF(split,visible.top()),QPointF(split,visible.bottom()));
        }
    }
    void mousePressEvent(QMouseEvent *e) override {
        if(e->button()!=Qt::LeftButton||zoom_==1||!imageRect().contains(e->position()))return;
        dragging_=true;last_=e->position();setCursor(Qt::ClosedHandCursor);
    }
    void mouseMoveEvent(QMouseEvent *e) override {
        if(dragging_){
            const auto area=imageRect();const auto movement=e->position()-last_;last_=e->position();
            auto pan=[](double center,double delta,double extent,double viewport){
                if(extent<=viewport)return .5;
                const double half=viewport/(2*extent);
                return std::clamp(center-delta/extent,half,1-half);
            };
            center_.setX(pan(center_.x(),movement.x(),area.width(),width()));
            center_.setY(pan(center_.y(),movement.y(),area.height(),height()));update();
        }
        const auto area=imageRect();
        if(!readout)return;
        if(!area.contains(e->position())){readout("Hover over image for A/B RGBA values");return;}
        const int x=std::clamp(int((e->position().x()-area.x())*a_.width()/area.width()),0,a_.width()-1);
        const int y=std::clamp(int((e->position().y()-area.y())*a_.height()/area.height()),0,a_.height()-1);
        const auto a=a_.pixelColor(x,y),b=b_.pixelColor(x,y);
        auto rgba=[](QColor c){return QString("%1, %2, %3, %4").arg(c.red()).arg(c.green()).arg(c.blue()).arg(c.alpha());};
        readout(QString("X %1 · Y %2\nA: %3    B: %4\nΔ: %5, %6, %7, %8").arg(x).arg(y).arg(rgba(a),rgba(b))
            .arg(std::abs(a.red()-b.red())).arg(std::abs(a.green()-b.green()))
            .arg(std::abs(a.blue()-b.blue())).arg(std::abs(a.alpha()-b.alpha())));
    }
    void mouseReleaseEvent(QMouseEvent *e) override {
        if(e->button()==Qt::LeftButton){dragging_=false;unsetCursor();}
    }
private:
    QImage a_,b_,delta_;int wipe_=50,zoom_=1;bool difference_=false,dragging_=false;
    QPointF center_{.5,.5},last_;
    QRectF imageRect()const{
        QSizeF fit(a_.size());fit.scale(size(),Qt::KeepAspectRatio);fit*=zoom_;
        auto origin=[](double extent,double viewport,double center){
            return extent<=viewport?(viewport-extent)/2:std::clamp(viewport/2-extent*center,viewport-extent,0.);
        };
        return QRectF(origin(fit.width(),width(),center_.x()),origin(fit.height(),height(),center_.y()),fit.width(),fit.height());
    }
};

class MaskCanvas final : public QWidget {
public:
    explicit MaskCanvas(const soma::visual::Reference &reference,QWidget *parent=nullptr):
        QWidget(parent),ref_(reference){
        setObjectName("soma-mask-canvas");setMinimumSize(224,224);
        for(qsizetype i=3;i<ref_.rgba.size();i+=4)
            original_.append(char(uint8_t(ref_.rgba[i])>=128));
        mask_=original_;
    }
    QByteArray mask()const{return mask_;}
    std::function<void()> changed;
    void restore(){mask_=original_;notify();}
    void includeAll(){mask_.fill(char(1));notify();}
protected:
    void paintEvent(QPaintEvent *)override{
        QPainter p(this);p.fillRect(rect(),palette().color(QPalette::Base));
        const auto a=area();
        const qreal dx=a.width()/ref_.width,dy=a.height()/ref_.height;
        for(int y=0;y<ref_.height;++y)for(int x=0;x<ref_.width;++x){
            const int i=y*ref_.width+x;
            const auto *c=ref_.rgba.constData()+i*4;
            QRectF cell(a.x()+x*dx,a.y()+y*dy,dx,dy);
            p.fillRect(cell,QColor(uint8_t(c[0]),uint8_t(c[1]),uint8_t(c[2])));
            if(!mask_[i]){
                p.fillRect(cell,QColor(0,0,0,160));
                p.setPen(QPen(QColor(255,255,255,130),1));
                p.drawLine(cell.topLeft(),cell.bottomRight());
            }
            if(dx>=6&&dy>=6){p.setPen(QPen(QColor(128,128,128,100),1));p.drawRect(cell);}
        }
    }
    void mousePressEvent(QMouseEvent *e)override{
        if(e->button()!=Qt::LeftButton)return;
        const int i=index(e->position());if(i<0)return;
        dragging_=true;paintValue_=!mask_[i];apply(i);
    }
    void mouseMoveEvent(QMouseEvent *e)override{
        if(dragging_)apply(index(e->position()));
    }
    void mouseReleaseEvent(QMouseEvent *e)override{
        if(e->button()==Qt::LeftButton){dragging_=false;}
    }
private:
    soma::visual::Reference ref_;
    QByteArray original_,mask_;
    bool dragging_=false,paintValue_=false;
    QRectF area()const{
        QSizeF fit(ref_.width,ref_.height);fit.scale(size(),Qt::KeepAspectRatio);
        return QRectF((width()-fit.width())/2,(height()-fit.height())/2,fit.width(),fit.height());
    }
    int index(QPointF point)const{
        const auto a=area();if(!a.contains(point)||a.isEmpty())return -1;
        const int x=std::clamp(int((point.x()-a.x())*ref_.width/a.width()),0,ref_.width-1);
        const int y=std::clamp(int((point.y()-a.y())*ref_.height/a.height()),0,ref_.height-1);
        return y*ref_.width+x;
    }
    void apply(int i){if(i>=0&&mask_[i]!=char(paintValue_)){mask_[i]=char(paintValue_);notify();}}
    void notify(){update();if(changed)changed();}
};

// Fixed lifetime: the render tick never traverses a GUI-owned container
// of dynamically created capture engines. Only their config setters cross lanes.
class WatcherCapturePool {
public:
    bool start(soma::visual::Registry &registry){
        stop();registry.disarm();
        const auto plan=soma::visual::planCaptures(registry.rules());
        if(!plan)return false;
        for(const auto &b:*plan){
            OBSSourceAutoRelease source(obs_get_source_by_uuid(b.source.toUtf8().constData()));
            if(!source||obs_source_removed(source)||!obs_source_enabled(source)||
               !(obs_source_get_output_flags(source)&OBS_SOURCE_VIDEO))return false;
        }
        if(!registry.armAll(*plan))return false;
        bindings_=*plan;started_=os_gettime_ns();established_=false;
        for(size_t i=0;i<bindings_.size();++i){
            const auto &b=bindings_[i];
            lanes_[i].set_watcher_sampling(true);
            if(!lanes_[i].configure_region_uuid(b.source.toStdString(),b.width,b.height,true,soma::visual::watcherHz,
                {uint32_t(b.region.x()),uint32_t(b.region.y()),uint32_t(b.region.width()),uint32_t(b.region.height())})){
                stop();registry.disarm();return false;
            }
        }
        return true;
    }
    void stop(){
        ++generation_;flowStates_={};
        for(auto &lane:lanes_){
            lane.set_watcher_sampling(false);
            lane.configure_uuid("",1,1,false,soma::visual::watcherHz);
        }
        bindings_.clear();started_=0;established_=false;
    }
    void tick(){for(auto &lane:lanes_)lane.tick();}
    void destroy(){
        stop();
        // Bounded CPU work may finish, but cannot access the destroyed host.
        if(pending_.valid())pending_.wait();
        for(auto &lane:lanes_)lane.destroy_graphics();
    }
    QJsonArray stats()const{
        QJsonArray rows;
        for(size_t i=0;i<bindings_.size();++i){
            const auto &b=bindings_[i];const auto &lane=lanes_[i];
            const auto frame=lane.snapshot();
            rows.append(QJsonObject{{"source_uuid",b.source},{"logical_width",b.width},{"logical_height",b.height},
                {"x",b.region.x()},{"y",b.region.y()},{"width",b.region.width()},{"height",b.region.height()},
                {"mapped_bytes",QString::number(lane.transfer_bytes())},{"publications",QString::number(lane.publications())},
                {"snapshot_bytes",frame?qint64(frame->pixels.size()):0}});
        }
        return rows;
    }
    // All required lanes must be fresh before accepting any edges. A
    // missing/changed source cancels the entire arm rather than replaying
    // partial history through the existing shared epoch contract.
    bool sample(soma::visual::Registry &registry){
        if(!registry.armed()||bindings_.empty())return false;
        const auto now=os_gettime_ns();
        std::array<PixelSnapshots::Readable,soma::visual::maxRules> frames;
        bool allFresh=true;
        for(size_t i=0;i<bindings_.size();++i){
            auto &b=bindings_[i];
            auto &lane=lanes_[i];
            OBSSourceAutoRelease source(obs_get_source_by_uuid(b.source.toUtf8().constData()));
            if(!source||obs_source_removed(source)||!obs_source_enabled(source))return false;
            const auto epoch=lane.identity_epoch();
            if(b.identity&&b.identity!=epoch)return false;
            frames[i]=lane.snapshot();
            const auto &frame=frames[i];
            if(!frame||frame->identity!=epoch||frame->logicalWidth()!=uint32_t(b.width)||
               frame->logicalHeight()!=uint32_t(b.height)||frame->origin_x!=uint32_t(b.region.x())||
               frame->origin_y!=uint32_t(b.region.y())||frame->width!=uint32_t(b.region.width())||
               frame->height!=uint32_t(b.region.height())||!soma::visual::fresh(*frame,now)){
                allFresh=false;continue;
            }
            b.identity=epoch;
        }
        if(!allFresh){
            if(established_)return false;
            return now>=started_&&now-started_<=3000000000ULL;
        }
        for(size_t i=0;i<bindings_.size();++i)
            if(lanes_[i].identity_epoch()!=bindings_[i].identity)return false;
        established_=true;
        const bool search=std::any_of(registry.rules().begin(),registry.rules().end(),
            [](const auto &r){return r.advanced();});
        if(pending_.valid()){
            if(pending_.wait_for(std::chrono::seconds(0))!=std::future_status::ready){
                return now>=submittedNs_&&now-submittedNs_<=soma::visual::maxAgeNs;
            }
            try{
                auto result=pending_.get();
                if(result.generation==generation_){
                    for(size_t i=0;i<bindings_.size();++i){
                        const auto &b=bindings_[i];const auto &f=result.frames[i];
                        if(!f||f->identity!=b.identity||lanes_[i].identity_epoch()!=b.identity||
                           !soma::visual::fresh(*f,now))return false;
                        for(size_t j=0;j<registry.rules().size();++j){
                            const auto &r=registry.rules()[j];
                            if(r.advanced()&&b.matches(r.source,r.width,r.height)&&result.scores[i][j].score<0)return false;
                        }
                        registry.sample(*f,b.source,b.identity,now,&result.scores[i]);
                        if(!registry.armed())return false;
                    }
                    flowStates_=std::move(result.flows);
                }
            }catch(...){return false;}
        }
        for(size_t i=0;i<bindings_.size();++i)
            if(lanes_[i].identity_epoch()!=bindings_[i].identity)return false;
        if(search){
            bool newer=false;
            for(size_t i=0;i<bindings_.size();++i)
                newer|=frames[i]->sequence>bindings_[i].lastFrame;
            if(!newer)return true;
            for(size_t i=0;i<bindings_.size();++i)bindings_[i].lastFrame=frames[i]->sequence;
            submittedNs_=now;
            std::array<bool,soma::visual::maxRules> confirmed{};
            for(size_t i=0;i<registry.rules().size();++i)confirmed[i]=registry.matched(i);
            try{
                pending_=std::async(std::launch::async,[rules=registry.rules(),bindings=bindings_,frames,generation=generation_,flows=flowStates_,confirmed]()mutable{
                    Batch result;result.generation=generation;result.frames=frames;result.flows=std::move(flows);
                    for(size_t i=0;i<bindings.size();++i)for(size_t j=0;j<rules.size();++j){
                        const auto &r=rules[j];
                        if(!bindings[i].matches(r.source,r.width,r.height))continue;
                        auto &flow=result.flows[j];
                        const auto &frame=*frames[i];
                        if(r.opticalFlow&&flow.sequence()!=frame.sequence){
                            if(confirmed[j]){
                                if(auto estimate=flow.advance(frame,r.region)){
                                    result.scores[i][j]=*estimate;
                                    continue;
                                }
                            }
                            const auto detected=r.evaluate(frame);
                            flow={};
                            if(detected.score*100>=r.enter)flow.seed(frame,r.region,detected);
                            result.scores[i][j]=detected;
                        }else result.scores[i][j]=r.evaluate(frame);
                    }
                    return result;
                });
            }catch(...){return false;}
            return true;
        }
        for(size_t i=0;i<bindings_.size();++i){
            const auto &b=bindings_[i];
            registry.sample(*frames[i],b.source,b.identity,now);
            if(!registry.armed())return false;
        }
        for(size_t i=0;i<bindings_.size();++i)
            if(lanes_[i].identity_epoch()!=bindings_[i].identity)return false;
        return true;
    }
private:
    struct Batch {
        uint64_t generation=0;
        std::array<PixelSnapshots::Readable,soma::visual::maxRules> frames;
        std::array<soma::visual::Registry::Evaluations,soma::visual::maxRules> scores;
        std::array<soma::visual::FeatureFlow,soma::visual::maxRules> flows;
    };
    std::future<Batch> pending_;
    std::array<soma::visual::FeatureFlow,soma::visual::maxRules> flowStates_;
    uint64_t generation_=0,submittedNs_=0;
    std::array<FrameCapture,soma::visual::maxRules> lanes_;
    std::vector<soma::visual::Binding> bindings_;
    uint64_t started_=0;
    bool established_=false;
};

// The controls author a reviewed RGB/HSV definition, not an implicit
// sample of a changing background. The initial color is just a suggestion.
struct HsvForm {
    QLineEdit *color;
    QSpinBox *hue,*sat,*value,*area;
    QComboBox *shape;
    HsvForm(QFormLayout *form,const soma::visual::Rule &r){
        color=new QLineEdit("#"+QString::fromLatin1(r.target.toHex()).toUpper());
        color->setObjectName("soma-hsv-color");color->setMaxLength(7);
        color->setToolTip("Target RGB color in #RRGGBB notation.");
        form->addRow("Target color",color);
        auto spin=[&](const char *id,int lo,int hi,int v){
            auto *s=new QSpinBox;s->setObjectName(id);s->setRange(lo,hi);s->setValue(v);return s;
        };
        const auto settings=*r.hsv;
        hue=spin("soma-hsv-hue",0,180,settings.hue);hue->setSuffix("°");
        sat=spin("soma-hsv-saturation",0,255,settings.saturation);
        value=spin("soma-hsv-value",0,255,settings.value);
        area=spin("soma-hsv-area",1,r.region.width()*r.region.height(),settings.minArea);area->setSuffix(" px²");
        form->addRow("Hue tolerance",hue);form->addRow("Saturation tolerance",sat);
        form->addRow("Brightness tolerance",value);form->addRow("Target connected area",area);
        shape=new QComboBox;shape->setObjectName("soma-hsv-shape");
        shape->addItem("Any connected color",int(soma::visual::ShapeKind::Any));
        shape->addItem("Rectangle",int(soma::visual::ShapeKind::Rectangle));
        shape->addItem("Circle",int(soma::visual::ShapeKind::Circle));
        shape->addItem("Triangle",int(soma::visual::ShapeKind::Triangle));
        shape->setCurrentIndex(shape->findData(int(r.shape)));
        form->addRow("Contour shape",shape);
    }
    bool apply(soma::visual::Rule &r)const{
        const auto text=color->text();
        if(text.size()!=7||!text.startsWith('#'))return false;
        const auto hex=text.mid(1).toLatin1();
        const auto rgb=QByteArray::fromHex(hex);
        if(rgb.size()!=3||rgb.toHex()!=hex.toLower())return false;
        r.target=rgb;r.hsv=soma::visual::HsvSettings{hue->value(),sat->value(),value->value(),area->value()};
        r.shape=static_cast<soma::visual::ShapeKind>(shape->currentData().toInt());
        return r.valid();
    }
    void connectChanges(QObject *context,const std::function<void()> &fn)const{
        QObject::connect(color,&QLineEdit::textChanged,context,fn);
        QObject::connect(shape,&QComboBox::currentIndexChanged,context,fn);
        for(auto *s:{hue,sat,value,area})QObject::connect(s,&QSpinBox::valueChanged,context,fn);
    }
};

class Inspector final : public QWidget {
public:
    explicit Inspector(FrameCapture *capture,WatcherCapturePool *pool):capture_(capture),pool_(pool){
        setObjectName("soma-visual-inspector");
        auto *layout=new QVBoxLayout(this);
        layout->setContentsMargins(8,8,8,8);layout->setSpacing(6);
        auto *title=new QLabel("Capture source");
        layout->addWidget(title);
        auto *row=new QHBoxLayout;
        source_=new QComboBox;source_->setObjectName("framebridge.source");
        source_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        source_->setMinimumContentsLength(10);
        auto *refresh=new QPushButton("Refresh");row->addWidget(source_,1);row->addWidget(refresh);
        layout->addLayout(row);
        auto *sizeRow=new QHBoxLayout;
        width_=number("framebridge.width",1,3840,640);
        height_=number("framebridge.height",1,2160,360);
        rate_=number("framebridge.rate",0,60,10);rate_->setSpecialValueText("Every tick");rate_->setSuffix(" Hz");
        sizeRow->addWidget(width_);sizeRow->addWidget(new QLabel("×"));sizeRow->addWidget(height_);sizeRow->addWidget(rate_);
        layout->addLayout(sizeRow);
        auto *actions=new QHBoxLayout;
        enabled_=new QCheckBox("Enabled");enabled_->setChecked(true);
        apply_=new QPushButton("Apply");apply_->setObjectName("framebridge.apply");
        actions->addWidget(enabled_);actions->addStretch();actions->addWidget(apply_);layout->addLayout(actions);
        status_=new QLabel;status_->setObjectName("framebridge.status");status_->setWordWrap(true);status_->setTextFormat(Qt::PlainText);
        layout->addWidget(status_);
        canvas_=new Canvas;layout->addWidget(canvas_,1);
        cursor_=new QLabel("Hover to inspect pixels");cursor_->setWordWrap(true);layout->addWidget(cursor_);
        auto *roiRow=new QHBoxLayout;
        roi_=new QLabel("Drag to select a region");roi_->setObjectName("framebridge.region");
        copy_=new QPushButton("Copy ROI");copy_->setEnabled(false);
        freeze_=new QPushButton("Freeze");freeze_->setCheckable(true);
        roiRow->addWidget(roi_,1);roiRow->addWidget(copy_);roiRow->addWidget(freeze_);
        layout->addLayout(roiRow);
        auto *comparisonRow=new QHBoxLayout;
        captureA_=new QPushButton("Capture A");captureA_->setObjectName("framebridge.compareA");
        compareB_=new QPushButton("Compare B");compareB_->setObjectName("framebridge.compareB");
        clearA_=new QPushButton("Clear A");clearA_->setObjectName("framebridge.compareClear");
        captureA_->setToolTip("Keep a local copy of the displayed frame as the comparison reference");
        compareB_->setToolTip("Compare the current displayed frame at the same sampled resolution");
        comparisonRow->addWidget(captureA_);comparisonRow->addWidget(compareB_);comparisonRow->addWidget(clearA_);
        layout->addLayout(comparisonRow);
        comparisonStatus_=new QLabel("A/B: no reference");comparisonStatus_->setWordWrap(true);comparisonStatus_->setTextFormat(Qt::PlainText);
        layout->addWidget(comparisonStatus_);
        connect(captureA_,&QPushButton::clicked,this,[this]{captureComparisonA();});
        connect(compareB_,&QPushButton::clicked,this,[this]{openComparison();});
        connect(clearA_,&QPushButton::clicked,this,[this]{clearComparison();});
        updateComparisonControls();
        share_=new QCheckBox("Allow Copilot to read selected region statistics");
        share_->setObjectName("soma-visual-share-region");
        share_->setToolTip("Session-only grant: source identity, ROI coordinates and numeric color statistics. Copilot may propose a watcher from this region; saving requires separate approval. No raw pixels are sent.");
        share_->setEnabled(false);
        layout->addWidget(share_);
        auto *group=new QGroupBox("Visual watchers");
        auto *wl=new QVBoxLayout(group);
        watcherName_=new QLineEdit;watcherName_->setPlaceholderText("Name (e.g. Results screen)");watcherName_->setMaxLength(64);
        watcherName_->setObjectName("soma-watcher-name");wl->addWidget(watcherName_);
        auto *thresholds=new QFormLayout;
        enter_=number("soma-watcher-enter",1,100,95);enter_->setSuffix("%");
        leave_=number("soma-watcher-leave",0,99,85);leave_->setSuffix("%");
        confirm_=number("soma-watcher-confirm",2,10,3);
        thresholds->addRow("Match",enter_);thresholds->addRow("Release",leave_);thresholds->addRow("Confirm frames",confirm_);
        wl->addLayout(thresholds);
        auto *create=new QHBoxLayout;
        color_=new QPushButton("Save color");color_->setObjectName("soma-watcher-color");color_->setToolTip("Save the current live region's sampled mean RGB.");
        pattern_=new QPushButton("Save pattern");pattern_->setObjectName("soma-watcher-pattern");pattern_->setToolTip("Save the current live region's spatial RGB samples (up to 32 × 32).");
        create->addWidget(color_);create->addWidget(pattern_);wl->addLayout(create);
        hsv_=new QPushButton(soma::visual::searchAvailable()?"Find color in region":"Color search (OpenCV unavailable)");
        hsv_->setObjectName("soma-watcher-hsv");
        hsv_->setToolTip("Find the largest connected region of a chosen HSV color. The match score is relative to a configured target area.");
        wl->addWidget(hsv_);
        auto *featureRow=new QHBoxLayout;
        learnFeature_=new QPushButton("Learn feature crop");learnFeature_->setObjectName("soma-feature-learn");
        saveFeature_=new QPushButton("Find learned features");saveFeature_->setObjectName("soma-feature-save");
        featureRow->addWidget(learnFeature_);featureRow->addWidget(saveFeature_);wl->addLayout(featureRow);
        flowOption_=new QCheckBox("Track between feature matches");flowOption_->setObjectName("soma-feature-flow");
        flowOption_->setChecked(true);flowOption_->setToolTip("Optical flow estimates location for up to two frames between verified feature detections. Estimates never confirm automation events.");
        wl->addWidget(flowOption_);
        featureStatus_=new QLabel(soma::visual::searchAvailable()?"Select a textured 32–128 px crop to learn features.":"Feature detection requires OpenCV.");
        featureStatus_->setTextFormat(Qt::PlainText);featureStatus_->setWordWrap(true);featureStatus_->setObjectName("soma-feature-status");
        wl->addWidget(featureStatus_);
        watcherList_=new QComboBox;watcherList_->setObjectName("soma-watcher-list");wl->addWidget(watcherList_);
        auto *controls=new QHBoxLayout;
        remove_=new QPushButton("Remove");remove_->setObjectName("soma-watcher-remove");
        arm_=new QPushButton("Arm watchers");arm_->setObjectName("soma-watcher-arm");arm_->setCheckable(true);
        editWatcher_=new QPushButton("Edit");editWatcher_->setObjectName("soma-watcher-edit");
        editWatcher_->setToolTip("Edit the saved rule without changing its UUID or Timeline binding.");
        controls->addWidget(editWatcher_);controls->addWidget(remove_);controls->addWidget(arm_);wl->addLayout(controls);
        watcherStatus_=new QLabel("Select a region to save a watcher. Patterns save a small RGB sample in this collection.");
        watcherStatus_->setObjectName("soma-watcher-status");watcherStatus_->setTextFormat(Qt::PlainText);watcherStatus_->setWordWrap(true);
        wl->addWidget(watcherStatus_);layout->addWidget(group);
        auto *referencesGroup=new QGroupBox("Reference templates");
        auto *rl=new QVBoxLayout(referencesGroup);
        auto *templateRow=new QHBoxLayout;
        referenceName_=new QLineEdit;referenceName_->setObjectName("soma-reference-name");
        referenceName_->setMaxLength(64);referenceName_->setPlaceholderText("Template name");
        captureReference_=new QPushButton("Save crop");captureReference_->setObjectName("soma-reference-crop");
        importReference_=new QPushButton("Import PNG");importReference_->setObjectName("soma-reference-import");
        templateRow->addWidget(referenceName_,1);templateRow->addWidget(captureReference_);templateRow->addWidget(importReference_);
        rl->addLayout(templateRow);
        auto *libraryRow=new QHBoxLayout;
        referencePreview_=new QLabel;referencePreview_->setObjectName("soma-reference-preview");
        referencePreview_->setFixedSize(48,48);referencePreview_->setAlignment(Qt::AlignCenter);
        referenceList_=new QComboBox;referenceList_->setObjectName("soma-reference-list");
        referenceList_->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        referenceList_->setMinimumContentsLength(10);
        deleteReference_=new QPushButton("Remove");deleteReference_->setObjectName("soma-reference-remove");
        libraryRow->addWidget(referencePreview_);libraryRow->addWidget(referenceList_,1);libraryRow->addWidget(deleteReference_);
        editMask_=new QPushButton("Edit mask");editMask_->setObjectName("soma-reference-mask");
        libraryRow->addWidget(editMask_);
        rl->addLayout(libraryRow);
        useReference_=new QPushButton("Create watcher from template");useReference_->setObjectName("soma-reference-watcher");
        useReference_->setToolTip("Select a live region and enter a watcher name above. The template is copied into the watcher.");
        rl->addWidget(useReference_);
        searchReference_=new QPushButton("Find template in region");
        searchReference_->setObjectName("soma-reference-search");
        searchReference_->setToolTip("OpenCV searches 75%, 100%, 125% and 150% of the sampled template size within a region up to 256 × 256.");
        rl->addWidget(searchReference_);
        if(!soma::visual::searchAvailable())searchReference_->setText("Template search (OpenCV unavailable)");
        referenceStatus_=new QLabel("Templates store small RGBA samples in this collection.");
        referenceStatus_->setWordWrap(true);referenceStatus_->setTextFormat(Qt::PlainText);
        referenceStatus_->setObjectName("soma-reference-status");rl->addWidget(referenceStatus_);
        layout->addWidget(referencesGroup);
        connect(referenceName_,&QLineEdit::textChanged,this,[this]{updateReferenceControls();});
        connect(referenceList_,&QComboBox::currentIndexChanged,this,[this]{++authoringRevision_;updateReferenceControls();});
        connect(captureReference_,&QPushButton::clicked,this,[this]{saveCrop();});
        connect(importReference_,&QPushButton::clicked,this,[this]{importTemplate();});
        connect(deleteReference_,&QPushButton::clicked,this,[this]{
            if(!ready_||!referenceInvalid_.isEmpty()||watchers_.armed())return;
            if(referenceLibrary_.remove(referenceList_->currentData().toString())){
                refreshReferences();referenceStatus_->setText("Removed template. Existing watchers keep their own copies.");obs_frontend_save();
            }
        });
        connect(useReference_,&QPushButton::clicked,this,[this]{addWatcher(true,true);});
        connect(searchReference_,&QPushButton::clicked,this,[this]{addWatcher(true,true,true);});
        connect(editMask_,&QPushButton::clicked,this,[this]{editReferenceMask();});
        refreshReferences();
        connect(color_,&QPushButton::clicked,this,[this]{addWatcher(false);});
        connect(pattern_,&QPushButton::clicked,this,[this]{addWatcher(true);});
        connect(hsv_,&QPushButton::clicked,this,[this]{addHsvWatcher();});
        connect(learnFeature_,&QPushButton::clicked,this,[this]{learnFeatureCrop();});
        connect(saveFeature_,&QPushButton::clicked,this,[this]{addFeatureWatcher();});
        connect(flowOption_,&QCheckBox::toggled,this,[this](bool){++authoringRevision_;});
        connect(editWatcher_,&QPushButton::clicked,this,[this]{editSavedWatcher();});
        connect(remove_,&QPushButton::clicked,this,[this]{
            if(!ready_||!watcherInvalid_.isEmpty())return;
            if(watchers_.remove(watcherList_->currentData().toString())){
                pool_->stop();refreshWatchers();obs_frontend_save();
            }
        });
        connect(arm_,&QPushButton::toggled,this,[this](bool on){
            if(!on){disarmWatchers();return;}
            const bool ok=ready_&&invalid_.isEmpty()&&watcherInvalid_.isEmpty()&&pool_->start(watchers_);
            if(!ok){pool_->stop();watchers_.disarm();}
            refreshWatchers();
            const bool unsupported=!soma::visual::searchAvailable()&&std::any_of(watchers_.rules().begin(),watchers_.rules().end(),
                [](const auto &r){return r.advanced();});
            watcherStatus_->setText(ok?"Armed. Waiting for fresh captures.":unsupported?
                "Cannot arm: a saved visual detection rule requires OpenCV.":"Cannot arm: check all saved sources and the shared 1080p capture budget.");
        });
        connect(watcherList_,&QComboBox::currentIndexChanged,this,[this]{updateWatcherControls();});
        connect(watcherName_,&QLineEdit::textChanged,this,[this]{updateWatcherControls();});
        refreshWatchers();
        connect(share_,&QCheckBox::toggled,this,[this](bool){++authoringRevision_;if(changed)changed();});
        canvas_->readout=[this](QString s){cursor_->setText(s);};
        canvas_->selected=[this](QRect r){
            roi_->setText(r.isValid()?QString("%1, %2 · %3 × %4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()):"Drag to select a region");
            copy_->setEnabled(r.isValid());
            const auto epoch=canvas_->frame?canvas_->frame->identity:0;
            if(r!=selectedRegion_ || (r.isValid() && selectedEpoch_!=epoch)){
                ++authoringRevision_;
                const bool wasShared=share_->isChecked();
                share_->setChecked(false);
                selectedRegion_=r;selectedEpoch_=r.isValid()?epoch:0;
                if(!wasShared && changed)changed();
            }
            share_->setEnabled(r.isValid() && selectedEpoch_!=0 && selectedEpoch_==capture_->identity_epoch());
            updateWatcherControls();
        };
        connect(copy_,&QPushButton::clicked,this,[this]{
            const auto r=canvas_->region;
            if(r.isValid())QApplication::clipboard()->setText(QString("{ x=%1, y=%2, w=%3, h=%4 }").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height()));
        });
        connect(freeze_,&QPushButton::toggled,this,[this](bool on){++authoringRevision_;canvas_->frozen=on&&bool(canvas_->frame);updateWatcherControls();});
        connect(refresh,&QPushButton::clicked,this,[this]{populate(source_->currentData().toString());});
        connect(apply_,&QPushButton::clicked,this,[this]{
            if(!ready_ || !invalid_.isEmpty())return;
            const auto id=source_->currentData().toString();
            if(!capture_->configure_uuid(id.toStdString(),width_->value(),height_->value(),enabled_->isChecked(),rate_->value()))return;
            saved_=QJsonObject{{"version",1},{"uuid",id},{"width",width_->value()},{"height",height_->value()},{"enabled",enabled_->isChecked()},{"hz",rate_->value()}};
            canvas_->frozen=false;freeze_->setChecked(false);canvas_->refresh({});updateComparisonControls();
            obs_frontend_save();
        });
        auto *timer=new QTimer(this);
        timer->setInterval(100);connect(timer,&QTimer::timeout,this,[this]{
            if(selectedEpoch_ && selectedEpoch_!=capture_->identity_epoch()){
                canvas_->refresh({});share_->setChecked(false);
            }
            sampleWatchers();
            if(isVisible())updatePreview();
        });timer->start();
        elapsed_.start();
        setEnabled(false);
    }
    std::function<void()> changed;
    QJsonObject observation(){
        auto unavailable=[](const char *reason){
            return QJsonObject{{"family","Visual"},{"status",reason},{"observations",QJsonArray{}}};
        };
        if(!ready_ || !invalid_.isEmpty() || !share_->isChecked())return unavailable("not-authorized");
        const auto epoch=capture_->identity_epoch();
        const auto cfg=capture_->configuration();
        const auto frame=capture_->snapshot();
        const auto r=selectedRegion_;
        if(!cfg.enabled || cfg.uuid.empty() || cfg.uuid!=saved_.value("uuid").toString().toStdString() ||
           selectedEpoch_!=epoch || !frame || frame->identity!=epoch ||
           frame->width!=cfg.width || frame->height!=cfg.height ||
           !r.isValid() || r.x()<0 || r.y()<0 ||
           uint64_t(r.x())+r.width()>frame->width || uint64_t(r.y())+r.height()>frame->height)
            return unavailable("unavailable");
        const auto now=os_gettime_ns();
        if(!frame->captured_ns || now<frame->captured_ns || now-frame->captured_ns>1500000000ULL)
            return unavailable("stale");
        const uint64_t count=uint64_t(r.width())*r.height();
        if(count>262144)return unavailable("region-too-large");
        OBSSourceAutoRelease source(obs_get_source_by_uuid(cfg.uuid.c_str()));
        if(!source || obs_source_removed(source))return unavailable("unavailable");
        uint64_t sums[3]{};
        for(int y=r.y();y<=r.bottom();++y){
            const auto *p=frame->pixels.data()+(size_t(y)*frame->width+r.x())*4;
            for(int x=0;x<r.width();++x,p+=4)
                for(int c=0;c<3;++c)sums[c]+=p[c];
        }
        if(capture_->identity_epoch()!=epoch || obs_source_removed(source))return unavailable("unavailable");
        const double red=double(sums[0])/count,green=double(sums[1])/count,blue=double(sums[2])/count;
        return {{"family","Visual"},{"status","received"},
            {"source_uuid",QString::fromStdString(cfg.uuid)},
            {"source",QString::fromUtf8(obs_source_get_name(source)).left(256)},
            {"sequence",QString::number(frame->sequence)},
            {"age_ms",qint64((now-frame->captured_ns)/1000000ULL)},
            {"frame_size",QJsonArray{int(frame->width),int(frame->height)}},
            {"region",QJsonObject{{"x",r.x()},{"y",r.y()},{"w",r.width()},{"h",r.height()}}},
            {"rgb",QJsonArray{red,green,blue}},
            {"luma",.299*red+.587*green+.114*blue},
            {"pixel_count",qint64(count)}};
    }
    soma::VisualAuthoring authoring(){
        soma::VisualAuthoring result;
        const auto token=authoringToken();
        if(token.isEmpty())return result;
        const auto epoch=capture_->identity_epoch();
        const auto cfg=capture_->configuration();const auto frame=featureFrame(epoch);
        if(!frame)return result;
        const auto source=QString::fromStdString(cfg.uuid);
        const auto region=selectedRegion_;
        std::vector<std::pair<QString,soma::visual::Rule>> drafts;
        QJsonArray modes;
        auto add=[&](QString mode,std::optional<soma::visual::Rule> rule){
            if(rule){modes.append(mode);drafts.emplace_back(std::move(mode),std::move(*rule));}
        };
        add("color",soma::visual::makeRule("Draft",source,*frame,region,false,95,85,3));
        add("pattern",soma::visual::makeRule("Draft",source,*frame,region,true,95,85,3));
        QString referenceName;
        if(referenceInvalid_.isEmpty()){
            if(const auto *ref=referenceLibrary_.find(referenceList_->currentData().toString())){
                referenceName=ref->name;
                add("template",soma::visual::makeReferenceRule("Draft",source,*frame,region,*ref,95,85,3));
                if(soma::visual::searchAvailable())
                    add("search",soma::visual::makeSearchRule("Draft",source,*frame,region,*ref,95,85,3));
            }
        }
        if(soma::visual::searchAvailable()&&learnedFeature_&&learnedIdentity_==epoch){
            auto feature=soma::visual::makeFeatureRule("Draft",source,*frame,region,*learnedFeature_,95,85,3);
            if(feature)feature->opticalFlow=flowOption_->isChecked();
            add("features",std::move(feature));
        }
        if(drafts.empty()||authoringToken()!=token)return result;
        QString sourceName;
        {OBSSourceAutoRelease actual(obs_get_source_by_uuid(cfg.uuid.c_str()));if(!actual)return result;
            sourceName=QString::fromUtf8(obs_source_get_name(actual)).left(256);}
        result.token=token;
        result.catalog={{"target","v1"},{"source",sourceName},{"frame_size",QJsonArray{int(frame->width),int(frame->height)}},
            {"region",QJsonArray{region.x(),region.y(),region.width(),region.height()}},{"modes",modes}};
        const auto rgb=soma::visual::sample(*frame,region,false);
        if(rgb.size()==3)result.catalog["baseline_rgb"]=QJsonArray{int(uint8_t(rgb[0])),int(uint8_t(rgb[1])),int(uint8_t(rgb[2]))};
        if(!referenceName.isEmpty()&&(modes.contains("template")||modes.contains("search")))result.catalog["reference"]=referenceName;
        if(modes.contains("features"))result.catalog["learned_features"]=int(learnedFeature_->bytes.size()/soma::visual::featureStride);
        QPointer<Inspector> guard(this);
        result.commit=[guard,token,modes,drafts=std::move(drafts)](const QJsonObject &value)->QString{
            if(!guard||QThread::currentThread()!=guard->thread()||guard->authoringToken()!=token||
                !soma::valid_visual_watcher_value(value,modes))return "stale or invalid";
            const auto mode=value.value("mode").toString();
            auto it=std::find_if(drafts.begin(),drafts.end(),[&](const auto &draft){return draft.first==mode;});
            if(it==drafts.end())return "invalid";
            auto rule=it->second;rule.name=value.value("name").toString();
            rule.enter=value.value("enter").toInt();rule.leave=value.value("leave").toInt();rule.confirm=value.value("confirm").toInt();
            if(!guard->watchers_.add(rule))return "duplicate or invalid watcher";
            guard->pool_->stop();guard->refreshWatchers();
            guard->watcherList_->setCurrentIndex(guard->watcherList_->findData(rule.id));
            guard->watcherStatus_->setText("Copilot watcher saved. Disarmed; arm explicitly when ready.");
            obs_frontend_save();
            const auto &rules=guard->watchers_.rules();
            const bool verified=!guard->watchers_.armed()&&std::any_of(rules.begin(),rules.end(),[&](const auto &r){return r.json()==rule.json();});
            return verified?"verified":"saved; readback not verified";
        };
        return result;
    }
    QJsonArray watcherCaptureStats()const{return pool_->stats();}
    QJsonObject watcherReport(){
        sampleWatchers();
        auto data=watchers_.report(os_gettime_ns());
        data["available"]=ready_&&invalid_.isEmpty()&&watcherInvalid_.isEmpty();
        return data;
    }
    void ready(){
        ready_=true;setEnabled(invalid_.isEmpty());
        refreshReferences();refreshWatchers();
        populate(saved_.value("uuid").toString());
        if(!invalid_.isEmpty())status_->setText("Unsupported saved inspector settings retained");
        else if(saved_.isEmpty())status_->setText("No capture · choose a source and Apply");
    }
    void changing(){
        clearComparison();
        ++referenceGeneration_;learnedFeature_.reset();featureStatus_->setText("Select a textured 32–128 px crop to learn features.");ready_=false;disarmWatchers();setEnabled(false);canvas_->refresh({});freeze_->setChecked(false);
        capture_->configure_uuid("",1920,1080,true,0);
    }
    void cleanup(){
        changing();saved_={};invalid_.clear();
        watchers_=soma::visual::Registry{};watcherInvalid_.clear();
        referenceLibrary_=soma::visual::ReferenceLibrary{};referenceInvalid_.clear();refreshReferences();refreshWatchers();
        capture_->configure_uuid("",1920,1080,true,0);
        fields();
    }
    void save(obs_data_t *data,bool saving){
        if(saving){
            if(data){
                const auto raw=watcherInvalid_.isEmpty()?watchers_.serialize():watcherInvalid_;
                obs_data_set_string(data,watchers_key,raw.constData());
                const auto refs=referenceInvalid_.isEmpty()?referenceLibrary_.serialize():referenceInvalid_;
                obs_data_set_string(data,references_key,refs.constData());
            }
            if(data && (!saved_.isEmpty() || !invalid_.isEmpty())){
                const auto raw=invalid_.isEmpty()?QJsonDocument(saved_).toJson(QJsonDocument::Compact):invalid_;
                obs_data_set_string(data,settings_key,raw.constData());
            }
            return;
        }
        cleanup();
        const QByteArray refs=data?obs_data_get_string(data,references_key):"";
        if(!refs.isEmpty()&&!referenceLibrary_.load(refs))referenceInvalid_=refs;
        refreshReferences();
        const QByteArray wr=data?obs_data_get_string(data,watchers_key):"";
        if(!wr.isEmpty()&&!watchers_.load(wr))watcherInvalid_=wr;
        refreshWatchers();
        const QByteArray raw=data?obs_data_get_string(data,settings_key):"";
        if(raw.isEmpty())return;
        const auto obj=QJsonDocument::fromJson(raw).object();
        auto integer=[&](const char *key,int low,int high){
            const auto v=obj.value(key);const int i=v.toInt(-1);
            return v.isDouble() && v.toDouble()==i && i>=low && i<=high;
        };
        if(obj.size()!=6 || obj.value("version")!=1 || !obj.value("uuid").isString() ||
           !obj.value("enabled").isBool() || !integer("width",1,3840) ||
           !integer("height",1,2160) || !integer("hz",0,60)){
            invalid_=raw;return;
        }
        saved_=obj;fields();
        capture_->configure_uuid(obj.value("uuid").toString().toStdString(),width_->value(),height_->value(),enabled_->isChecked(),rate_->value());
    }
private:
    FrameCapture *capture_;
    WatcherCapturePool *pool_;
    QComboBox *source_;
    QSpinBox *width_,*height_,*rate_;
    QCheckBox *enabled_,*share_;
    QPushButton *apply_,*copy_,*freeze_;
    QLabel *status_,*cursor_,*roi_;
    Canvas *canvas_;
    QPushButton *captureA_,*compareB_,*clearA_;
    QLabel *comparisonStatus_;
    QImage comparisonA_;
    QString comparisonAName_;
    QPointer<QDialog> comparisonDialog_;
    bool comparisonFrameAvailable()const{
        const auto &f=canvas_->frame;
        return ready_&&invalid_.isEmpty()&&f&&f->identity==capture_->identity_epoch()&&
            f->width>0&&f->height>0&&f->width<=3840&&f->height<=2160&&
            f->width==f->logicalWidth()&&f->height==f->logicalHeight()&&
            f->origin_x==0&&f->origin_y==0&&f->pixels.size()==size_t(f->width)*f->height*4;
    }
    QImage copyComparisonFrame()const{
        if(!comparisonFrameAvailable())return {};
        const auto &f=canvas_->frame;
        return QImage(f->pixels.data(),int(f->width),int(f->height),QImage::Format_RGBA8888).copy();
    }
    QString comparisonFrameName()const{
        auto cfg=capture_->configuration();
        auto *source=cfg.uuid.empty()?nullptr:obs_get_source_by_uuid(cfg.uuid.c_str());
        QString name=source?QString::fromUtf8(obs_source_get_name(source)):QStringLiteral("Captured frame");
        if(source)obs_source_release(source);
        return name+QString(" · capture #%1").arg(canvas_->frame->sequence);
    }
    void updateComparisonControls(){
        const bool available=comparisonFrameAvailable();
        const bool hasA=!comparisonA_.isNull();
        const bool same=available&&hasA&&comparisonA_.size()==QSize(canvas_->frame->width,canvas_->frame->height);
        captureA_->setEnabled(available);compareB_->setEnabled(same);clearA_->setEnabled(hasA);
        comparisonStatus_->setText(!hasA?QStringLiteral("A/B: no reference"):
            QString("A: %1 · %2 × %3%4").arg(comparisonAName_).arg(comparisonA_.width()).arg(comparisonA_.height())
            .arg(available&&!same?" · match capture resolution for B":""));
    }
    void clearComparison(){
        if(comparisonDialog_)comparisonDialog_->close();
        comparisonA_=QImage();comparisonAName_.clear();updateComparisonControls();
    }
    void captureComparisonA(){
        auto image=copyComparisonFrame();if(image.isNull())return;
        if(comparisonDialog_)comparisonDialog_->close();
        comparisonAName_=comparisonFrameName();comparisonA_=std::move(image);updateComparisonControls();
    }
    void openComparison(){
        auto b=copyComparisonFrame();if(b.isNull()||comparisonA_.isNull()||b.size()!=comparisonA_.size())return;
        if(comparisonDialog_)comparisonDialog_->close();
        auto *dialog=new QDialog(this);comparisonDialog_=dialog;dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->setObjectName("framebridge.compareDialog");dialog->setWindowTitle("Frame comparison · A / B");
        auto *layout=new QVBoxLayout(dialog);
        auto *label=new QLabel(QString("A: %1\nB: %2\n%3 × %4 · Separate snapshots, not synchronized")
            .arg(comparisonAName_,comparisonFrameName()).arg(b.width()).arg(b.height()));
        label->setTextFormat(Qt::PlainText);label->setWordWrap(true);layout->addWidget(label);
        auto *controls=new QHBoxLayout;
        auto *mode=new QComboBox;mode->setObjectName("framebridge.compareMode");mode->setAccessibleName("Comparison view");
        mode->addItem("A/B wipe","wipe");mode->addItem("Difference heatmap","difference");
        auto *zoom=new QComboBox;zoom->setObjectName("framebridge.compareZoom");zoom->setAccessibleName("Shared zoom");
        zoom->addItem("Fit",1);for(int z:{2,4,8})zoom->addItem(QString("%1× fit").arg(z),z);
        controls->addWidget(mode,1);controls->addWidget(zoom);layout->addLayout(controls);
        auto *view=new ComparisonCanvas(comparisonA_,std::move(b),dialog);layout->addWidget(view,1);
        auto *pixel=new QLabel("Hover over image for A/B RGBA values");pixel->setObjectName("framebridge.comparePixel");
        pixel->setTextFormat(Qt::PlainText);pixel->setWordWrap(true);
        pixel->setMinimumHeight(3*pixel->fontMetrics().lineSpacing());layout->addWidget(pixel);
        view->readout=[pixel](QString text){pixel->setText(text);};
        connect(zoom,qOverload<int>(&QComboBox::currentIndexChanged),view,[view,zoom]{view->setZoom(zoom->currentData().toInt());});
        auto *row=new QHBoxLayout;row->addWidget(new QLabel("B only"));
        auto *wipe=new QSlider(Qt::Horizontal);wipe->setRange(0,100);wipe->setValue(50);wipe->setObjectName("framebridge.compareWipe");
        wipe->setAccessibleName("Amount of frame A shown");row->addWidget(wipe,1);row->addWidget(new QLabel("A only"));layout->addLayout(row);
        connect(wipe,&QSlider::valueChanged,view,&ComparisonCanvas::setWipe);
        auto *legend=new QLabel("Difference: black = identical; white = maximum channel difference (8-bit RGBA).");
        legend->setWordWrap(true);legend->hide();layout->addWidget(legend);
        connect(mode,qOverload<int>(&QComboBox::currentIndexChanged),view,[view,mode,wipe,legend]{
            const bool diff=mode->currentData()=="difference";wipe->setEnabled(!diff);legend->setVisible(diff);view->setDifference(diff);
        });
        auto *close=new QPushButton("Close");connect(close,&QPushButton::clicked,dialog,&QDialog::close);layout->addWidget(close);
        dialog->resize(680,520);dialog->show();
    }
    soma::visual::Registry watchers_;
    QByteArray watcherInvalid_;
    QLineEdit *watcherName_;
    QComboBox *watcherList_;
    QSpinBox *enter_,*leave_,*confirm_;
    QPushButton *color_,*pattern_,*remove_,*arm_,*editWatcher_,*hsv_;
    QLabel *watcherStatus_;
    QPushButton *learnFeature_,*saveFeature_;
    QCheckBox *flowOption_;
    QLabel *featureStatus_;
    std::optional<soma::visual::FeatureTemplate> learnedFeature_;
    uint64_t learnedIdentity_=0;
    soma::visual::ReferenceLibrary referenceLibrary_;
    QByteArray referenceInvalid_;
    uint64_t referenceGeneration_=0,authoringRevision_=0;
    QLineEdit *referenceName_;
    QComboBox *referenceList_;
    QLabel *referencePreview_,*referenceStatus_;
    QPushButton *captureReference_,*importReference_,*deleteReference_,*useReference_,*editMask_,*searchReference_;
    void updateReferenceControls(){
        const bool edit=ready_&&invalid_.isEmpty()&&referenceInvalid_.isEmpty()&&!watchers_.armed();
        const bool named=soma::visual::validName(referenceName_->text().trimmed());
        const bool room=referenceLibrary_.items().size()<soma::visual::maxReferences;
        const auto *ref=referenceLibrary_.find(referenceList_->currentData().toString());
        captureReference_->setEnabled(edit&&named&&room&&canvas_->frame&&selectedRegion_.isValid()&&
            selectedEpoch_==capture_->identity_epoch());
        importReference_->setEnabled(edit&&named&&room);
        deleteReference_->setEnabled(edit&&ref);editMask_->setEnabled(edit&&ref);
        referenceName_->setEnabled(edit);
        useReference_->setEnabled(edit&&ref&&pattern_->isEnabled());
        searchReference_->setEnabled(edit&&ref&&pattern_->isEnabled()&&soma::visual::searchAvailable()&&
            ref->width>=2&&ref->height>=2&&selectedRegion_.width()>=ref->width&&selectedRegion_.height()>=ref->height&&
            selectedRegion_.width()<=soma::visual::maxSearchSide&&selectedRegion_.height()<=soma::visual::maxSearchSide);
        const auto id=ref?ref->id:QString();
        if(referencePreview_->property("referenceId").toString()==id)return;
        referencePreview_->setProperty("referenceId",id);
        if(ref){
            const QImage image(reinterpret_cast<const uchar *>(ref->rgba.constData()),ref->width,ref->height,QImage::Format_RGBA8888);
            referencePreview_->setPixmap(QPixmap::fromImage(image).scaled(48,48,Qt::KeepAspectRatio,Qt::FastTransformation));
            referencePreview_->setToolTip(QString("%1 × %2 sampled RGBA").arg(ref->width).arg(ref->height));
        }else {referencePreview_->clear();referencePreview_->setToolTip({});}
    }
    void refreshReferences(){
        ++authoringRevision_;
        const auto id=referenceList_->currentData().toString();
        referencePreview_->setProperty("referenceId",QVariant());
        QSignalBlocker block(referenceList_);
        referenceList_->clear();
        for(const auto &ref:referenceLibrary_.items())referenceList_->addItem(ref.name,ref.id);
        if(referenceList_->findData(id)>=0)referenceList_->setCurrentIndex(referenceList_->findData(id));
        referenceStatus_->setText(referenceInvalid_.isEmpty()?"Templates store small RGBA samples in this collection.":"Unsupported saved template data retained.");
        updateReferenceControls();
    }
    void saveReference(std::optional<soma::visual::Reference> ref){
        if(!ref||!referenceLibrary_.add(*ref)){
            referenceStatus_->setText("Use a unique name and a nonempty visible crop (maximum eight templates).");return;
        }
        referenceName_->clear();refreshReferences();referenceList_->setCurrentIndex(referenceList_->findData(ref->id));
        referenceStatus_->setText("Saved template. Select a live region and create a watcher from it.");obs_frontend_save();
    }
    void saveCrop(){
        if(!captureReference_->isEnabled())return;
        const auto epoch=capture_->identity_epoch();
        const auto frame=canvas_->frame;
        if(!frame||frame->identity!=epoch||selectedEpoch_!=epoch||
           (!canvas_->frozen&&!soma::visual::fresh(*frame,os_gettime_ns()))){
            referenceStatus_->setText("Select a valid preview crop.");return;
        }
        auto ref=soma::visual::Reference::capture(referenceName_->text(),*frame,selectedRegion_);
        if(capture_->identity_epoch()!=epoch)return;
        saveReference(std::move(ref));
    }
    void editReferenceMask(){
        if(!editMask_->isEnabled())return;
        const auto id=referenceList_->currentData().toString();
        const auto *ref=referenceLibrary_.find(id);if(!ref)return;
        const auto generation=referenceGeneration_;
        QDialog dialog(this);dialog.setObjectName("soma-mask-editor");dialog.setWindowTitle("Edit reference mask");
        auto *layout=new QVBoxLayout(&dialog);
        auto *hint=new QLabel("Click or drag to include/exclude sampled pixels. Dark crossed pixels are ignored. Existing watchers retain their copies.");
        hint->setWordWrap(true);layout->addWidget(hint);
        auto *editor=new MaskCanvas(*ref,&dialog);layout->addWidget(editor,1);
        auto *count=new QLabel;count->setObjectName("soma-mask-count");layout->addWidget(count);
        auto *row=new QHBoxLayout;
        auto *all=new QPushButton("Include all"),*restore=new QPushButton("Restore");
        row->addWidget(all);row->addWidget(restore);layout->addLayout(row);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);
        layout->addWidget(buttons);
        editor->changed=[&]{
            const auto mask=editor->mask();const auto included=mask.count(char(1));
            count->setText(QString("%1 / %2 included").arg(included).arg(mask.size()));
            buttons->button(QDialogButtonBox::Save)->setEnabled(included>0);
        };
        connect(all,&QPushButton::clicked,&dialog,[&]{editor->includeAll();});
        connect(restore,&QPushButton::clicked,&dialog,[&]{editor->restore();});
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        editor->changed();dialog.resize(340,420);
        if(dialog.exec()!=QDialog::Accepted||generation!=referenceGeneration_||!ready_||
           watchers_.armed()||!referenceInvalid_.isEmpty())return;
        if(referenceLibrary_.setMask(id,editor->mask())){
            refreshReferences();referenceStatus_->setText("Mask saved. New watchers use it; existing watchers are unchanged.");
            obs_frontend_save();
        }
    }
    void importTemplate(){
        if(!importReference_->isEnabled())return;
        const auto generation=referenceGeneration_;
        const auto name=referenceName_->text();
        const auto path=QFileDialog::getOpenFileName(this,"Import reference PNG",{},"PNG images (*.png)",nullptr,QFileDialog::DontUseNativeDialog);
        if(path.isEmpty()||generation!=referenceGeneration_||!ready_||watchers_.armed())return;
        QFileInfo info(path);
        if(!info.isFile()||info.size()>16*1024*1024){referenceStatus_->setText("PNG exceeds the import bounds or is unreadable.");return;}
        QImageReader reader(path,"png");reader.setDecideFormatFromContent(false);
        const auto size=reader.size();
        if(!size.isValid()||
           size.width()>3840||size.height()>2160||uint64_t(size.width())*size.height()>4*1024*1024){
            referenceStatus_->setText("PNG exceeds the import bounds or is unreadable.");return;
        }
        auto image=reader.read().convertToFormat(QImage::Format_RGBA8888);
        if(image.isNull()||image.size()!=size){referenceStatus_->setText("PNG could not be decoded.");return;}
        PixelFrame f;f.width=image.width();f.height=image.height();f.pixels.resize(size_t(f.width)*f.height*4);
        for(int y=0;y<image.height();++y)
            std::copy_n(image.constScanLine(y),size_t(f.width)*4,f.pixels.data()+size_t(y)*f.width*4);
        saveReference(soma::visual::Reference::capture(name,f,QRect(0,0,image.width(),image.height())));
    }
    void updateWatcherControls(){
        const bool edit=ready_&&invalid_.isEmpty()&&watcherInvalid_.isEmpty()&&!watchers_.armed();
        const bool add=edit&&!canvas_->frozen&&selectedRegion_.isValid()&&selectedEpoch_==capture_->identity_epoch()&&
            !watcherName_->text().trimmed().isEmpty()&&watchers_.rules().size()<soma::visual::maxRules;
        color_->setEnabled(add);pattern_->setEnabled(add);
        hsv_->setEnabled(add&&soma::visual::searchAvailable()&&selectedRegion_.width()<=soma::visual::maxSearchSide&&
            selectedRegion_.height()<=soma::visual::maxSearchSide);
        if(learnedFeature_&&learnedIdentity_!=capture_->identity_epoch()){
            learnedFeature_.reset();featureStatus_->setText("Capture changed. Learn a new feature crop.");
        }
        const bool featureEdit=edit&&soma::visual::searchAvailable()&&!canvas_->frozen&&selectedRegion_.isValid()&&
            selectedEpoch_==capture_->identity_epoch();
        learnFeature_->setEnabled(featureEdit&&selectedRegion_.width()>=32&&selectedRegion_.height()>=32&&
            selectedRegion_.width()<=128&&selectedRegion_.height()<=128);
        flowOption_->setEnabled(edit&&soma::visual::searchAvailable());
        saveFeature_->setEnabled(add&&featureEdit&&learnedFeature_&&selectedRegion_.width()>=32&&selectedRegion_.height()>=32&&
            selectedRegion_.width()<=soma::visual::maxSearchSide&&selectedRegion_.height()<=soma::visual::maxSearchSide);
        remove_->setEnabled(edit&&watcherList_->currentIndex()>=0);
        editWatcher_->setEnabled(edit&&watcherList_->currentIndex()>=0);
        arm_->setEnabled(ready_&&invalid_.isEmpty()&&watcherInvalid_.isEmpty()&&!watchers_.rules().empty());
        watcherName_->setEnabled(edit);enter_->setEnabled(edit);leave_->setEnabled(edit);confirm_->setEnabled(edit);
        updateReferenceControls();
    }
    void refreshWatchers(){
        const auto id=watcherList_->currentData().toString();
        QSignalBlocker block(watcherList_);
        watcherList_->clear();
        for(const auto &r:watchers_.rules())
            watcherList_->addItem(r.name+(r.featuring()?QString(" · features"):r.hsv?(r.shape==soma::visual::ShapeKind::Any?QString(" · HSV"):QString(" · ")+soma::visual::shapeName(r.shape)):r.searching()?" · search":!r.mask.isEmpty()?" · template":r.pattern?" · pattern":" · color"),r.id);
        if(watcherList_->findData(id)>=0)watcherList_->setCurrentIndex(watcherList_->findData(id));
        {QSignalBlocker b(arm_);arm_->setChecked(watchers_.armed());}
        arm_->setText(watchers_.armed()?"Disarm watchers":"Arm watchers");
        arm_->setToolTip("Monitor all saved source/size pairs independently at 10 Hz, sharing a 1920 × 1080 pixel budget. Changing the preview does not change the armed sources.");
        if(!watcherInvalid_.isEmpty())watcherStatus_->setText("Unsupported saved watcher data retained.");
        else if(watchers_.rules().empty())watcherStatus_->setText("Select a region to save a watcher. Patterns save a small RGB sample in this collection.");
        updateWatcherControls();
    }
    void disarmWatchers(){
        watchers_.disarm();pool_->stop();
        refreshWatchers();
        if(!watchers_.rules().empty()&&watcherInvalid_.isEmpty())watcherStatus_->setText("Disarmed. Arm explicitly to monitor all saved sources.");
    }
    void editSavedWatcher(){
        if(!editWatcher_->isEnabled())return;
        const auto id=watcherList_->currentData().toString();
        const auto found=std::find_if(watchers_.rules().begin(),watchers_.rules().end(),
            [&](const auto &r){return r.id==id;});
        if(found==watchers_.rules().end())return;
        const auto original=*found;
        const auto generation=referenceGeneration_;
        const auto epoch=watchers_.report().value("epoch");
        QDialog dialog(this);dialog.setObjectName("soma-watcher-editor");dialog.setWindowTitle("Edit visual watcher");
        auto *layout=new QVBoxLayout(&dialog);auto *form=new QFormLayout;
        auto *name=new QLineEdit(original.name);name->setMaxLength(64);name->setObjectName("soma-edit-watcher-name");
        auto *match=number("soma-edit-watcher-enter",1,100,original.enter);match->setSuffix("%");
        auto *release=number("soma-edit-watcher-leave",0,99,original.leave);release->setSuffix("%");
        auto *confirm=number("soma-edit-watcher-confirm",2,10,original.confirm);
        form->addRow("Name",name);form->addRow("Match",match);form->addRow("Release",release);form->addRow("Confirm frames",confirm);
        QString sourceName="Missing source";
        {
            OBSSourceAutoRelease source(obs_get_source_by_uuid(original.source.toUtf8().constData()));
            if(source)sourceName=QString::fromUtf8(obs_source_get_name(source));
        }
        auto *binding=new QLabel(QString("%1 · %2 × %3")
            .arg(sourceName)
            .arg(original.width).arg(original.height));binding->setTextFormat(Qt::PlainText);binding->setWordWrap(true);
        form->addRow("Saved source",binding);
        auto *baseWidth=number("soma-edit-watcher-base-width",2,std::max(2,std::min(128,original.region.width())),original.nominalSize().width());
        auto *baseHeight=number("soma-edit-watcher-base-height",2,std::max(2,std::min(128,original.region.height())),original.nominalSize().height());
        if(original.searching()){
            auto *reset=new QPushButton("Use sampled size");
            auto *row=new QHBoxLayout;row->addWidget(baseWidth);row->addWidget(baseHeight);
            form->addRow("Nominal width × height",row);form->addRow(QString("Reference: %1 × %2 samples").arg(original.search.width()).arg(original.search.height()),reset);
            connect(reset,&QPushButton::clicked,&dialog,[&]{baseWidth->setValue(original.search.width());baseHeight->setValue(original.search.height());});
        }else {baseWidth->hide();baseHeight->hide();baseWidth->setParent(&dialog);baseHeight->setParent(&dialog);}
        auto *flow=new QCheckBox("Track between feature matches");
        flow->setObjectName("soma-edit-watcher-flow");flow->setChecked(original.opticalFlow);
        if(original.featuring())form->addRow("Optical flow",flow);
        else {flow->setParent(&dialog);flow->hide();}
        std::optional<HsvForm> hsvForm;
        if(original.hsv)hsvForm.emplace(form,original);
        layout->addLayout(form);
        auto *hint=new QLabel(original.hsv?"The saved source, region and UUID remain unchanged. HSV score is largest connected area / target area, capped at 100%. Re-arm after saving.":
            "The source, selected region, saved pixels, mask and watcher UUID are unchanged. Re-arm explicitly after saving.");
        hint->setWordWrap(true);layout->addWidget(hint);
        auto *error=new QLabel;error->setWordWrap(true);error->setTextFormat(Qt::PlainText);layout->addWidget(error);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);layout->addWidget(buttons);
        auto candidate=[&]{
            auto r=original;r.name=name->text().trimmed();r.enter=match->value();r.leave=release->value();r.confirm=confirm->value();
            if(r.searching()){
                const QSize size(baseWidth->value(),baseHeight->value());
                r.searchBase=size==r.search?QSize():size;
            }
            if(r.featuring())r.opticalFlow=flow->isChecked();
            if(hsvForm&&!hsvForm->apply(r))r.target.clear();
            return r;
        };
        auto validate=[&]{
            const auto r=candidate();
            const bool duplicate=std::any_of(watchers_.rules().begin(),watchers_.rules().end(),
                [&](const auto &other){return other.id!=r.id&&other.name.compare(r.name,Qt::CaseInsensitive)==0;});
            const bool ok=r.valid()&&!duplicate;
            error->setText(ok?QString():QString("Use a unique name, valid dimensions and a release threshold below match."));
            buttons->button(QDialogButtonBox::Save)->setEnabled(ok);
        };
        connect(name,&QLineEdit::textChanged,&dialog,validate);
        if(hsvForm)hsvForm->connectChanges(&dialog,validate);
        connect(flow,&QCheckBox::toggled,&dialog,validate);
        for(auto *spin:{match,release,confirm,baseWidth,baseHeight})connect(spin,&QSpinBox::valueChanged,&dialog,validate);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        validate();
        if(dialog.exec()!=QDialog::Accepted||generation!=referenceGeneration_||!ready_||
           !invalid_.isEmpty()||!watcherInvalid_.isEmpty()||watchers_.armed()||watchers_.report().value("epoch")!=epoch)return;
        const auto current=std::find_if(watchers_.rules().begin(),watchers_.rules().end(),[&](const auto &r){return r.id==id;});
        if(current==watchers_.rules().end()||current->json()!=original.json())return;
        auto r=candidate();
        if(r.json()==original.json())return;
        if(watchers_.replace(std::move(r))){
            pool_->stop();refreshWatchers();watcherStatus_->setText("Updated watcher. Its Timeline binding is unchanged. Arm to begin a new baseline.");
            obs_frontend_save();
        }
    }
    QString authoringToken(){
        if(!ready_||!share_->isChecked()||!invalid_.isEmpty()||!watcherInvalid_.isEmpty()||watchers_.armed()||
           watchers_.rules().size()>=soma::visual::maxRules||!selectedRegion_.isValid()||
           uint64_t(selectedRegion_.width())*selectedRegion_.height()>262144)return {};
        const auto epoch=capture_->identity_epoch();
        auto frame=featureFrame(epoch);if(!frame)return {};
        const auto cfg=capture_->configuration();
        OBSSourceAutoRelease actual(obs_get_source_by_uuid(cfg.uuid.c_str()));
        if(!actual||obs_source_removed(actual)||!obs_source_enabled(actual)||capture_->identity_epoch()!=epoch)return {};
        const auto name=QString::fromUtf8(obs_source_get_name(actual));
        if(name.isEmpty()||name.size()>256)return {};
        return QString::fromUtf8(QJsonDocument(QJsonArray{QString::number(authoringRevision_),QString::number(referenceGeneration_),
            QString::number(epoch),watchers_.report().value("epoch"),QString::fromStdString(cfg.uuid),name}).toJson(QJsonDocument::Compact));
    }
    PixelSnapshots::Readable featureFrame(uint64_t epoch){
        const auto cfg=capture_->configuration();auto frame=capture_->snapshot();
        if(!ready_||!cfg.enabled||cfg.uuid.empty()||cfg.uuid!=saved_.value("uuid").toString().toStdString()||
           selectedEpoch_!=epoch||!frame||frame->identity!=epoch||frame->width!=cfg.width||frame->height!=cfg.height||
           !soma::visual::fresh(*frame,os_gettime_ns())||canvas_->frozen)return {};
        return frame;
    }
    void learnFeatureCrop(){
        if(!learnFeature_->isEnabled())return;
        ++authoringRevision_;
        const auto epoch=capture_->identity_epoch();auto frame=featureFrame(epoch);
        if(!frame)return;
        auto learned=soma::visual::learnFeatures(*frame,selectedRegion_);
        if(!learned||capture_->identity_epoch()!=epoch){
            learnedFeature_.reset();featureStatus_->setText("Not enough distributed features. Select a more textured crop.");updateWatcherControls();return;
        }
        learnedFeature_=std::move(learned);learnedIdentity_=epoch;
        featureStatus_->setText(QString("Learned %1 features. Select a search region and name the watcher.")
            .arg(learnedFeature_->bytes.size()/soma::visual::featureStride));
        updateWatcherControls();
    }
    void addFeatureWatcher(){
        if(!saveFeature_->isEnabled()||!learnedFeature_)return;
        const auto epoch=capture_->identity_epoch();auto frame=featureFrame(epoch);
        if(!frame||learnedIdentity_!=epoch)return;
        const auto cfg=capture_->configuration();
        auto rule=soma::visual::makeFeatureRule(watcherName_->text(),QString::fromStdString(cfg.uuid),*frame,
            selectedRegion_,*learnedFeature_,enter_->value(),leave_->value(),confirm_->value());
        if(rule)rule->opticalFlow=flowOption_->isChecked();
        if(!rule||capture_->identity_epoch()!=epoch||!watchers_.add(*rule)){
            featureStatus_->setText("Use a unique name and valid search region and thresholds.");return;
        }
        learnedFeature_.reset();watcherName_->clear();refreshWatchers();watcherList_->setCurrentIndex(watcherList_->findData(rule->id));
        featureStatus_->setText("Feature watcher saved. Arm explicitly to start detection.");obs_frontend_save();
    }
    void addHsvWatcher(){
        if(!hsv_->isEnabled())return;
        const auto epoch=capture_->identity_epoch(),generation=referenceGeneration_;
        const auto registryEpoch=watchers_.report().value("epoch");
        const auto cfg=capture_->configuration();auto frame=capture_->snapshot();
        const auto region=selectedRegion_;
        if(!ready_||!frame||frame->identity!=epoch||selectedEpoch_!=epoch||!cfg.enabled||
           cfg.uuid!=saved_.value("uuid").toString().toStdString()||frame->width!=cfg.width||frame->height!=cfg.height||
           !soma::visual::fresh(*frame,os_gettime_ns()))return;
        const auto rgb=soma::visual::sample(*frame,region,false);
        auto r=soma::visual::makeHsvRule(watcherName_->text(),QString::fromStdString(cfg.uuid),*frame,region,rgb,
            {20,64,64,std::min(16,region.width()*region.height())},enter_->value(),leave_->value(),confirm_->value());
        frame.reset();
        if(!r){watcherStatus_->setText("Select a valid search region, name and thresholds.");return;}
        QDialog dialog(this);dialog.setObjectName("soma-hsv-editor");dialog.setWindowTitle("Find color in region");
        auto *layout=new QVBoxLayout(&dialog);auto *form=new QFormLayout;
        HsvForm controls(form,*r);layout->addLayout(form);
        auto *hint=new QLabel("The suggested color is the region's mean RGB. Set the target color explicitly. Match score is the largest connected matching area divided by the target area, capped at 100%. Disconnected specks do not add together.");
        hint->setWordWrap(true);layout->addWidget(hint);
        auto *buttons=new QDialogButtonBox(QDialogButtonBox::Save|QDialogButtonBox::Cancel);layout->addWidget(buttons);
        auto validate=[&]{auto draft=*r;buttons->button(QDialogButtonBox::Save)->setEnabled(controls.apply(draft));};
        controls.connectChanges(&dialog,validate);
        connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);validate();
        if(dialog.exec()!=QDialog::Accepted||!ready_||generation!=referenceGeneration_||watchers_.armed()||
           !invalid_.isEmpty()||!watcherInvalid_.isEmpty()||registryEpoch!=watchers_.report().value("epoch")||
           epoch!=capture_->identity_epoch()||selectedEpoch_!=epoch||selectedRegion_!=region)return;
        if(!controls.apply(*r)||!watchers_.add(*r)){watcherStatus_->setText("Use a unique name and valid HSV settings.");return;}
        watcherName_->clear();refreshWatchers();watcherList_->setCurrentIndex(watcherList_->findData(r->id));
        watcherStatus_->setText("Saved HSV detector. Arm watchers to start detection.");obs_frontend_save();
    }
    void addWatcher(bool pattern,bool fromReference=false,bool search=false){
        if(!ready_||!watcherInvalid_.isEmpty()||watchers_.armed()||canvas_->frozen)return;
        const auto epoch=capture_->identity_epoch();
        auto cfg=capture_->configuration();auto frame=capture_->snapshot();
        if(!frame||frame->identity!=epoch||selectedEpoch_!=epoch||!cfg.enabled||
           cfg.uuid!=saved_.value("uuid").toString().toStdString()||
           frame->width!=cfg.width||frame->height!=cfg.height||
           !soma::visual::fresh(*frame,os_gettime_ns())){
            watcherStatus_->setText("A fresh applied capture and region are required.");return;
        }
        std::optional<soma::visual::Rule> r;
        if(fromReference){
            const auto *ref=referenceLibrary_.find(referenceList_->currentData().toString());
            if(!ref||!referenceInvalid_.isEmpty())return;
            if(search){
                if(!soma::visual::searchAvailable())return;
                r=soma::visual::makeSearchRule(watcherName_->text(),QString::fromStdString(cfg.uuid),*frame,selectedRegion_,*ref,
                    enter_->value(),leave_->value(),confirm_->value());
            }else r=soma::visual::makeReferenceRule(watcherName_->text(),QString::fromStdString(cfg.uuid),*frame,selectedRegion_,*ref,
                enter_->value(),leave_->value(),confirm_->value());
        }else r=soma::visual::makeRule(watcherName_->text(),QString::fromStdString(cfg.uuid),*frame,selectedRegion_,
            pattern,enter_->value(),leave_->value(),confirm_->value());
        if(!r||capture_->identity_epoch()!=epoch||!watchers_.add(*r)){
            watcherStatus_->setText("Use a unique name, valid thresholds (release below match), and at most four watchers.");return;
        }
        watcherName_->clear();refreshWatchers();
        watcherList_->setCurrentIndex(watcherList_->findData(r->id));
        watcherStatus_->setText("Saved. Arm watchers to start detection.");obs_frontend_save();
    }
    void sampleWatchers(){
        if(!watchers_.armed())return;
        if(!ready_||!pool_->sample(watchers_)){
            disarmWatchers();
            watcherStatus_->setText("Disarmed: a watcher source changed, stopped or failed to publish a fresh frame.");
            return;
        }
        if(isVisible()){
            QStringList lines;
            for(const auto &v:watchers_.report().value("watchers").toArray()){
                auto o=v.toObject();
                lines<<o.value("name").toString()+": "+o.value("state").toString()+
                    (o.value("score").toDouble()<0?QString():QString(" (%1%)").arg(o.value("score").toDouble()*100,0,'f',1));
            }
            watcherStatus_->setText(lines.join("\n"));
        }
    }
    bool ready_=false;
    QJsonObject saved_;
    QByteArray invalid_;
    QElapsedTimer elapsed_;
    uint64_t lastBytes_=0,previewEpoch_=0,selectedEpoch_=0;
    QRect selectedRegion_;
    double bytesPerSecond_=0;
    QSpinBox *number(const char *id,int low,int high,int initial){
        auto *w=new QSpinBox;w->setObjectName(id);w->setRange(low,high);w->setValue(initial);return w;
    }
    void fields(){
        width_->setValue(saved_.value("width").toInt(640));
        height_->setValue(saved_.value("height").toInt(360));
        rate_->setValue(saved_.value("hz").toInt(10));
        enabled_->setChecked(saved_.value("enabled").toBool(true));
    }
    void populate(const QString &id){
        QSignalBlocker block(source_);
        source_->clear();source_->addItem("No capture",QString());
        auto add=[](QComboBox *box,obs_source_t *s){
            if(!s || obs_source_removed(s) || !(obs_source_get_output_flags(s)&OBS_SOURCE_VIDEO))return;
            QString uuid=QString::fromUtf8(obs_source_get_uuid(s));
            if(!uuid.isEmpty() && box->findData(uuid)<0)box->addItem(QString::fromUtf8(obs_source_get_name(s)),uuid);
        };
        obs_frontend_source_list scenes{};obs_frontend_get_scenes(&scenes);
        for(size_t i=0;i<scenes.sources.num;++i)add(source_,scenes.sources.array[i]);
        obs_frontend_source_list_free(&scenes);
        obs_enum_sources([](void *p,obs_source_t *s){auto *b=static_cast<QComboBox *>(p);
            if(s && !obs_source_removed(s) && (obs_source_get_output_flags(s)&OBS_SOURCE_VIDEO)){
                const auto u=QString::fromUtf8(obs_source_get_uuid(s));
                if(!u.isEmpty() && b->findData(u)<0)b->addItem(QString::fromUtf8(obs_source_get_name(s)),u);
            }return true;},source_);
        if(!id.isEmpty() && source_->findData(id)<0)source_->addItem("Missing source · select replacement",id);
        source_->setCurrentIndex(qMax(0,source_->findData(id)));
    }
    void updatePreview(){
        if(!ready_ || !invalid_.isEmpty())return;
        const auto epoch=capture_->identity_epoch();
        if(previewEpoch_!=epoch){canvas_->refresh({});previewEpoch_=epoch;}
        auto cfg=capture_->configuration();
        auto frame=capture_->snapshot();
        if(epoch!=capture_->identity_epoch())frame.reset();
        canvas_->detections.clear();
        if(frame&&!canvas_->frozen&&watchers_.armed()){
            const auto rows=watchers_.report().value("watchers").toArray();
            for(qsizetype i=0;i<rows.size();++i){
                const auto &rule=watchers_.rules()[size_t(i)];
                if(rule.source!=QString::fromStdString(cfg.uuid)||rule.width!=int(frame->width)||rule.height!=int(frame->height))continue;
                const auto box=rows[i].toObject().value("box").toArray();
                if(box.size()==4)canvas_->detections.append({QRect(box[0].toInt(),box[1].toInt(),box[2].toInt(),box[3].toInt()),rule.name+(rows[i].toObject().value("tracking").toBool()?QString(" · tracking"):QString())});
            }
        }
        canvas_->refresh(frame);
        updateComparisonControls();
        updateReferenceControls();
        if(freeze_->isChecked()!=canvas_->frozen)freeze_->setChecked(canvas_->frozen);
        const auto bytes=capture_->transfer_bytes();
        if(elapsed_.elapsed()>=1000){bytesPerSecond_=double(bytes-lastBytes_)*1000/elapsed_.restart();lastBytes_=bytes;}
        obs_source_t *source=!cfg.uuid.empty()?obs_get_source_by_uuid(cfg.uuid.c_str()):
            !cfg.name.empty()?obs_get_source_by_name(cfg.name.c_str()):nullptr;
        const QString name=source?QString::fromUtf8(obs_source_get_name(source)):QString();
        if(source)obs_source_release(source);
        const QString state=!cfg.enabled?"Disabled":cfg.uuid.empty()&&cfg.name.empty()?"No capture":
            name.isEmpty()?"Source missing":frame?"Ready":"Waiting for frame";
        status_->setText(QString("%1 · %2 · %3 × %4 · %5\n%6 MiB/s mapped · %7 published · %8 pool drops")
            .arg(state,name).arg(cfg.width).arg(cfg.height)
            .arg(cfg.hz?QString::number(cfg.hz)+" Hz":"Every tick")
            .arg(bytesPerSecond_/1048576,0,'f',2).arg(capture_->publications()).arg(capture_->dropped()));
    }
};
QPointer<Inspector> dock;
std::unique_ptr<FrameCapture> capture;
std::unique_ptr<WatcherCapturePool> watcherPool;
std::unique_ptr<ReferenceStore> references;
std::atomic<bool> active{false};
std::atomic<unsigned> warmup{0};
bool save_registered=false,tick_registered=false,procedures_registered=false;

void tick(void *,float){
    if(!active.load(std::memory_order_acquire))return;
    auto n=warmup.load(std::memory_order_relaxed);
    if(n<5){warmup.fetch_add(1,std::memory_order_relaxed);return;}
    capture->tick();
    watcherPool->tick();
}
void save_callback(obs_data_t *data,bool saving,void *){if(dock)dock->save(data,saving);}
}

QWidget *soma_visual_create(){
    if(capture)return nullptr;
    capture=std::make_unique<FrameCapture>();
    references=std::make_unique<ReferenceStore>();
    watcherPool=std::make_unique<WatcherCapturePool>();
    dock=new Inspector(capture.get(),watcherPool.get());
    obs_frontend_add_save_callback(save_callback,nullptr);save_registered=true;
    obs_add_tick_callback(tick,nullptr);tick_registered=true;
    return dock;
}

void soma_visual_register_procedures(){
    if(!capture || procedures_registered)return;
    // OBS post_load runs after all module load callbacks. Do not claim the
    // legacy global names if another module already implements them.
    calldata_t d;calldata_init(&d);
    const bool legacy=obs_get_module("obs-framebridge") ||
        proc_handler_call(obs_get_proc_handler(),"framebuffer_is_ready",&d);
    calldata_free(&d);
    lua_api_register(capture.get(),references.get(),!legacy);
    proc_handler_add(obs_get_proc_handler(),"void soma_framebuffer_observation_v1(out string json)",
        [](void *,calldata_t *args){
            const auto json=QJsonDocument(soma_visual_observation()).toJson(QJsonDocument::Compact);
            calldata_set_string(args,"json",json.constData());
        },nullptr);
    proc_handler_add(obs_get_proc_handler(),"void soma_visual_watchers_v1(out string json)",
        [](void *,calldata_t *args){
            QJsonObject result{{"version",1},{"available",false},{"armed",false}};
            auto *app=QCoreApplication::instance();
            if(app&&app->thread()==QThread::currentThread()&&dock)result=dock->watcherReport();
            const auto json=QJsonDocument(result).toJson(QJsonDocument::Compact);
            calldata_set_string(args,"json",json.constData());
        },nullptr);
    proc_handler_add(obs_get_proc_handler(),"void soma_visual_capture_stats_v1(out string json)",
        [](void *,calldata_t *args){
            QJsonArray rows;auto *app=QCoreApplication::instance();
            if(app&&app->thread()==QThread::currentThread()&&dock)rows=dock->watcherCaptureStats();
            const auto json=QJsonDocument(rows).toJson(QJsonDocument::Compact);
            calldata_set_string(args,"json",json.constData());
        },nullptr);
    procedures_registered=true;
}

void soma_visual_event(obs_frontend_event event){
    if(!dock)return;
    switch(event){
    case OBS_FRONTEND_EVENT_FINISHED_LOADING:
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGED:
        dock->ready();warmup=0;active.store(true,std::memory_order_release);break;
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CHANGING:
        active.store(false,std::memory_order_release);dock->changing();break;
    case OBS_FRONTEND_EVENT_SCENE_COLLECTION_CLEANUP:
        active.store(false,std::memory_order_release);dock->cleanup();break;
    case OBS_FRONTEND_EVENT_EXIT:
        soma_visual_stop();break;
    default:break;
    }
}

void soma_visual_stop(){
    active.store(false,std::memory_order_release);
    if(tick_registered){obs_remove_tick_callback(tick,nullptr);tick_registered=false;}
    if(save_registered){obs_frontend_remove_save_callback(save_callback,nullptr);save_registered=false;}
    if(dock)dock->changing();
    if(procedures_registered){lua_api_unregister();procedures_registered=false;}
}

void soma_visual_destroy(){
    soma_visual_stop();
    // The containing dock is removed first, so no widget can access
    // the service during resource destruction.
    if(dock)delete dock.data();
    dock=nullptr;
    if(capture)capture->destroy_graphics();
    if(watcherPool)watcherPool->destroy();
    watcherPool.reset();
    capture.reset();references.reset();
}

QJsonObject soma_visual_observation(){
    auto *app=QCoreApplication::instance();
    if(!app || app->thread()!=QThread::currentThread() || !dock)
        return {{"family","Visual"},{"status","unavailable"},{"observations",QJsonArray{}}};
    return dock->observation();
}
soma::VisualAuthoring soma_visual_authoring_snapshot(){
    auto *app=QCoreApplication::instance();
    if(!app||app->thread()!=QThread::currentThread()||!dock)return {};
    return dock->authoring();
}
void soma_visual_set_changed(std::function<void()> callback){
    if(dock)dock->changed=std::move(callback);
}
