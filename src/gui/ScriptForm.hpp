#pragma once
#include <QCloseEvent>
#include <QColor>
#include "core/Types.hpp"
#include "gui/Icons.hpp"
#include <QDialog>
#include <QInputDialog>
#include <QMessageBox>
#include <QTimer>
#include <functional>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QScrollBar>
#include <QScopedValueRollback>
#include <QDialogButtonBox>
#include <QGuiApplication>
#include <QImageReader>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QScreen>
#include <QScrollArea>
#include <QVBoxLayout>
#include <QVariantMap>
#include <optional>

namespace openamk {
class ScriptDialog final: public QDialog {
public:
    using QDialog::QDialog;
    std::function<bool(QString,QString,QString)> send;
    void closeEvent(QCloseEvent* event) override{
        if(send && send("WM_CLOSE",{},{}))event->ignore();
        else QDialog::closeEvent(event);
    }
    bool eventFilter(QObject* o,QEvent* event) override{
        if(!send || !isVisible())return false;
        const auto id=o->objectName();
        const auto kind=event->type();
        if(kind==QEvent::KeyPress || kind==QEvent::KeyRelease){
            auto* key=static_cast<QKeyEvent*>(event);
            send(kind==QEvent::KeyPress?"WM_KEYDOWN":"WM_KEYUP",id,QString::number(key->nativeVirtualKey()));
            if(kind==QEvent::KeyPress && !key->text().isEmpty())send("WM_CHAR",id,key->text());
        }else if(kind==QEvent::MouseButtonPress || kind==QEvent::MouseButtonRelease || kind==QEvent::MouseButtonDblClick){
            auto* mouse=static_cast<QMouseEvent*>(event);
            auto btn=mouse->button();
            if(btn!=Qt::LeftButton && btn!=Qt::MiddleButton && btn!=Qt::RightButton)return false;
            auto prefix=btn==Qt::LeftButton?"WM_LBUTTON":btn==Qt::RightButton?"WM_RBUTTON":"WM_MBUTTON";
            auto suffix=kind==QEvent::MouseButtonDblClick?"DBLCLK":kind==QEvent::MouseButtonRelease?"UP":"DOWN";
            send(QString(prefix)+suffix,id,QString("%1,%2").arg(mouse->pos().x()).arg(mouse->pos().y()));
        }else if(kind==QEvent::Wheel)
            send("WM_MOUSEWHEEL",id,QString::number(static_cast<QWheelEvent*>(event)->angleDelta().y()));
        return false;
    }
};
inline std::optional<QVariantMap> showScriptForm(QWidget* parent,const QVariantMap& spec,const FormDispatch& dispatch={},const std::function<bool()>& shouldAbort={}) {
    auto attachAbort = [&](QDialog& dlg, bool& aborted) -> QTimer* {
        if (!shouldAbort) return nullptr;
        auto* t = new QTimer(&dlg);
        t->setInterval(50);
        QObject::connect(t, &QTimer::timeout, &dlg, [&dlg, &aborted, &shouldAbort] {
            if (shouldAbort()) {
                aborted = true;
                dlg.reject();
            }
        });
        t->start();
        return t;
    };
    if(spec.value("messageBox").toBool()){
        using B=QMessageBox;
        const int flags=spec.value("style").toInt();
        const B::StandardButtons sets[]={B::Ok,B::Ok|B::Cancel,B::Abort|B::Retry|B::Ignore,
            B::Yes|B::No|B::Cancel,B::Yes|B::No,B::Retry|B::Cancel,B::Cancel};
        const B::Icon icons[]={B::NoIcon,B::Critical,B::Question,B::Warning,B::Information};
        const int kind=flags&15,icon=(flags>>4)&15;
        if(kind>6 || icon>4)return std::nullopt;
        auto title=spec.value("title").toString();
        B box(icons[icon],title.isEmpty()?QString("OpenAMK"):title,{},sets[kind],parent);
        box.setTextFormat(Qt::PlainText);
        box.setText(spec.value("text").toString());
        if(flags&0x40000)box.setWindowFlag(Qt::WindowStaysOnTopHint);
        if(flags&0x80000)box.setLayoutDirection(Qt::RightToLeft);
        QMap<QAbstractButton*,int> ids;
        for(auto pair:QList<QPair<B::StandardButton,int>>{{B::Ok,1},{B::Cancel,2},{B::Abort,3},{B::Retry,4},{B::Ignore,5},{B::Yes,6},{B::No,7}})
            if(auto* button=box.button(pair.first))ids[button]=pair.second;
        if(kind==6){
            ids[box.addButton(QCoreApplication::translate("QMessageBox","Retry"),B::ActionRole)]=10;
            ids[box.addButton(QCoreApplication::translate("QMessageBox","Continue"),B::AcceptRole)]=11;
        }
        const int timeout=spec.value("timeoutMs").toInt();
        bool expired=false, aborted=false;
        if(timeout>0)QTimer::singleShot(timeout,&box,[&]{expired=true;box.done(0);});
        attachAbort(box, aborted);
        box.exec();
        if(aborted)return std::nullopt;
        return QVariantMap{{"button",expired?0:ids.value(box.clickedButton(),2)}};
    }
    const QString dialogKind=spec.value("dialogKind").toString();
    if(!dialogKind.isEmpty()){
        const QString title=spec.value("title").toString().isEmpty()?QStringLiteral("OpenAMK"):spec.value("title").toString();
        const QString prompt=spec.value("prompt").toString();
        bool aborted=false;
        if(dialogKind=="confirm"){
            QMessageBox box(QMessageBox::Question,title,{},QMessageBox::Yes|QMessageBox::No,parent);
            box.setTextFormat(Qt::PlainText);
            box.setText(prompt);
            box.setDefaultButton(QMessageBox::Yes);
            attachAbort(box, aborted);
            const int ans=box.exec();
            if(aborted)return std::nullopt;
            return QVariantMap{{"accepted",true},{"value",ans==QMessageBox::Yes?QStringLiteral("1"):QStringLiteral("0")}};
        }
        if(dialogKind=="input"){
            QInputDialog dlg(parent);
            dlg.setWindowTitle(title);
            dlg.setLabelText(prompt);
            dlg.setTextEchoMode(QLineEdit::Normal);
            dlg.setTextValue(spec.value("value").toString());
            attachAbort(dlg, aborted);
            const bool ok=(dlg.exec()==QDialog::Accepted);
            if(aborted)return std::nullopt;
            return QVariantMap{{"accepted",ok},{"value",ok?dlg.textValue():QString()}};
        }
        if(dialogKind=="multiline"){
            QInputDialog dlg(parent);
            dlg.setWindowTitle(title);
            dlg.setLabelText(prompt);
            dlg.setOption(QInputDialog::UsePlainTextEditForTextInput);
            dlg.setTextValue(spec.value("value").toString());
            attachAbort(dlg, aborted);
            const bool ok=(dlg.exec()==QDialog::Accepted);
            if(aborted)return std::nullopt;
            return QVariantMap{{"accepted",ok},{"value",ok?dlg.textValue():QString()}};
        }
        if(dialogKind=="number"){
            QInputDialog dlg(parent);
            dlg.setWindowTitle(title);
            dlg.setLabelText(prompt);
            dlg.setInputMode(QInputDialog::DoubleInput);
            dlg.setDoubleRange(-1e12,1e12);
            dlg.setDoubleDecimals(4);
            dlg.setDoubleValue(spec.value("value").toString().toDouble());
            attachAbort(dlg, aborted);
            const bool ok=(dlg.exec()==QDialog::Accepted);
            if(aborted)return std::nullopt;
            return QVariantMap{{"accepted",ok},{"value",QString::number(dlg.doubleValue(),'g',15)}};
        }
        if(dialogKind=="select"){
            const QStringList items=spec.value("items").toStringList();
            int idx=items.indexOf(spec.value("value").toString());
            if(idx<0) idx=0;
            QInputDialog dlg(parent);
            dlg.setWindowTitle(title);
            dlg.setLabelText(prompt);
            dlg.setComboBoxItems(items);
            dlg.setComboBoxEditable(false);
            if(!items.isEmpty()) dlg.setTextValue(items.at(idx));
            attachAbort(dlg, aborted);
            const bool ok=(dlg.exec()==QDialog::Accepted);
            if(aborted)return std::nullopt;
            return QVariantMap{{"accepted",ok},{"value",ok?dlg.textValue():QString()}};
        }
    }
    ScriptDialog dialog(parent);
    dialog.setWindowTitle("OpenAMK — "+spec.value("title").toString());
    auto* layout=new QVBoxLayout(&dialog);
    auto* area=new QScrollArea;
    auto* surface=new QWidget;
    area->setWidget(surface);
    area->setFrameShape(QFrame::NoFrame);
    layout->addWidget(area);
    QSize size(spec.value("width").toInt(),spec.value("height").toInt());
    QMap<QString,QLineEdit*> editors;
    QMap<QString,QWidget*> widgets;
    QString selection="OK";
    bool hasButton=false;
    auto readFields=[&]{
        QVariantMap fields;
        for(auto i=editors.cbegin();i!=editors.cend();++i)fields[i.key()]=i.value()->text();
        return fields;
    };
    auto update=[&](const QVariantMap& form){
        for(const auto& item:form.value("controls").toList()){
            auto c=item.toMap();
            auto* widget=widgets.value(c.value("id").toString());
            if(!widget)continue;
            widget->setGeometry(c["x"].toInt(),c["y"].toInt(),c["width"].toInt(),c["height"].toInt());
            auto text=c["value"].toString();
            if(auto* edit=qobject_cast<QLineEdit*>(widget)){
                if(edit->text()!=text)edit->setText(text);
            }else if(auto* button=qobject_cast<QPushButton*>(widget))button->setText(text);
            else if(c["type"]=="CreateStatic")static_cast<QLabel*>(widget)->setText(text);
            widget->setEnabled(c.value("enabled",true).toBool());
            widget->setVisible(c.value("visible",true).toBool());
            if(c.contains("foreground") || c.contains("background")){
                const auto pal = themePalette();
                QColor fg(c.value("foreground").toString());
                QColor bg(c.value("background").toString());
                if(!bg.isValid()) bg = qobject_cast<QPushButton*>(widget) ? pal.surfaceAlt : pal.surface;
                if(!fg.isValid()){
                    const double lum = 0.2126 * bg.redF() + 0.7152 * bg.greenF() + 0.0722 * bg.blueF();
                    fg = lum > 0.5 ? QColor("#17283d") : QColor("#ffffff");
                }
                widget->setStyleSheet(QString("QWidget{color:%1;background:%2;}QWidget:disabled{color:%3;background:%4;}")
                    .arg(fg.name(), bg.name(), pal.textMuted.name(), pal.disabledBg.name()));
            }
            size=size.expandedTo(QSize(widget->x()+widget->width(),widget->y()+widget->height()));
        }
        surface->setFixedSize(size);
        if(auto* target=widgets.value(form.value("focus").toString()))target->setFocus();
    };
    bool sending=false,failed=false,finished=false;
    dialog.send=[&](QString event,QString id,QString data){
        if(!dispatch || sending || (finished && event!="WM_DESTROY") || failed)return false;
        QScopedValueRollback guard(sending,true);
        const auto state=dispatch(event,id,readFields(),data);
        if(state.isEmpty())return false;
        if(state.value("abort").toBool()){failed=true;dialog.done(QDialog::Rejected);}
        else if(state.value("close").toBool()){finished=true;dialog.accept();}
        else update(state);
        return !state.value("useDefault").toBool();
    };
    surface->installEventFilter(&dialog);
    auto bindScroll=[&](QScrollBar* bar,const QString& event){
        QObject::connect(bar,&QScrollBar::valueChanged,&dialog,[&,event](int v){
            if(dialog.isVisible() && dialog.send)dialog.send(event,{},QString::number(v));
        });
    };
    bindScroll(area->horizontalScrollBar(),"WM_HSCROLL");
    bindScroll(area->verticalScrollBar(),"WM_VSCROLL");
    for(const auto& item:spec.value("controls").toList()){
        const auto c=item.toMap();
        const auto type=c.value("type").toString(),value=c.value("value").toString(),id=c.value("id").toString();
        QRect r(c.value("x").toInt(),c.value("y").toInt(),c.value("width").toInt(),c.value("height").toInt());
        QWidget* widget=nullptr;
        if(type=="CreateButton"){
            auto* b=new QPushButton(value,surface);
            QObject::connect(b,&QPushButton::clicked,&dialog,[&,id]{
                selection=id;
                if(!dialog.send("WM_COMMAND",id,id))dialog.accept();
            });
            widget=b;hasButton=true;
        }else if(type=="CreateEdit"){
            auto* edit=new QLineEdit(value,surface);
            editors[c.value("var").toString()]=edit;
            widget=edit;
        }else{
            auto* label=new QLabel(surface);
            label->setTextFormat(Qt::PlainText);
            if(type=="CreatePictureBox"){
                QImageReader reader(c.value("path").toString());
                reader.setAutoTransform(true);
                if(!reader.size().isValid())return std::nullopt;
                reader.setScaledSize(reader.size().scaled(r.size().boundedTo(QSize(2048,2048)),Qt::KeepAspectRatio));
                const auto image=reader.read();
                if(image.isNull())return std::nullopt;
                label->setPixmap(QPixmap::fromImage(image));
                label->setAlignment(Qt::AlignCenter);
            }else label->setText(value);
            widget=label;
        }
        widgets[id]=widget;
        widget->installEventFilter(&dialog);
        widget->setObjectName(id);
        widget->setGeometry(r);
        size=size.expandedTo(QSize(r.right()+1,r.bottom()+1));
    }
    surface->setFixedSize(size);
    update(spec);
    if(!hasButton){
        auto* buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
        QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
        QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
        layout->addWidget(buttons);
    }
    dialog.resize((size+QSize(30,hasButton?30:70)).boundedTo(dialog.screen()->availableGeometry().size()-QSize(60,90)));
    QTimer watchdog;
    QObject::connect(&watchdog,&QTimer::timeout,&dialog,[&]{
        if(!sending && dispatch && dispatch({},{},{},{}).value("abort").toBool()){
            failed=true;
            dialog.reject();
        }
    });
    watchdog.start(120);
    const int status=dialog.exec();
    watchdog.stop();
    dialog.send("WM_DESTROY",selection,{});
    dialog.send={};
    if(status!=QDialog::Accepted || failed)return std::nullopt;
    return QVariantMap{{"button",selection},{"fields",readFields()}};
}
}
