// Copyright 2026 The Hermes Qt Spike Authors.

#include "src/notification_service.h"

#include <QCoreApplication>
#include <QSystemTrayIcon>
#include <QThread>
#include <functional>

#if defined(__APPLE__)
// Implemented in macos_notifications.mm. The strings are the target's profile
// name, session id and project id; empty when the banner has no origin.
using MacActivationHandler =
    std::function<void(const QString&, const QString&, const QString&)>;
void MacSetNotificationActivationHandler(MacActivationHandler handler);
bool MacShowNotification(const QString& title, const QString& body,
                         const QString& profile, const QString& session_id,
                         const QString& project_id, bool silent,
                         QString* error);
#else
#include <QApplication>
#include <QIcon>
#endif

namespace hermes::ui {

NotificationService::NotificationService() {
#if defined(__APPLE__)
  // One registration for the life of the service: every banner carries its own
  // origin in `userInfo`, so the handler stays a pure dispatcher.
  MacSetNotificationActivationHandler([this](const QString& profile,
                                             const QString& session_id,
                                             const QString& project_id) {
    NotificationTarget activated;
    activated.profile = profile;
    activated.session_id = session_id;
    activated.project_id = project_id;
    DispatchActivation(activated);
  });
#endif
}

NotificationService::~NotificationService() {
#if defined(__APPLE__)
  MacSetNotificationActivationHandler(nullptr);
#endif
  delete tray_;
}

bool NotificationService::Show(const QString& title, const QString& body,
                               bool silent, QString* error) {
  return ShowFor(NotificationTarget(), title, body, silent, error);
}

bool NotificationService::ShowFor(const NotificationTarget& target,
                                  const QString& title, const QString& body,
                                  bool silent, QString* error) {
  return Deliver(target, title, body, silent, error);
}

bool NotificationService::Deliver(const NotificationTarget& target,
                                  const QString& title, const QString& body,
                                  bool silent, QString* error) {
#if defined(__APPLE__)
  return MacShowNotification(title, body, target.profile, target.session_id,
                             target.project_id, silent, error);
#else
  if (!QSystemTrayIcon::isSystemTrayAvailable()) {
    if (error != nullptr) {
      *error = QStringLiteral(
          "This desktop has no system tray, so notifications are "
          "unavailable.");
    }
    return false;
  }
  if (tray_ == nullptr) {
    tray_ = new QSystemTrayIcon(QApplication::windowIcon());
    tray_->setToolTip(QStringLiteral("Hermes"));
    QObject::connect(tray_, &QSystemTrayIcon::messageClicked, tray_,
                     [this]() { DispatchActivation(tray_target_); });
    tray_->show();
  }
  tray_target_ = target;
  tray_->showMessage(title, body, QSystemTrayIcon::Information, 6000);
  return true;
#endif
}

void NotificationService::DispatchActivation(const NotificationTarget& target) {
  if (!on_activate) {
    return;
  }
  // The AppKit delegate runs on the main thread, which is the GUI thread in
  // practice; anything else is marshalled so the shell never navigates from a
  // foreign thread.
  QCoreApplication* app = QCoreApplication::instance();
  if (app == nullptr || QThread::currentThread() == app->thread()) {
    on_activate(target);
    return;
  }
  QMetaObject::invokeMethod(
      app,
      [this, target]() {
        if (on_activate) {
          on_activate(target);
        }
      },
      Qt::QueuedConnection);
}

}  // namespace hermes::ui
