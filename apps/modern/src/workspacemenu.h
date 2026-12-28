#pragma once

#include "applicationtheme.h"
#include <QMenu>
#include <QPaintEvent>
#include <QPainter>
#include <QStyle>

class WorkspaceMenu final : public QMenu {
public:
    explicit WorkspaceMenu(QWidget *parent) : QMenu(parent) {
        setObjectName("workspaceOverflow");
        setAccessibleName("Workspace navigation");
        setMinimumWidth(246);
        setStyleSheet("QMenu#workspaceOverflow { menu-scrollable: 1; }");
    }

    void setCurrentWorkspace(const QString &route, const QString &group) {
        currentGroup=group;
        for (auto *action:actions()) {
            if (!action->isCheckable()) continue;
            action->setChecked(action->property("workspaceRoute").toString()==route &&
                               !action->property("workspaceHasChildren").toBool());
        }
        update();
    }

protected:
    void paintEvent(QPaintEvent *event) override {
        QMenu::paintEvent(event);
        if (actions().isEmpty()) return;
        QPainter painter(this);
        const auto colors = applicationMenuTheme(selectedApplicationTheme());
        auto interior=rect().adjusted(1,1,-1,-1);
        const int scroller=style()->pixelMetric(QStyle::PM_MenuScrollerHeight,nullptr,this);
        // Keep the native scroll indicators visible when the menu exceeds the screen.
        if (actionGeometry(actions().first()).top()<interior.top()) interior.adjust(0,scroller,0,0);
        if (actionGeometry(actions().last()).bottom()>interior.bottom()) interior.adjust(0,0,0,-scroller);
        painter.setClipRegion(event->region().intersected(interior));
        for (auto *action:actions()) {
            const auto group=action->property("workspaceGroup").toString();
            if (group.isEmpty() || !action->isVisible()) continue;
            const auto row=actionGeometry(action);
            if (!row.intersects(interior)) continue;
            const bool child=action->property("workspaceChild").toBool();
            const bool current=action->isChecked() || (!child && currentGroup==group);
            const bool focused=activeAction()==action;
            painter.fillRect(row,focused ? colors.focused : current ? colors.current : colors.background);
            if (current && !focused)
                painter.fillRect(QRect(row.left()+3,row.top()+4,2,row.height()-8),colors.marker);
            painter.setPen(child ? colors.text : colors.heading);
            auto type=font();
            type.setWeight(child ? QFont::Normal : QFont::DemiBold);
            painter.setFont(type);
            if (child) {
                painter.save();
                painter.setPen(colors.branch);
                const int x=row.left()+39;
                const int center=row.center().y();
                const bool last=action->property("workspaceLastChild").toBool();
                painter.drawLine(x,row.top(),x,last ? center : row.bottom());
                painter.drawLine(x,center,x+9,center);
                painter.restore();
            } else {
                action->icon().paint(&painter,QRect(row.left()+11,row.center().y()-10,20,20));
            }
            const auto label=row.adjusted(child ? 56 : 39,0,-12,0);
            painter.drawText(label,Qt::AlignVCenter|Qt::AlignLeft,
                             QFontMetrics(type).elidedText(action->text(),Qt::ElideRight,label.width()));
        }
    }

private:
    QString currentGroup;
};
