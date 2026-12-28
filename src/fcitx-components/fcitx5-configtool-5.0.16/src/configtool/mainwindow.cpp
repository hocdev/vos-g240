/*
 * SPDX-FileCopyrightText: 2020~2020 CSSlayer <wengxt@gmail.com>
 *
 * SPDX-License-Identifier: GPL-2.0-or-later
 *
 */
#include "mainwindow.h"
#include "logging.h"
#include "verticalscrollarea.h"
#include <QAbstractItemView>
#include <QComboBox>
#include <QEvent>
#include <QGroupBox>
#include <QKeyEvent>
#include <QMessageBox>
#include <QPushButton>
#include <QScreen>
#include <QSessionManager>
#include <QTimer>
#include <QVBoxLayout>
#include <fcitx-utils/i18n.h>

namespace fcitx {
namespace kcm {

namespace {

// VOS: make every QComboBox popup container translucent on X11 before it
// creates its native window so rounded popup lists never show black
// top/bottom bars or black corners.
class VosComboPopupFilter : public QObject {
public:
    using QObject::QObject;

    bool eventFilter(QObject *watched, QEvent *event) override {
        if (event->type() == QEvent::Polish) {
            if (auto *w = qobject_cast<QWidget *>(watched)) {
                if (w->inherits("QComboBoxPrivateContainer") &&
                    !w->property("vosPopupStyled").toBool()) {
                    w->setProperty("vosPopupStyled", true);
                    w->setWindowFlags(w->windowFlags() |
                                      Qt::FramelessWindowHint |
                                      Qt::NoDropShadowWindowHint);
                    w->setAttribute(Qt::WA_TranslucentBackground, true);
                    w->setAutoFillBackground(false);
                    w->setStyleSheet(QStringLiteral(
                        "QFrame { background: transparent; border: none; }"));
                    if (auto *l = w->layout()) {
                        l->setContentsMargins(0, 0, 0, 0);
                        l->setSpacing(0);
                    }
                    if (auto *view = w->findChild<QAbstractItemView *>()) {
                        if (auto *vp = view->viewport()) {
                            vp->setAutoFillBackground(false);
                            vp->setStyleSheet(
                                QStringLiteral("background: transparent;"));
                        }
                    }
                }
            }
        } else if (event->type() == QEvent::Show) {
            if (auto *w = qobject_cast<QWidget *>(watched)) {
                if (w->inherits("QComboBoxPrivateContainer")) {
                    if (auto *combo =
                            qobject_cast<QComboBox *>(w->parentWidget())) {
                        const QPoint comboTopLeft =
                            combo->mapToGlobal(QPoint(0, 0));
                        const int comboBottom =
                            comboTopLeft.y() + combo->height();
                        int targetY = comboBottom + 1;
                        if (auto *screen = combo->screen()) {
                            const QRect avail = screen->availableGeometry();
                            if (targetY + w->height() > avail.bottom() &&
                                comboTopLeft.y() - 1 - w->height() >=
                                    avail.top()) {
                                targetY = comboTopLeft.y() - w->height() - 1;
                            }
                        }
                        w->move(comboTopLeft.x(), targetY);
                    }
                }
            }
        }
        return QObject::eventFilter(watched, event);
    }
};

} // namespace

MainWindow::MainWindow(QWidget *parent)
    : QMainWindow(parent), dbus_(new DBusProvider(this)),
      errorOverlay_(new ErrorOverlay(dbus_, this)),
      impage_(new IMPage(dbus_, this)),
      addonPage_(new AddonSelector(this, dbus_)),
      vietnameseConfigPage_(
          new ConfigWidget("fcitx://config/addon/vietnamese", dbus_, this)),
      configPage_(new ConfigWidget("fcitx://config/global", dbus_, this)) {
    QGuiApplication::setFallbackSessionManagementEnabled(false);
    connect(qApp, &QGuiApplication::commitDataRequest, this,
            &MainWindow::commitData);
    connect(qApp, &QGuiApplication::saveStateRequest, this,
            [](QSessionManager &manager) {
                manager.setRestartHint(QSessionManager::RestartNever);
            });

    setupUi(this);
    // VOS: narrower window, just wide enough for the content.
    resize(622, 640);
    setMinimumWidth(560);

    qApp->setStyleSheet(QString::fromUtf8(R"(
        QMainWindow, QDialog, QScrollArea, QWidget#scrollAreaWidgetContents {
            background-color: #ffffff;
            color: #152638;
        }
        QWidget {
            color: #152638;
        }
        /* Only the named page containers inside the tab pane are
           transparent, so the pane's rounded corners show through
           instead of being covered by a square white page. Controls
           (buttons, inputs, lists) keep their own backgrounds. */
        QWidget#vosTabPage {
            background-color: transparent;
        }
        QTabWidget::pane {
            background-color: #ffffff;
            border: 1px solid #cbddeb;
            border-radius: 8px;
            /* Only the top-left corner is square, so the pane's left
               edge runs straight into the first tab above it. The
               other three corners stay rounded; the pages inside are
               transparent (below) so they do not cover the rounding
               and leave the corners looking open. */
            border-top-left-radius: 0;
            top: -1px;
        }
        QTabBar::tab {
            background-color: #f4f9fe;
            color: #435f77;
            border: 1px solid #cbddeb;
            border-bottom: none;
            border-top-left-radius: 6px;
            border-top-right-radius: 6px;
            /* Wide enough that the bold selected tab text is not
               clipped at the left edge. */
            padding: 6px 20px;
            margin-right: 3px;
        }
        QTabBar::tab:selected {
            background-color: #ffffff;
            color: #152638;
            /* No bold here: Qt sizes the tab for the regular font,
               so bold text gets clipped at both edges. */
        }
        QTabBar::tab:hover:!selected {
            background-color: #deeffc;
            color: #152638;
        }
        QGroupBox {
            background-color: #ffffff;
            border: 1px solid #cbddeb;
            border-radius: 8px;
            margin-top: 6px;
            /* Room for the title inside the box, so it no longer
               floats above the border on the grey pane. */
            padding-top: 26px;
        }
        QGroupBox::title {
            subcontrol-origin: padding;
            subcontrol-position: top left;
            left: 12px;
            top: 6px;
            padding: 0;
            color: #152638;
            font-weight: 600;
        }
        QPushButton {
            background-color: #f4f9fe;
            color: #152638;
            border: 1px solid #cbddeb;
            border-radius: 6px;
            padding: 5px 12px;
            min-height: 22px;
        }
        QPushButton:hover {
            background-color: #deeffc;
            border-color: #8ca9c1;
        }
        QPushButton:pressed {
            background-color: #cfe6fa;
            border-color: #8ca9c1;
        }
        QPushButton:disabled {
            background-color: #f7fafd;
            color: #8da2b5;
            border-color: #dce8f2;
        }
        QComboBox {
            combobox-popup: 0;
        }
        QComboBox, QLineEdit, QSpinBox {
            background-color: #ffffff;
            color: #152638;
            border: 1px solid #cbddeb;
            border-radius: 6px;
            padding: 4px 8px;
            min-height: 22px;
        }
        QComboBox:hover, QLineEdit:focus, QSpinBox:focus {
            border-color: #8ca9c1;
        }
        QComboBox::drop-down {
            border: none;
            width: 22px;
        }
        QComboBox::down-arrow {
            image: url(/usr/share/icons/hicolor/scalable/apps/vos-arrow-down.svg);
            width: 12px;
            height: 12px;
        }
        QSpinBox {
            padding-right: 26px;
        }
        QSpinBox::up-button, QSpinBox::down-button {
            subcontrol-origin: border;
            width: 20px;
            border-left: 1px solid #cbddeb;
            background-color: #f4f9fe;
        }
        QSpinBox::up-button {
            subcontrol-position: top right;
            border-top-right-radius: 6px;
        }
        QSpinBox::down-button {
            subcontrol-position: bottom right;
            border-bottom-right-radius: 6px;
        }
        QSpinBox::up-button:hover, QSpinBox::down-button:hover {
            background-color: #deeffc;
        }
        QSpinBox::up-arrow {
            image: url(/usr/share/icons/hicolor/scalable/apps/vos-arrow-up.svg);
            width: 10px;
            height: 10px;
        }
        QSpinBox::down-arrow {
            image: url(/usr/share/icons/hicolor/scalable/apps/vos-arrow-down.svg);
            width: 10px;
            height: 10px;
        }
        QComboBox QAbstractItemView {
            background-color: #ffffff;
            color: #152638;
            border: 1px solid #cbddeb;
            border-radius: 8px;
            padding: 4px;
            selection-background-color: #deeffc;
            selection-color: #152638;
            outline: 0;
        }
        QComboBox QAbstractItemView::item {
            padding: 5px 8px;
            margin: 1px 2px;
            border: none;
            border-radius: 5px;
            min-height: 22px;
        }
        QComboBox QAbstractItemView::item:hover {
            background-color: #f4f9fe;
        }
        QComboBox QAbstractItemView::item:selected {
            background-color: #deeffc;
            color: #152638;
            border: none;
            outline: none;
        }
        QComboBox QAbstractItemView::item:focus {
            border: none;
            outline: none;
        }
        QTreeView, QListView {
            background-color: #ffffff;
            color: #152638;
            border: 1px solid #cbddeb;
            border-radius: 6px;
            outline: 0;
        }
        QTreeView::item, QListView::item {
            padding: 3px 6px;
            /* Inset, rounded highlight so the first/last row's blue
               background does not cover the list's rounded corners. */
            margin: 1px 3px;
            border-radius: 5px;
        }
        QTreeView::item:hover, QListView::item:hover {
            background-color: #f4f9fe;
        }
        QTreeView::item:selected, QListView::item:selected {
            background-color: #007aff;
            color: #ffffff;
        }
        QFrame[frameShape="4"] {
            color: #cbddeb;
            background-color: #cbddeb;
            max-height: 1px;
            border: none;
        }
        QScrollArea {
            border: none;
            background-color: transparent;
        }
        QScrollBar:vertical {
            background: transparent;
            width: 8px;
            margin: 2px;
        }
        QScrollBar::handle:vertical {
            background: #cbddeb;
            border-radius: 4px;
            min-height: 24px;
        }
        QScrollBar::handle:vertical:hover {
            background: #8ca9c1;
        }
        QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical {
            height: 0px;
        }
    )"));

