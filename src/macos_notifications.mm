// Copyright 2026 The Hermes Qt Spike Authors.

#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>

#include <QByteArray>
#include <QString>

#include <functional>

namespace {

// The delivered banner's origin, so a click can reopen the chat it is about.
NSString* const kProfileKey = @"profile";
NSString* const kSessionKey = @"session_id";
NSString* const kProjectKey = @"project_id";

NSString* ToNSString(const QString& value) {
  const QByteArray utf8 = value.toUtf8();
  return [[NSString alloc] initWithBytes:utf8.constData()
                                  length:static_cast<NSUInteger>(utf8.size())
                                encoding:NSUTF8StringEncoding];
}

QString FromNSString(id value) {
  if (![value isKindOfClass:[NSString class]]) {
    return {};
  }
  return QString::fromUtf8([value UTF8String]);
}

using ActivationHandler =
    std::function<void(const QString&, const QString&, const QString&)>;

ActivationHandler& Handler() {
  static ActivationHandler handler;
  return handler;
}

}  // namespace

@interface HermesNotificationDelegate : NSObject <NSUserNotificationCenterDelegate>
@end

@implementation HermesNotificationDelegate

- (BOOL)userNotificationCenter:(NSUserNotificationCenter*)center
     shouldPresentNotification:(NSUserNotification*)notification {
  // Hermes suppresses its own focused-window alerts in ShouldDeliver; anything
  // that reaches the OS bridge should actually appear, including foreground
  // approvals for another session.
  return YES;
}

- (void)userNotificationCenter:(NSUserNotificationCenter*)center
       didActivateNotification:(NSUserNotification*)notification {
  [NSApp activateIgnoringOtherApps:YES];
  // "Closed" and "dismissed" arrive here too; only a real click on the banner
  // (or its reply field) means "take me there".
  const NSUserNotificationActivationType activation =
      notification.activationType;
  if (activation != NSUserNotificationActivationTypeContentsClicked &&
      activation != NSUserNotificationActivationTypeActionButtonClicked &&
      activation != NSUserNotificationActivationTypeReplied) {
    return;
  }
  const ActivationHandler& handler = Handler();
  if (!handler) {
    return;
  }
  NSDictionary* info = notification.userInfo;
  handler(FromNSString(info[kProfileKey]), FromNSString(info[kSessionKey]),
          FromNSString(info[kProjectKey]));
}

@end

void MacSetNotificationActivationHandler(ActivationHandler handler) {
  Handler() = std::move(handler);
}

bool MacShowNotification(const QString& title, const QString& body,
                         const QString& profile, const QString& session_id,
                         const QString& project_id, bool silent,
                         QString* error) {
  @autoreleasepool {
    @try {
      NSUserNotificationCenter* center =
          [NSUserNotificationCenter defaultUserNotificationCenter];
      if (center == nil) {
        if (error != nullptr) {
          *error = QStringLiteral(
              "macOS notifications need the Hermes app bundle. Run "
              "./build/hermes_ui instead of copying the raw executable.");
        }
        return false;
      }

      static HermesNotificationDelegate* delegate =
          [[HermesNotificationDelegate alloc] init];
      [center setDelegate:delegate];

      NSUserNotification* notification = [[NSUserNotification alloc] init];
      notification.title = ToNSString(title);
      notification.informativeText = ToNSString(body);
      if (!silent) {
        notification.soundName = NSUserNotificationDefaultSoundName;
      }
      notification.userInfo = @{
        kProfileKey : ToNSString(profile),
        kSessionKey : ToNSString(session_id),
        kProjectKey : ToNSString(project_id),
      };
      [center deliverNotification:notification];
      return true;
    } @catch (NSException* exception) {
      if (error != nullptr) {
        *error = QString::fromUtf8([exception.reason UTF8String]);
      }
      return false;
    }
  }
}
