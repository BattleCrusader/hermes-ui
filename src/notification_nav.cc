// Copyright 2026 The Hermes Qt Spike Authors.

#include "src/notification_nav.h"

#include <algorithm>

namespace hermes::ui {
namespace {

bool SessionIsListed(const ProfileSnapshot& profile,
                     const QString& session_id) {
  if (session_id.isEmpty()) {
    return false;
  }
  return std::any_of(profile.sessions.begin(), profile.sessions.end(),
                     [&session_id](const SessionSummary& session) {
                       return session.id == session_id;
                     });
}

// The synthetic "Home" bucket lists unclaimed chats; it is a view, not a
// project, so it never becomes the destination of a notification click.
QString ProjectFromTree(const ProjectsState* projects,
                        const QString& session_id) {
  if (projects == nullptr || session_id.isEmpty()) {
    return {};
  }
  for (const ProjectNode& node : projects->tree) {
    if (!node.is_no_project && node.session_ids.contains(session_id)) {
      return node.id;
    }
  }
  return {};
}

bool ProjectIsLive(const ProjectsState* projects, const QString& project_id) {
  if (project_id.isEmpty()) {
    return false;
  }
  // Before the tree lands every visible id is a guess from the delivery; the
  // gateway rejects an id that no longer exists and the status bar says so.
  if (projects == nullptr || !projects->loaded) {
    return true;
  }
  return std::any_of(projects->tree.begin(), projects->tree.end(),
                     [&project_id](const ProjectNode& node) {
                       return !node.is_no_project && node.id == project_id;
                     });
}

}  // namespace

QString ProjectIdForSession(const ProfileSnapshot& profile,
                            const ProjectsState* projects,
                            const QString& session_id) {
  if (session_id.isEmpty()) {
    return {};
  }
  QString project_id = ProjectFromTree(projects, session_id);
  if (!project_id.isEmpty()) {
    return project_id;
  }
  for (const SessionSummary& session : profile.sessions) {
    if (session.id == session_id && !session.project_id.isEmpty()) {
      return session.project_id;
    }
  }
  return {};
}

NotificationRoute ResolveNotificationRoute(const NotificationTarget& target,
                                           const ProfileSnapshot* profile,
                                           const ProjectsState* projects) {
  NotificationRoute route;
  if (target.IsEmpty() || profile == nullptr) {
    return route;
  }
  route.profile = profile->name;

  if (SessionIsListed(*profile, target.session_id)) {
    route.kind = NotificationRouteKind::kSession;
    route.session_id = target.session_id;
    return route;
  }

  QString project_id = target.project_id;
  if (!ProjectIsLive(projects, project_id)) {
    project_id = ProjectFromTree(projects, target.session_id);
  }
  if (ProjectIsLive(projects, project_id)) {
    route.kind = NotificationRouteKind::kProject;
    route.project_id = project_id;
    return route;
  }

  if (!route.profile.isEmpty()) {
    route.kind = NotificationRouteKind::kProfile;
  }
  return route;
}

}  // namespace hermes::ui