    qApp->installEventFilter(new VosComboPopupFilter(this));

    connect(impage_, &IMPage::changed, this, [this]() {
        qCDebug(KCM_FCITX5) << "IMPage changed";
        Q_EMIT changed(true);
    });
    connect(addonPage_, &AddonSelector::changed, this, [this]() {
        qCDebug(KCM_FCITX5) << "AddonSelector changed";
        Q_EMIT changed(true);
    });
    auto configContainer = new QWidget(this);
    /* Transparent page containers (named vosTabPage) so the tab
       pane's rounded corners show through; controls keep their
       own backgrounds. */
    configContainer->setObjectName(QStringLiteral("vosTabPage"));
    auto configLayout = new QVBoxLayout(configContainer);
    configLayout->setContentsMargins(0, 0, 0, 0);
    configLayout->setSpacing(0);

    auto vietnameseWrapper = new QWidget(configContainer);
    vietnameseWrapper->setObjectName(QStringLiteral("vosTabPage"));
    vietnameseConfigPage_->setObjectName(QStringLiteral("vosTabPage"));
    configPage_->setObjectName(QStringLiteral("vosTabPage"));
    auto vietnameseWrapperLayout = new QVBoxLayout(vietnameseWrapper);
    vietnameseWrapperLayout->setContentsMargins(9, 9, 9, 0);
    vietnameseWrapperLayout->setSpacing(0);

