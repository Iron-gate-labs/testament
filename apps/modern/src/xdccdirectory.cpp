#include "xdccdirectory.h"
#include "sftpclient.h"

#include <QCryptographicHash>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFile>
#include <QFileDialog>
#include <QInputDialog>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QRegularExpression>
#include <QSettings>
#include <QSet>
#include <QVBoxLayout>

namespace {
const QRegularExpression botName("^[A-Za-z0-9_][A-Za-z0-9_.-]{0,31}$");

QString key(const QString &network) {
    return "fellowship/xdccBots/"+QString::fromLatin1(
        QCryptographicHash::hash(network.toUtf8(),QCryptographicHash::Sha256).toHex());
}

QStringList bots(const QString &network) {
    return QSettings().value(key(network)).toStringList();
}
}

void editXdccBots(QWidget *parent,const QString &network) {
    if (network.isEmpty()) return;
    bool accepted=false;
    const auto raw=QInputDialog::getMultiLineText(parent,"XDCC resource bots",
        "Bot nicknames for this IRC connection, one per line",bots(network).join('\n'),&accepted);
    if (!accepted) return;
    QStringList entries;
    for (const auto &row : raw.split('\n',Qt::SkipEmptyParts)) {
        const auto nick=row.trimmed();
        if (!botName.match(nick).hasMatch() || entries.size()>=64) {
            QMessageBox::warning(parent,"XDCC directory","Use up to 64 valid IRC bot nicknames.");
            return;
        }
        if (!entries.contains(nick,Qt::CaseInsensitive)) entries.append(nick);
    }
    QSettings().setValue(key(network),entries);
}

QString chooseXdccBot(QWidget *parent,const QString &network) {
    bool accepted=false;
    const auto entries=bots(network);
    const auto bot=entries.isEmpty()
        ? QInputDialog::getText(parent,"XDCC","Bot nickname",QLineEdit::Normal,{},&accepted)
        : QInputDialog::getItem(parent,"XDCC","Bot nickname",entries,0,true,&accepted);
    return accepted && botName.match(bot).hasMatch() ? bot : QString{};
}

XdccPack chooseXdccPack(QWidget *parent) {
    const auto selected=QFileDialog::getOpenFileName(parent,"Select a UTF-8 pack list (number, tab, filename)");
    if (selected.isEmpty()) return {};
    QFile input(selected);
    constexpr int limit=256*1024;
    if (!input.open(QIODevice::ReadOnly) || input.size()>limit) {
        QMessageBox::warning(parent,"XDCC pack list","The list must be a readable file of at most 256 KiB.");
        return {};
    }
    QDialog dialog(parent);
    dialog.setWindowTitle("Search imported XDCC pack list");
    auto *layout=new QVBoxLayout(&dialog);
    auto *search=new QLineEdit;
    search->setPlaceholderText("Search pack numbers or filenames");
    layout->addWidget(search);
    auto *list=new QListWidget;
    layout->addWidget(list,1);
    static const QRegularExpression syntax(R"(^#?([1-9][0-9]{0,5})\t(.+)$)");
    QSet<int> numbers;
    for (const auto &row : QString::fromUtf8(input.read(limit+1)).split('\n')) {
        const auto match=syntax.match(row.trimmed());
        if (!match.hasMatch()) continue;
        const auto name=match.captured(2);
        const int number=match.captured(1).toInt();
        if (name.size()>100 || !SftpClient::safeLeaf(name)) continue;
        if (numbers.contains(number)) {
            QMessageBox::warning(parent,"XDCC pack list","The list contains duplicate pack numbers.");
            return {};
        }
        numbers.insert(number);
        auto *item=new QListWidgetItem(QString("#%1  %2").arg(number).arg(name),list);
        item->setData(Qt::UserRole,number);
        item->setData(Qt::UserRole+1,name);
    }
    if (!list->count()) {
        QMessageBox::warning(parent,"XDCC pack list","No valid pack numbers and filenames were found.");
        return {};
    }
    auto *buttons=new QDialogButtonBox(QDialogButtonBox::Ok|QDialogButtonBox::Cancel);
    layout->addWidget(buttons);
    QObject::connect(buttons,&QDialogButtonBox::accepted,&dialog,&QDialog::accept);
    QObject::connect(buttons,&QDialogButtonBox::rejected,&dialog,&QDialog::reject);
    QObject::connect(search,&QLineEdit::textChanged,list,[list,buttons](const QString &term) {
        list->clearSelection();
        list->setCurrentItem(nullptr);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(false);
        for (int i=0;i<list->count();++i)
            list->item(i)->setHidden(!list->item(i)->text().contains(term,Qt::CaseInsensitive));
    });
    QObject::connect(list,&QListWidget::currentItemChanged,buttons,[buttons](QListWidgetItem *item) {
        buttons->button(QDialogButtonBox::Ok)->setEnabled(item && !item->isHidden());
    });
    list->setCurrentRow(0);
    dialog.resize(440,340);
    if (dialog.exec()!=QDialog::Accepted || !list->currentItem() || list->currentItem()->isHidden()) return {};
    return {list->currentItem()->data(Qt::UserRole).toInt(),list->currentItem()->data(Qt::UserRole+1).toString()};
}
