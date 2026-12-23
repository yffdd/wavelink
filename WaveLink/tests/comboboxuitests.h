#pragma once

#include <QPainter>
#include <QStyleOptionComboBox>

static int comboBoxUiTests() {
    QDialog dialog;
    dialog.setWindowTitle(QStringLiteral("下拉框样式"));
    dialog.resize(780, 650);
    auto layout = new QFormLayout(&dialog);
    auto normal = new QComboBox;
    auto editable = new QComboBox;
    editable->setEditable(true);
    editable->setInsertPolicy(QComboBox::NoInsert);
    for (int row = 0; row < 35; ++row) {
        const auto name = QStringLiteral("数据通道 %1 · 通道名称").arg(row + 1);
        normal->addItem(name, row);
        editable->addItem(QString::number((row + 1) * 9600), row);
    }
    normal->setCurrentIndex(17);
    editable->setEditText("250000");
    auto shortList = new QComboBox;
    shortList->addItems({QStringLiteral("自动"), QStringLiteral("手动")});
    auto disabled = new QComboBox;
    disabled->addItem(QStringLiteral("暂不可用"));
    disabled->setEnabled(false);
    layout->addRow(QStringLiteral("通道选择"), normal);
    layout->addRow(QStringLiteral("可手动输入"), editable);
    layout->addRow(QStringLiteral("短列表"), shortList);
    layout->addRow(QStringLiteral("禁用状态"), disabled);

    for (auto theme : {ThemeManager::DarkTheme, ThemeManager::LightTheme, ThemeManager::DarkTheme}) {
        ThemeManager::applyTheme(qApp, theme);
        dialog.show();
        QCoreApplication::processEvents();
        // Cover dialogs and editors constructed after the global theme is set.
        auto dynamic = new QComboBox(&dialog);
        for (int row = 0; row < 12; ++row) dynamic->addItem(QStringLiteral("动态选项"));
        dynamic->ensurePolished();
        VERIFY(dynamic->maxVisibleItems() == 10);
        delete dynamic;
        VERIFY(normal->currentIndex() == 17 && editable->currentText() == "250000");
        for (auto combo : {normal, editable, shortList, disabled}) {
            VERIFY(combo->maxVisibleItems() == 10);
            QStyleOptionComboBox option;
            option.initFrom(combo);
            option.editable = combo->isEditable();
            const auto arrow = combo->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxArrow, combo);
            const auto text = combo->style()->subControlRect(QStyle::CC_ComboBox, &option, QStyle::SC_ComboBoxEditField, combo);
            VERIFY(arrow.width() >= 20 && !arrow.intersects(text));
        }
        for (auto combo : {normal, editable, shortList}) {
            combo->showPopup();
            QCoreApplication::processEvents();
            auto view = combo->view();
            const int expected = qMin(10, combo->count());
            int visible = 0;
            for (int row = 0; row < combo->count(); ++row) {
                const auto rectangle = view->visualRect(combo->model()->index(row, 0));
                if (rectangle.intersects(view->viewport()->rect())) ++visible;
            }
            VERIFY(visible == expected);
            VERIFY(view->verticalScrollBar()->maximum() > 0 || combo->count() <= 10);
            if (combo == normal) {
                const auto selected = combo->model()->index(combo->currentIndex(), 0);
                VERIFY(view->selectionModel()->isSelected(selected) && view->visualRect(selected).intersects(view->viewport()->rect()));
                const auto highlighted = view->palette().color(QPalette::Highlight);
                const auto foreground = view->palette().color(QPalette::HighlightedText);
                VERIFY(qAbs(highlighted.lightness() - foreground.lightness()) > 70);
            }
            if (!artifactDirectory.isEmpty()) {
                const auto popup = view->window();
                QPixmap capture(dialog.size() * dialog.devicePixelRatioF());
                capture.setDevicePixelRatio(dialog.devicePixelRatioF());
                capture.fill(theme == ThemeManager::DarkTheme ? QColor("#1e1e1e") : QColor("#f0f0f0"));
                QPainter painter(&capture);
                painter.drawPixmap(0, 0, dialog.grab());
                painter.drawPixmap(popup->mapToGlobal(QPoint()) - dialog.mapToGlobal(QPoint()), popup->grab());
                painter.end();
                const auto name = combo == normal ? "normal" : combo == editable ? "editable" : "short";
                capture.save(artifactDirectory + QString("/combo-%1-%2.png").arg(theme == ThemeManager::DarkTheme ? "dark" : "light", name));
            }
            if (combo->count() > 10) {
                view->scrollToBottom();
                const auto last = combo->model()->index(combo->count() - 1, 0);
                VERIFY(view->visualRect(last).intersects(view->viewport()->rect()));
                view->setCurrentIndex(last);
                QKeyEvent enter(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
                QApplication::sendEvent(view, &enter);
                VERIFY(combo->currentIndex() == combo->count() - 1);
            }
            combo->hidePopup();
        }
        normal->setCurrentIndex(17);
        editable->setEditText("250000");
    }
    dialog.close();
    std::cout << "Combo boxes: dark/light live changes, editable values, popup selection, 10 visible rows and scrolling passed.\n";
    return 0;
}