    auto vietnameseGroup =
        new QGroupBox(QString::fromUtf8("Bộ gõ Tiếng Việt"), vietnameseWrapper);
    auto vietnameseLayout = new QVBoxLayout(vietnameseGroup);
    vietnameseLayout->setContentsMargins(9, 9, 9, 9);
    if (auto *vnInner = vietnameseConfigPage_->layout()) {
        vnInner->setContentsMargins(0, 0, 0, 0);
    }
    vietnameseLayout->addWidget(vietnameseConfigPage_);
    vietnameseWrapperLayout->addWidget(vietnameseGroup);

    if (auto *cfgInner = configPage_->layout()) {
        cfgInner->setContentsMargins(0, 0, 0, 0);
    }
    configLayout->addWidget(vietnameseWrapper);
    configLayout->addWidget(configPage_);
    configLayout->addStretch();

    auto configPageWrapper = new VerticalScrollArea;
    configPageWrapper->setObjectName(QStringLiteral("vosTabPage"));
    if (auto *viewport = configPageWrapper->viewport()) {
        viewport->setObjectName(QStringLiteral("vosTabPage"));
    }
    configPageWrapper->setWidget(configContainer);
    impage_->setObjectName(QStringLiteral("vosTabPage"));
    addonPage_->setObjectName(QStringLiteral("vosTabPage"));
    // Keep the Addons page content off the tab pane's edges.
    if (auto *layout = addonPage_->layout()) {
        layout->setContentsMargins(9, 9, 9, 9);
    }
    pageWidget->addTab(impage_, _("Input Method"));
    pageWidget->addTab(configPageWrapper, _("Global Options"));
    pageWidget->addTab(addonPage_, _("Addons"));
    connect(vietnameseConfigPage_, &ConfigWidget::changed, this,
            [this]() { Q_EMIT changed(true); });
    connect(configPage_, &ConfigWidget::changed, this,
            [this]() { Q_EMIT changed(true); });

