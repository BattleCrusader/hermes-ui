// Copyright 2026 The Hermes Qt Spike Authors.

#ifndef HERMES_UI_NOTIFICATION_NAV_H_
#define HERMES_UI_NOTIFICATION_NAV_H_

#include <QString>

#include "src/model.h"
#include "src/projects.h"

namespace hermes::ui {

// What a delivered OS notification remembers about where it came from. The
// banner has to carry this itself: by the time the user clicks it the turn is
// long finished and the window may be showing another profile, project or
// chat. `profile` is the profile name, not the label, so it survives a rename
// of the display label.
struct NotificationTarget {
  QString profile;
  QString session_id;
  QString project_id;

  bool IsEmpty() const { return profile.isEmpty() && session_id.isEmpty(); }
};

enum class NotificationRouteKind {
  // Nothing the shell can still show (unknown profile, empty target).
  kIgnore,
  // The chat still exists: open it.
  kSession,
  // The chat is gone: show the project that contained it.
  kProject,
  // The project is gone too: at least show the profile it ran under.
  kProfile,
};

struct NotificationRoute {
  NotificationRouteKind kind = NotificationRouteKind::kIgnore;
  QString profile;
  QString session_id;
  QString project_id;
};

// Where a clicked notification should go, in order of preference: the chat,
// then the project the chat lived in, then the profile. `profile` is the
// target profile's snapshot (null when that profile is not served) and
// `projects` is the same profile's project state, or null while it is still
// loading.
//
// A project id captured at delivery is trusted until the loaded tree disproves
// it, because the interesting case is a deleted chat: nothing in the live data
// can map it back to a project any more.
NotificationRoute ResolveNotificationRoute(const NotificationTarget& target,
                                           const ProfileSnapshot* profile,
                                           const ProjectsState* projects);

// Project id to remember at delivery time, for the case where the chat is
// deleted before the user clicks. The tree's membership wins; the session
// row's own tag is the fallback (a local `session.create` names its project
// before `projects.tree` has claimed the chat).
QString ProjectIdForSession(const ProfileSnapshot& profile,
                            const ProjectsState* projects,
                            const QString& session_id);

}  // namespace hermes::ui

#endif  // HERMES_UI_NOTIFICATION_NAV_H_
