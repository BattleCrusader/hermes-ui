// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_NOTIFICATION_SERVICE_H_
#define HERMES_UI_NOTIFICATION_SERVICE_H_

#include <QString>
#include <functional>

#include "src/notification_nav.h"

class QSystemTrayIcon;

namespace hermes::ui {

// Thin platform bridge for native OS notifications. The macOS build uses
// NSUserNotification from the app bundle; the bundle identity is what lets
// macOS register Hermes and deliver alerts. Other platforms use a tray balloon.
// The shell owns the policy; this class only delivers, reports why it could
// not, and reports which banner the user clicked.
class NotificationService {
 public:
  NotificationService();
  ~NotificationService();

  NotificationService(const NotificationService&) = delete;
  NotificationService& operator=(const NotificationService&) = delete;

  // Called on the GUI thread with the target the banner was delivered for.
  std::function<void(const NotificationTarget&)> on_activate;

  bool Show(const QString& title, const QString& body, bool silent,
            QString* error);

  // Delivers a banner that remembers its origin, so clicking it can reopen the
  // chat it is about. `target` may be empty for a notification that has no
  // session (the click then only raises the window).
  bool ShowFor(const NotificationTarget& target, const QString& title,
               const QString& body, bool silent, QString* error);

 private:
  bool Deliver(const NotificationTarget& target, const QString& title,
               const QString& body, bool silent, QString* error);
  void DispatchActivation(const NotificationTarget& target);

  QSystemTrayIcon* tray_ = nullptr;
  // Tray balloons have no per-message identity in Qt, so the last delivered
  // target is the best a `messageClicked` can recover.
  NotificationTarget tray_target_;
};

}  // namespace hermes::ui

#endif  // HERMES_UI_NOTIFICATION_SERVICE_H_