    connect(this, &MainWindow::changed, this, &MainWindow::handleChanged);

    connect(buttonBox, &QDialogButtonBox::clicked, this, &MainWindow::clicked);
    // Load the Addons page lazily, only when its tab is first opened,
    // so opening the settings window does not wait for it.
    connect(pageWidget, &QTabWidget::currentChanged, this, [this](int index) {
        if (index == 2 && !addonLoaded_) {
            addonLoaded_ = true;
            addonPage_->load();
        }
    });
    // Show the window first, then load the pages: the DBus calls in
    // load() can take a while and must not block the window appearing.
    QTimer::singleShot(0, this, [this]() { load(); });

    buttonBox->button(QDialogButtonBox::Apply)->setText(_("&Apply"));
    buttonBox->button(QDialogButtonBox::Ok)->setText(_("&OK"));
    buttonBox->button(QDialogButtonBox::Close)->setText(_("&Close"));
    buttonBox->button(QDialogButtonBox::Reset)->setText(_("&Reset"));
    buttonBox->button(QDialogButtonBox::RestoreDefaults)
        ->setText(_("Restore &Defaults"));
}

void MainWindow::handleChanged(bool changed) {
    changed_ = changed;
    buttonBox->button(QDialogButtonBox::Ok)->setEnabled(changed);
    buttonBox->button(QDialogButtonBox::Apply)->setEnabled(changed);
    buttonBox->button(QDialogButtonBox::Reset)->setEnabled(changed);
}

void MainWindow::load() {
    impage_->load();
    if (addonLoaded_) {
        addonPage_->load();
    }
    vietnameseConfigPage_->load();
    configPage_->load();
    Q_EMIT changed(false);
}

void MainWindow::save() {
    impage_->save();
    if (addonLoaded_) {
        addonPage_->save();
    }
    vietnameseConfigPage_->save();
    configPage_->save();
    Q_EMIT changed(false);
}

void MainWindow::defaults() {
    vietnameseConfigPage_->buttonClicked(QDialogButtonBox::RestoreDefaults);
    configPage_->buttonClicked(QDialogButtonBox::RestoreDefaults);
    Q_EMIT changed(true);
}

void MainWindow::keyPressEvent(QKeyEvent *event) {
    QMainWindow::keyPressEvent(event);
    if (!event->isAccepted() && event->matches(QKeySequence::Cancel)) {
        qApp->quit();
    }
}

void MainWindow::clicked(QAbstractButton *button) {
    QDialogButtonBox::StandardButton standardButton =
        buttonBox->standardButton(button);
    if (standardButton == QDialogButtonBox::Apply) {
        save();
    } else if (standardButton == QDialogButtonBox::Ok) {
        save();
        qApp->quit();
    } else if (standardButton == QDialogButtonBox::Close) {
        qApp->quit();
    } else if (standardButton == QDialogButtonBox::Reset) {
        load();
    } else if (standardButton == QDialogButtonBox::RestoreDefaults) {
        defaults();
    }
}

void MainWindow::commitData(QSessionManager &manager) {
    manager.setRestartHint(QSessionManager::RestartNever);
    if (!manager.allowsInteraction() || !changed_) {
        return;
    }
    int ret = QMessageBox::warning(
        this, _("Apply configuration changes"),
        _("Do you want to save the changes or discard them?"),
        QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel);

    switch (ret) {
    case QMessageBox::Save:
        save();
        manager.release();
        break;
    case QMessageBox::Discard:
        break;
    case QMessageBox::Cancel:
    default:
        manager.cancel();
    }
}

} // namespace kcm
} // namespace fcitx
