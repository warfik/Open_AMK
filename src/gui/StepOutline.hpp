#pragma once
#include "core/Types.hpp"
#include <QTableWidget>
#include <QStyledItemDelegate>
#include <QMouseEvent>
#include <QPainter>
#include <QToolButton>
#include <QMenu>
#include <QScreen>

namespace openamk {
struct StepNode {
    QString number;
    int parent=-1, depth=0, last=-1;
};
inline QVector<StepNode> stepOutline(const QVector<Action>& actions){
    using A=ActionType;
    QVector<StepNode> rows;
    struct Level {int row;int count;};
    QList<Level> levels{{-1,0}};
    for(int i=0;i<actions.size();++i){
        const auto type=actions[i].type;
        auto top=[&]{return levels.last().row<0?A::Comment:actions[levels.last().row].type;};
        auto pop=[&]{if(levels.size()>1)rows[levels.takeLast().row].last=i-1;};
        if((isSwitchBranch(type)||type==A::EndSwitch) && isSwitchBranch(top()))pop();
        if(type==A::Else || isBlockCloseAction(type))pop();
        auto& scope=levels.last();
        StepNode node;
        node.parent=scope.row;
        node.depth=int(levels.size())-1;
        if(scope.row>=0)node.number=rows[scope.row].number+'.';
        node.number+=QString::number(++scope.count);
        rows.append(node);
        if(isBlockOpenAction(type)||type==A::Else||isSwitchBranch(type))levels.append(Level{i,0});
    }
    while(levels.size()>1)rows[levels.takeLast().row].last=int(actions.size())-1;
    return rows;
}

class StepDelegate final:public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    std::function<void(int)> toggle;
    static QRect marker(QRect rect){return {rect.right()-13,rect.center().y()-5,11,11};}
    void paint(QPainter* painter,const QStyleOptionViewItem& opt,const QModelIndex& idx)const override{
        const auto state=idx.data(Qt::UserRole);
        if(!state.isValid()){QStyledItemDelegate::paint(painter,opt,idx);return;}
        auto item=opt;
        item.rect.adjust(0,0,-16,0);
        QStyledItemDelegate::paint(painter,item,idx);
        painter->save();
        if(opt.state&QStyle::State_Selected)painter->fillRect(QRect(item.rect.right()+1,opt.rect.y(),16,opt.rect.height()),opt.palette.highlight());
        const auto r=marker(opt.rect);
        painter->setPen(QColor("#8194ab"));
        painter->setBrush(QColor("#f5faff"));
        painter->drawRect(r.adjusted(0,0,-1,-1));
        painter->setPen(QColor("#153353"));
        painter->drawLine(r.center()-QPoint(3,0),r.center()+QPoint(3,0));
        if(state.toBool())painter->drawLine(r.center()-QPoint(0,3),r.center()+QPoint(0,3));
        painter->restore();
    }
    bool editorEvent(QEvent* e,QAbstractItemModel*,const QStyleOptionViewItem& opt,const QModelIndex& idx)override{
        if(e->type()!=QEvent::MouseButtonRelease || !idx.data(Qt::UserRole).isValid())return false;
        auto* mouse=static_cast<QMouseEvent*>(e);
        if(mouse->button()!=Qt::LeftButton || !marker(opt.rect).adjusted(-2,-2,2,2).contains(mouse->position().toPoint()))return false;
        if(toggle)toggle(idx.row());
        return true;
    }
};

class RailButton final:public QToolButton {
public:
    explicit RailButton(QMenu* menu){
        connect(this,&QToolButton::clicked,menu,[this,menu]{
            const auto corner=mapToGlobal(QPoint(width()+2,0));
            const auto bounds=screen()->availableGeometry();
            const auto size=menu->sizeHint();
            const int x=corner.x()+size.width()<=bounds.right()+1?corner.x():mapToGlobal(QPoint(-size.width(),0)).x();
            const int y=qMax(bounds.top(),qMin(corner.y(),bounds.bottom()-size.height()+1));
            menu->popup({x,y});
            setDown(true);
        });
        connect(menu,&QMenu::aboutToHide,this,[this]{setDown(false);});
    }
protected:
    void paintEvent(QPaintEvent* e)override{
        QToolButton::paintEvent(e);
        QPainter p(this);
        p.setPen(Qt::NoPen);
        p.setBrush(palette().buttonText());
        p.translate(width()-7,height()/2);
        p.drawPolygon(QPolygon{{-4,-2},{4,-2},{0,3}});
    }
};
}
