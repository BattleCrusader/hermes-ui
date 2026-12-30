// Copyright 2026 The Hermes Qt Spike Authors.
//
// Sidebar contract: the workspace nav rows, the profile rail's add button and
// the session list are custom-painted, so their hit geometry is part of the
// public behaviour rather than a Qt child-widget accident.

#include "src/sidebar.h"

#include <QAction>
#include <QApplication>
#include <QCompleter>
#include <QCoreApplication>
#include <QImage>
#include <QLineEdit>
#include <QMenu>
#include <QScrollBar>
#include <QTimer>
#include <QtTest>
#include <vector>

#include "src/projects.h"
#include "src/theme.h"

namespace {

hermes::ui::ProfileSnapshot SnapshotWithSessions() {
  hermes::ui::ProfileSnapshot snapshot;
  snapshot.name = QStringLiteral("default");
  snapshot.label = QStringLiteral("default");
  for (int i = 0; i < 3; ++i) {
    hermes::ui::SessionSummary session;
    session.id = QStringLiteral("s%1").arg(i);
    session.title = QStringLiteral("Session %1").arg(i);
    session.last_active_secs = 1762750000 + i;
    session.pinned = i == 2;
    snapshot.sessions.push_back(session);
  }
  snapshot.today_count = 2;
  return snapshot;
}

}  // namespace

class SidebarTest : public QObject {
  Q_OBJECT

 private slots:
  void navRowsRouteToWorkspacePages();
  void addProfileButtonInvokesCallback();
  void overflowingProjectsDoNotShadowRailControls();
  void activityPulseTracksBackgroundSession();
  void activityPulseTracksBackgroundProfile();
  void activityPulseTracksBackgroundProject();
  void activityPulseLightsEveryActiveProjectAndSession();
  void sessionRowSelectsSession();
  void projectRowsScopeSessionsAndAdd();
  void scopedProjectKeepsNewLocalChatVisible();
  void scopedProjectHidesChatFromAnotherProject();
  void emptyProjectStateStillOffersCreate();
  void projectScrollSurvivesSnapshotsAndHomeLeads();
  void sessionDensityChangesRowHeightAndContext();
  void collapsedSidebarKeepsNewChatAndNavigation();
  void projectOrderComposesWithHomeAndSessionDragMoves();
  void inboxNavRowShowsUnreadBadge();
};

void SidebarTest::projectScrollSurvivesSnapshotsAndHomeLeads() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 500);
  sidebar.show();

  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  sidebar.SetSnapshot(snapshot);

  std::vector<hermes::ui::ProjectNode> projects;
  hermes::ui::ProjectNode home;
  home.id = QStringLiteral("__no_project__");
  home.label = QStringLiteral("Home");
  home.is_no_project = true;
  home.session_ids = {QStringLiteral("s0")};
  home.session_count = 1;
  projects.push_back(home);
  for (int i = 0; i < 14; ++i) {
    hermes::ui::ProjectNode node;
    node.id = QStringLiteral("p%1").arg(i);
    node.label = QStringLiteral("Project %1").arg(i);
    node.session_count = 0;
    projects.push_back(node);
  }
  sidebar.SetProjects(projects, hermes::ui::AllProjectsId(), QString(), true);

  // Home owns sessions no project claimed and stays above the project
  // switcher, even when the tree is long enough to scroll.
  QStringList project_order;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("sidebar:project:"))) {
      project_order.append(target.name);
    }
  }
  QVERIFY(project_order.indexOf(QStringLiteral("sidebar:project:all")) == 0);
  QCOMPARE(project_order.value(1),
           QStringLiteral("sidebar:project:__no_project__"));

  auto* scrollbar =
      sidebar.findChild<QScrollBar*>(QStringLiteral("sessionScrollBar"));
  QVERIFY(scrollbar != nullptr);
  sidebar.ClickTargets();
  QCoreApplication::processEvents();
  QVERIFY(scrollbar->isVisible());
  QVERIFY(scrollbar->maximum() > 0);
  scrollbar->setValue(scrollbar->maximum() / 2);
  QVERIFY(scrollbar->value() > 0);
  const int kept = scrollbar->value();

  // Snapshot refreshes and identical project-tree refreshes must not jump.
  sidebar.SetSnapshot(snapshot);
  QCoreApplication::processEvents();
  QCOMPARE(scrollbar->value(), kept);
  sidebar.SetProjects(projects, hermes::ui::AllProjectsId(), QString(), true);
  QCoreApplication::processEvents();
  QCOMPARE(scrollbar->value(), kept);

  // Scoping to Home exposes its unassigned sessions as nested rows.
  sidebar.SetProjects(projects, home.id, QString(), true);
  QCoreApplication::processEvents();
  QCOMPARE(scrollbar->value(), 0);
  bool home_session_visible = false;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:session:s0")) {
      home_session_visible = true;
    }
  }
  QVERIFY(home_session_visible);
}

void SidebarTest::sessionDensityChangesRowHeightAndContext() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  // Tall enough that every density renders the last row in full; hit rects
  // are clipped to the visible band so a row cannot shadow the profile rail.
  sidebar.resize(theme.sidebar_width, 560);
  sidebar.show();

  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  snapshot.sessions[0].preview =
      QStringLiteral("A detailed second line with session context.");
  sidebar.SetSnapshot(snapshot);

  auto row_height = [&sidebar](const QString& id) {
    for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
      if (target.name == QStringLiteral("sidebar:session:") + id) {
        return target.rect.height();
      }
    }
    return -1.0;
  };

  QCOMPARE(sidebar.session_density(), hermes::ui::SessionListDensity::kCompact);
  QCOMPARE(qRound(row_height(QStringLiteral("s0"))), 30);

  sidebar.SetSessionDensity(hermes::ui::SessionListDensity::kComfortable);
  QCOMPARE(qRound(row_height(QStringLiteral("s0"))), 36);

  sidebar.SetSessionDensity(hermes::ui::SessionListDensity::kDetailed);
  QCOMPARE(qRound(row_height(QStringLiteral("s0"))), 52);
  // Detailed rows keep the title and preview in the same clickable row; the
  // preview is painted, not a child widget that could steal the click.
  bool child_label = false;
  for (QObject* child : sidebar.findChildren<QWidget*>()) {
    if (child->inherits("QLabel")) {
      child_label = true;
    }
  }
  QVERIFY(!child_label);
}

void SidebarTest::collapsedSidebarKeepsNewChatAndNavigation() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 500);
  sidebar.show();
  sidebar.SetSnapshot(SnapshotWithSessions());

  int new_chats = 0;
  QStringList navigated;
  int collapse_events = 0;
  sidebar.on_new_chat = [&new_chats]() { ++new_chats; };
  sidebar.on_nav = [&navigated](const QString& id) { navigated.append(id); };
  sidebar.on_collapsed_changed = [&collapse_events](bool) {
    ++collapse_events;
  };

  QRectF collapse;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:collapse")) {
      collapse = target.rect;
    }
  }
  QVERIFY(!collapse.isNull());
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    collapse.center().toPoint());
  QVERIFY(sidebar.IsCollapsed());
  QCOMPARE(collapse_events, 1);
  QTRY_COMPARE(sidebar.width(), 46);
  QVERIFY(sidebar.findChild<QLineEdit*>(QStringLiteral("sessionSearch"))
              ->isHidden());

  // The compact rail is not a dead icon strip: new chat and the workspace
  // routes stay hit-testable at the collapsed geometry.
  QRectF new_chat;
  QRectF artifacts;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:new-chat")) {
      new_chat = target.rect;
    } else if (target.name == QStringLiteral("sidebar:nav:artifacts")) {
      artifacts = target.rect;
    }
  }
  QVERIFY(!new_chat.isNull());
  QVERIFY(!artifacts.isNull());
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    new_chat.center().toPoint());
  QCOMPARE(new_chats, 1);
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    artifacts.center().toPoint());
  QCOMPARE(navigated, QStringList{QStringLiteral("artifacts")});

  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:collapse")) {
      collapse = target.rect;
    }
  }
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    collapse.center().toPoint());
  QVERIFY(!sidebar.IsCollapsed());
  QCOMPARE(collapse_events, 2);
  QTRY_VERIFY(sidebar.width() >= 180);
  auto* search = sidebar.findChild<QLineEdit*>(QStringLiteral("sessionSearch"));
  QVERIFY(search->isVisible());

  // The filter field completes current session titles and project labels as
  // the reader types; it is not a static placeholder list.
  QTest::keyClicks(search, QStringLiteral("Session"));
  QTRY_VERIFY(search->completer() != nullptr);
  QTRY_COMPARE(search->completer()->model()->rowCount(), 3);
  QCOMPARE(search->completer()->model()->index(0, 0).data().toString().left(7),
           QStringLiteral("Session"));
}

void SidebarTest::navRowsRouteToWorkspacePages() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 720);
  sidebar.show();
  sidebar.SetSnapshot(SnapshotWithSessions());

  QStringList navigated;
  sidebar.on_nav = [&navigated](const QString& id) { navigated.append(id); };

  // Nav rows are 26px tall starting at y=46 in the order the desktop lists
  // them: Inbox, Capabilities, Messaging, Artifacts, Kanban, Webhooks,
  // Scheduled tasks, Bots.
  const QStringList expected{
      QStringLiteral("inbox"),     QStringLiteral("capabilities"),
      QStringLiteral("messaging"), QStringLiteral("artifacts"),
      QStringLiteral("kanban"),    QStringLiteral("webhooks"),
      QStringLiteral("cron"),      QStringLiteral("profiles")};
  for (int i = 0; i < expected.size(); ++i) {
    QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                      QPoint(60, 46 + i * 28 + 13));
  }
  QCOMPARE(navigated, expected);
}

void SidebarTest::addProfileButtonInvokesCallback() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 720);
  sidebar.show();
  std::vector<hermes::ui::ProfileChip> chips;
  for (const char* label : {"default", "work"}) {
    hermes::ui::ProfileChip chip;
    chip.label = QLatin1String(label);
    chips.push_back(chip);
  }
  sidebar.SetProfileChips(chips, 0);

  int added = 0;
  sidebar.on_add_profile = [&added]() { ++added; };
  // The add cell sits after the chips on the rail, bottom-left.
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    QPoint(8 + 2 * 24 + 10, 720 - 30 + 10));
  QCOMPARE(added, 1);
}

void SidebarTest::overflowingProjectsDoNotShadowRailControls() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 500);
  sidebar.show();
  sidebar.SetSnapshot(SnapshotWithSessions());
  std::vector<hermes::ui::ProfileChip> chips(5);
  for (int i = 0; i < 5; ++i) {
    chips[static_cast<std::size_t>(i)].label = QStringLiteral("P%1").arg(i);
  }
  sidebar.SetProfileChips(chips, 0);

  std::vector<hermes::ui::ProjectNode> projects;
  for (int i = 0; i < 40; ++i) {
    hermes::ui::ProjectNode node;
    node.id = QStringLiteral("p%1").arg(i);
    node.label = QStringLiteral("Project %1").arg(i);
    node.session_count = 0;
    projects.push_back(node);
  }
  sidebar.SetProjects(projects, hermes::ui::AllProjectsId(), QString(), true);

  // Scroll to the bottom so the final project rows sit directly above (and
  // used to hit-test over) the profile rail.
  auto* scrollbar =
      sidebar.findChild<QScrollBar*>(QStringLiteral("sessionScrollBar"));
  QVERIFY(scrollbar != nullptr);
  // The project overflow test needs the rail geometry computed before it can
  // inspect the scroll range.
  sidebar.ClickTargets();
  QCoreApplication::processEvents();
  QVERIFY(scrollbar->maximum() > 0);
  scrollbar->setValue(scrollbar->maximum());
  QCoreApplication::processEvents();

  QRectF add_profile;
  QRectF more;
  std::vector<QRectF> projects_visible;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:add-profile")) {
      add_profile = target.rect;
    } else if (target.name == QStringLiteral("sidebar:more")) {
      more = target.rect;
    } else if (target.name.startsWith(QStringLiteral("sidebar:project:"))) {
      projects_visible.push_back(target.rect);
    }
  }
  QVERIFY(!add_profile.isNull());
  QVERIFY(!more.isNull());
  for (const QRectF& project : projects_visible) {
    QVERIFY2(!project.intersects(add_profile),
             "scrolled project row shadows the add-profile control");
    QVERIFY2(!project.intersects(more),
             "scrolled project row shadows the profile overflow control");
  }

  int added = 0;
  sidebar.on_add_profile = [&added]() { ++added; };
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    add_profile.center().toPoint());
  QCOMPARE(added, 1);

  // Every rail chip remains clickable with the project list scrolled to the
  // bottom; the clipped project hit rects must not shadow the profile rail.
  int activated = -1;
  sidebar.on_profile_selected = [&activated](int index) { activated = index; };
  QRectF chip_four;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:profile:4")) {
      chip_four = target.rect;
    }
  }
  QVERIFY(!chip_four.isNull());
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    chip_four.center().toPoint());
  QCOMPARE(activated, 4);

  // The overflow control opens its profile menu even when the project list is
  // scrolled to the bottom. QMenu::exec() owns a nested loop, so close it from
  // a timer after inspecting the actions.
  bool menu_opened = false;
  bool saw_add_profile = false;
  bool saw_manage_bots = false;
  QTimer::singleShot(20, [&]() {
    auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    if (popup != nullptr) {
      menu_opened = true;
      for (const QAction* action : popup->actions()) {
        if (action->text().startsWith(QStringLiteral("Add profile"))) {
          saw_add_profile = true;
        } else if (action->text().startsWith(QStringLiteral("Manage bots"))) {
          saw_manage_bots = true;
        }
      }
      popup->close();
    }
  });
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    more.center().toPoint());
  QVERIFY(menu_opened);
  QVERIFY(saw_add_profile);
  QVERIFY(saw_manage_bots);
}

void SidebarTest::activityPulseTracksBackgroundSession() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 500);
  sidebar.show();

  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  snapshot.selected_session_id = QStringLiteral("s1");
  snapshot.sessions[0].title.clear();
  sidebar.SetSnapshot(snapshot);
  QCoreApplication::processEvents();

  QRectF row;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:session:s0")) {
      row = target.rect;
    }
  }
  QVERIFY(!row.isNull());

  const QImage before = sidebar.grab().toImage();
  sidebar.SetRunning(true, QStringLiteral("s0"));
  sidebar.repaint();
  QCoreApplication::processEvents();
  const QImage after = sidebar.grab().toImage();
  const qreal dpr = after.devicePixelRatio();
  const QRect row_px(qRound(row.left() * dpr), qRound(row.top() * dpr),
                     qRound(row.width() * dpr), qRound(row.height() * dpr));
  const QRect sample = row_px.intersected(after.rect());
  bool changed = false;
  for (int y = sample.top(); y <= sample.bottom() && !changed; ++y) {
    for (int x = sample.left(); x <= sample.right(); ++x) {
      if (before.pixelColor(x, y) != after.pixelColor(x, y)) {
        changed = true;
        break;
      }
    }
  }
  // The turn belongs to s0 while s1 is selected: the dot must follow the
  // working session, not the selection.
  QVERIFY(changed);
}

void SidebarTest::activityPulseTracksBackgroundProfile() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 500);
  sidebar.show();

  std::vector<hermes::ui::ProfileChip> chips(2);
  chips[0].label = QStringLiteral("default");
  chips[0].color = theme.accent;
  chips[1].label = QStringLiteral("work");
  chips[1].color = theme.accent;
  sidebar.SetProfileChips(chips, 0);
  QCoreApplication::processEvents();

  const QImage before = sidebar.grab().toImage();
  chips[1].running = true;
  sidebar.SetProfileChips(chips, 0);
  sidebar.repaint();
  QCoreApplication::processEvents();
  const QImage after = sidebar.grab().toImage();
  const qreal dpr = after.devicePixelRatio();
  // Second chip on the rail: 8px left padding + one 20px chip + 4px gap.
  const QPoint sample(qRound((8 + 20 + 4 + 19) * dpr),
                      qRound((sidebar.height() - 30 + 19) * dpr));
  QVERIFY(before.pixelColor(sample) != after.pixelColor(sample));
}

void SidebarTest::activityPulseTracksBackgroundProject() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 500);
  sidebar.show();

  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  snapshot.selected_session_id = QStringLiteral("s1");
  sidebar.SetSnapshot(snapshot);

  hermes::ui::ProjectNode project;
  project.id = QStringLiteral("p1");
  project.label = QStringLiteral("Project");
  project.session_count = 1;
  project.session_ids = {QStringLiteral("s0")};
  sidebar.SetProjects({project}, hermes::ui::AllProjectsId(), QString(), true);
  QCoreApplication::processEvents();

  QRectF row;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:project:p1")) {
      row = target.rect;
    }
  }
  QVERIFY(!row.isNull());

  const QImage before = sidebar.grab().toImage();
  sidebar.SetRunning(true, QStringLiteral("s0"));
  sidebar.repaint();
  QCoreApplication::processEvents();
  const QImage after = sidebar.grab().toImage();
  const qreal dpr = after.devicePixelRatio();
  const QPoint sample(qRound((row.left() + 36) * dpr),
                      qRound(row.center().y() * dpr));
  // The project bullet aggregates the busy session even when the project
  // itself is not the active scope.
  QVERIFY(before.pixelColor(sample) != after.pixelColor(sample));
}

void SidebarTest::activityPulseLightsEveryActiveProjectAndSession() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 900);
  sidebar.show();

  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  snapshot.selected_session_id = QStringLiteral("s1");
  snapshot.sessions[0].title.clear();
  snapshot.sessions[1].title.clear();
  sidebar.SetSnapshot(snapshot);

  hermes::ui::ProjectNode first;
  first.id = QStringLiteral("p1");
  first.label = QStringLiteral("First");
  first.session_count = 1;
  first.session_ids = {QStringLiteral("s0")};
  hermes::ui::ProjectNode second;
  second.id = QStringLiteral("p2");
  second.label = QStringLiteral("Second");
  second.session_count = 1;
  second.session_ids = {QStringLiteral("s1")};
  sidebar.SetProjects({first, second}, hermes::ui::AllProjectsId(), QString(),
                      true);
  QCoreApplication::processEvents();

  QHash<QString, QRectF> rows;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("sidebar:project:")) ||
        target.name.startsWith(QStringLiteral("sidebar:session:"))) {
      rows.insert(target.name, target.rect);
    }
  }
  QVERIFY(rows.contains(QStringLiteral("sidebar:project:p1")));
  QVERIFY(rows.contains(QStringLiteral("sidebar:project:p2")));
  QVERIFY(rows.contains(QStringLiteral("sidebar:session:s0")));
  QVERIFY(rows.contains(QStringLiteral("sidebar:session:s1")));

  const auto row_changed = [](const QImage& before, const QImage& after,
                              const QRectF& rect) {
    const qreal dpr = after.devicePixelRatio();
    const QRect sample =
        QRect(qRound(rect.left() * dpr), qRound(rect.top() * dpr),
              qRound(rect.width() * dpr), qRound(rect.height() * dpr))
            .intersected(after.rect());
    for (int y = sample.top(); y <= sample.bottom(); ++y) {
      for (int x = sample.left(); x <= sample.right(); ++x) {
        if (before.pixelColor(x, y) != after.pixelColor(x, y)) {
          return true;
        }
      }
    }
    return false;
  };

  // Two chats running at once, only one of them selected: both session rows
  // and both owning project rows light up, not just the selected ones.
  const QImage idle = sidebar.grab().toImage();
  sidebar.SetRunningSessions({QStringLiteral("s0"), QStringLiteral("s1")});
  sidebar.repaint();
  QCoreApplication::processEvents();
  const QImage busy = sidebar.grab().toImage();
  QVERIFY(row_changed(idle, busy,
                      rows.value(QStringLiteral("sidebar:session:s0"))));
  QVERIFY(row_changed(idle, busy,
                      rows.value(QStringLiteral("sidebar:session:s1"))));
  QVERIFY(row_changed(idle, busy,
                      rows.value(QStringLiteral("sidebar:project:p1"))));
  QVERIFY(row_changed(idle, busy,
                      rows.value(QStringLiteral("sidebar:project:p2"))));

  // Scope the sidebar to p1: p2's session row is gone, but p2 itself stays
  // lit because its chat is still running while the user looks elsewhere.
  sidebar.SetProjects({first, second}, QStringLiteral("p1"), QString(), true);
  sidebar.SetSnapshot(snapshot);
  sidebar.repaint();
  QCoreApplication::processEvents();
  const QImage scoped_idle = [&]() {
    sidebar.SetRunningSessions({});
    sidebar.repaint();
    QCoreApplication::processEvents();
    return sidebar.grab().toImage();
  }();
  sidebar.SetRunningSessions({QStringLiteral("s0"), QStringLiteral("s1")});
  sidebar.repaint();
  QCoreApplication::processEvents();
  const QImage scoped_busy = sidebar.grab().toImage();
  QRectF p2_row;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:project:p2")) {
      p2_row = target.rect;
    }
  }
  QVERIFY(!p2_row.isNull());
  QVERIFY(row_changed(scoped_idle, scoped_busy, p2_row));
}

void SidebarTest::sessionRowSelectsSession() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 720);
  sidebar.show();
  sidebar.SetSnapshot(SnapshotWithSessions());

  QString selected;
  sidebar.on_session_selected = [&selected](const QString& id) {
    selected = id;
  };

  // Pinned sessions sort above the TODAY section, so the first row is "s2".
  QRectF row;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:session:s2")) {
      row = target.rect;
    }
  }
  QVERIFY(!row.isNull());
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    row.center().toPoint());
  QCOMPARE(selected, QStringLiteral("s2"));
}

void SidebarTest::projectRowsScopeSessionsAndAdd() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 720);
  sidebar.show();
  sidebar.SetSnapshot(SnapshotWithSessions());

  hermes::ui::ProjectNode first;
  first.id = QStringLiteral("p1");
  first.label = QStringLiteral("Project One");
  first.session_ids = {QStringLiteral("s0"), QStringLiteral("s1")};
  first.session_count = 2;
  hermes::ui::ProjectNode second;
  second.id = QStringLiteral("p2");
  second.label = QStringLiteral("Project Two");
  second.session_ids = {QStringLiteral("s2")};
  second.session_count = 1;
  sidebar.SetProjects({first, second}, hermes::ui::AllProjectsId(),
                      QStringLiteral("p2"));

  QString selected;
  sidebar.on_project_selected = [&selected](const QString& id) {
    selected = id;
  };
  int adds = 0;
  sidebar.on_project_add = [&adds]() { ++adds; };

  QRectF project_row;
  QRectF add_row;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:project:p1")) {
      project_row = target.rect;
    } else if (target.name == QStringLiteral("sidebar:project-add")) {
      add_row = target.rect;
    }
  }
  QVERIFY(!project_row.isNull());
  QVERIFY(!add_row.isNull());
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    project_row.center().toPoint());
  QCOMPARE(selected, QStringLiteral("p1"));

  QStringList scoped_sessions;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("sidebar:session:"))) {
      scoped_sessions.push_back(
          target.name.mid(QStringLiteral("sidebar:session:").size()));
    }
  }
  QCOMPARE(scoped_sessions,
           (QStringList{QStringLiteral("s0"), QStringLiteral("s1")}));

  // The chevron toggles the same activation path as the row label, so the
  // project's sessions stay beneath the row instead of in the flat recency
  // list. Collapsing returns to All projects, which restores every session.
  QRectF second_toggle;
  QRectF all_row;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:project-toggle:p2")) {
      second_toggle = target.rect;
    } else if (target.name == QStringLiteral("sidebar:project:all")) {
      all_row = target.rect;
    }
  }
  QVERIFY(!second_toggle.isNull());
  QVERIFY(!all_row.isNull());
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    second_toggle.center().toPoint());
  QCOMPARE(selected, QStringLiteral("p2"));
  QStringList second_scope;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("sidebar:session:"))) {
      second_scope.push_back(
          target.name.mid(QStringLiteral("sidebar:session:").size()));
    }
  }
  QCOMPARE(second_scope, (QStringList{QStringLiteral("s2")}));

  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    all_row.center().toPoint());
  QCOMPARE(selected, QString());
  QStringList all_sessions;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("sidebar:session:"))) {
      all_sessions.push_back(
          target.name.mid(QStringLiteral("sidebar:session:").size()));
    }
  }
  all_sessions.sort();
  QCOMPARE(all_sessions,
           (QStringList{QStringLiteral("s0"), QStringLiteral("s1"),
                        QStringLiteral("s2")}));

  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    add_row.center().toPoint());
  QCOMPARE(adds, 1);
}

void SidebarTest::scopedProjectKeepsNewLocalChatVisible() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 720);
  sidebar.show();

  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  hermes::ui::SessionSummary fresh;
  fresh.id = QStringLiteral("s3");
  fresh.title = QStringLiteral("New chat");
  fresh.source = QStringLiteral("local");
  fresh.project_id = QStringLiteral("p1");
  fresh.last_active_secs = 1762750003;
  snapshot.sessions.push_back(fresh);
  snapshot.selected_session_id = fresh.id;
  sidebar.SetSnapshot(snapshot);

  hermes::ui::ProjectNode project;
  project.id = QStringLiteral("p1");
  project.label = QStringLiteral("Project One");
  project.session_ids = {QStringLiteral("s0"), QStringLiteral("s1")};
  project.session_count = 2;
  sidebar.SetProjects({project}, project.id, project.id);

  QStringList scoped_sessions;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("sidebar:session:"))) {
      scoped_sessions.push_back(
          target.name.mid(QStringLiteral("sidebar:session:").size()));
    }
  }
  QCOMPARE(scoped_sessions,
           (QStringList{QStringLiteral("s0"), QStringLiteral("s1"),
                        QStringLiteral("s3")}));
}

void SidebarTest::scopedProjectHidesChatFromAnotherProject() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 720);
  sidebar.show();

  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  hermes::ui::SessionSummary other;
  other.id = QStringLiteral("s3");
  other.title = QStringLiteral("Other project chat");
  other.source = QStringLiteral("local");
  other.project_id = QStringLiteral("p2");
  other.last_active_secs = 1762750003;
  snapshot.sessions.push_back(other);
  snapshot.selected_session_id = other.id;
  sidebar.SetSnapshot(snapshot);

  hermes::ui::ProjectNode project;
  project.id = QStringLiteral("p1");
  project.label = QStringLiteral("Project One");
  project.session_ids = {QStringLiteral("s0"), QStringLiteral("s1")};
  project.session_count = 2;
  sidebar.SetProjects({project}, project.id, project.id);

  const auto scoped_sessions = [&sidebar]() {
    QStringList ids;
    for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
      if (target.name.startsWith(QStringLiteral("sidebar:session:"))) {
        ids.push_back(
            target.name.mid(QStringLiteral("sidebar:session:").size()));
      }
    }
    return ids;
  };
  QCOMPARE(scoped_sessions(),
           (QStringList{QStringLiteral("s0"), QStringLiteral("s1")}));

  // Empty projects must not inherit the selected local chat either; the main
  // window starts a blank session tagged with the project instead.
  project.session_ids.clear();
  project.session_count = 0;
  snapshot.sessions.back().project_id = QStringLiteral("p1");
  sidebar.SetSnapshot(snapshot);
  sidebar.SetProjects({project}, project.id, project.id);
  QCOMPARE(scoped_sessions(), (QStringList{QStringLiteral("s3")}));

  // The tag only covers a session the backend tree has not placed yet. Once the
  // tree assigns it elsewhere, project membership wins over the stale tag.
  hermes::ui::ProjectNode other_project;
  other_project.id = QStringLiteral("p2");
  other_project.label = QStringLiteral("Project Two");
  other_project.session_ids = {other.id};
  other_project.session_count = 1;
  sidebar.SetProjects({project, other_project}, project.id, project.id);
  QVERIFY(scoped_sessions().isEmpty());

  // Home is the backend's catch-all for unclaimed sessions. It must not
  // override the project tag before the real project picks the chat up.
  hermes::ui::ProjectNode home;
  home.id = QStringLiteral("__no_project__");
  home.label = QStringLiteral("Home");
  home.is_no_project = true;
  home.session_ids = {other.id};
  home.session_count = 1;
  sidebar.SetProjects({home, project}, project.id, project.id);
  QCOMPARE(scoped_sessions(), (QStringList{QStringLiteral("s3")}));
}

void SidebarTest::emptyProjectStateStillOffersCreate() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 720);
  sidebar.show();
  sidebar.SetSnapshot(SnapshotWithSessions());

  int adds = 0;
  sidebar.on_project_add = [&adds]() { ++adds; };

  // Without a successful project fetch the section stays hidden, so a gateway
  // without the projects capability does not grow an empty switcher.
  sidebar.SetProjects({}, hermes::ui::AllProjectsId(), QString());
  bool seen_add = false;
  bool seen_all = false;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    seen_add = seen_add || target.name == QStringLiteral("sidebar:project-add");
    seen_all = seen_all || target.name == QStringLiteral("sidebar:project:all");
  }
  QVERIFY(!seen_add);
  QVERIFY(!seen_all);

  // A successful empty list still needs the desktop's "add project"
  // affordance, not just the command palette entry.
  sidebar.SetProjects({}, hermes::ui::AllProjectsId(), QString(), true);
  QRectF add_row;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:project-add")) {
      add_row = target.rect;
    } else if (target.name == QStringLiteral("sidebar:project:all")) {
      seen_all = true;
    }
  }
  QVERIFY(seen_all);
  QVERIFY(!add_row.isNull());
  QTest::mouseClick(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    add_row.center().toPoint());
  QCOMPARE(adds, 1);
  QVERIFY(sidebar.ClickTargets().size() > 0);
}

void SidebarTest::projectOrderComposesWithHomeAndSessionDragMoves() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 720);
  sidebar.show();

  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  snapshot.sessions[0].cwd = QStringLiteral("/work/one");
  sidebar.SetSnapshot(snapshot);

  hermes::ui::ProjectNode home;
  home.id = QStringLiteral("__no_project__");
  home.label = QStringLiteral("Home");
  home.is_no_project = true;
  home.path = QStringLiteral("/home/user");
  hermes::ui::ProjectNode one;
  one.id = QStringLiteral("p1");
  one.label = QStringLiteral("One");
  one.path = QStringLiteral("/work/one");
  hermes::ui::ProjectNode two;
  two.id = QStringLiteral("p2");
  two.label = QStringLiteral("Two");
  two.path = QStringLiteral("/work/two");
  hermes::ui::ProjectNode three;
  three.id = QStringLiteral("p3");
  three.label = QStringLiteral("Three");
  three.path = QStringLiteral("/work/three");

  // A saved order layers over the backend tree order while Home stays pinned
  // first, and unknown projects keep their original order after the saved ids.
  sidebar.SetProjectOrder({QStringLiteral("p2"), QStringLiteral("p1")});
  sidebar.SetProjects({one, two, three, home}, hermes::ui::AllProjectsId(),
                      QString(), true);
  QStringList project_order;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name.startsWith(QStringLiteral("sidebar:project:"))) {
      project_order.append(
          target.name.mid(QString::fromLatin1("sidebar:project:").size()));
    }
  }
  QCOMPARE(project_order,
           (QStringList{QStringLiteral("all"), QStringLiteral("__no_project__"),
                        QStringLiteral("p2"), QStringLiteral("p1"),
                        QStringLiteral("p3")}));

  QString moved_session;
  QString moved_action;
  sidebar.on_session_action = [&](const QString& session_id,
                                  const QString& action) {
    moved_session = session_id;
    moved_action = action;
  };
  auto rect_for = [&sidebar](const QString& name) {
    for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
      if (target.name == name) {
        return target.rect;
      }
    }
    return QRectF();
  };
  const QRectF session_row = rect_for(QStringLiteral("sidebar:session:s0"));
  const QRectF p2_row = rect_for(QStringLiteral("sidebar:project:p2"));
  const QRectF home_row =
      rect_for(QStringLiteral("sidebar:project:__no_project__"));
  const QRectF p1_row = rect_for(QStringLiteral("sidebar:project:p1"));
  QVERIFY(!session_row.isNull());
  QVERIFY(!p2_row.isNull());
  QVERIFY(!home_row.isNull());
  QVERIFY(!p1_row.isNull());

  // Dragging the session row onto another project resolves the move target.
  QTest::mousePress(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    session_row.center().toPoint());
  QTest::mouseMove(&sidebar, p2_row.center().toPoint());
  QTest::mouseRelease(&sidebar, Qt::LeftButton, Qt::NoModifier,
                      p2_row.center().toPoint());
  QCOMPARE(moved_session, QStringLiteral("s0"));
  QCOMPARE(moved_action, QStringLiteral("move:p2"));

  // Home (no folder) and the session's own project are not drop targets.
  moved_session.clear();
  moved_action.clear();
  QTest::mousePress(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    session_row.center().toPoint());
  QTest::mouseMove(&sidebar, home_row.center().toPoint());
  QTest::mouseRelease(&sidebar, Qt::LeftButton, Qt::NoModifier,
                      home_row.center().toPoint());
  QVERIFY(moved_action.isEmpty());
  QTest::mousePress(&sidebar, Qt::LeftButton, Qt::NoModifier,
                    session_row.center().toPoint());
  QTest::mouseMove(&sidebar, p1_row.center().toPoint());
  QTest::mouseRelease(&sidebar, Qt::LeftButton, Qt::NoModifier,
                      p1_row.center().toPoint());
  QVERIFY(moved_action.isEmpty());

  // The session context menu exposes the same move targets as a submenu.
  bool saw_move_menu = false;
  bool saw_target = false;
  QTimer::singleShot(20, [&]() {
    auto* popup = qobject_cast<QMenu*>(QApplication::activePopupWidget());
    if (popup == nullptr) {
      return;
    }
    for (QAction* action : popup->actions()) {
      if (!action->text().startsWith(QStringLiteral("Move to project"))) {
        continue;
      }
      saw_move_menu = true;
      QMenu* submenu = action->menu();
      if (submenu == nullptr) {
        break;
      }
      for (QAction* target : submenu->actions()) {
        if (target->text() == QStringLiteral("Two")) {
          saw_target = true;
          target->trigger();
        }
      }
    }
    popup->close();
  });
  QTest::mouseClick(&sidebar, Qt::RightButton, Qt::NoModifier,
                    session_row.center().toPoint());
  QVERIFY(saw_move_menu);
  QVERIFY(saw_target);
  QCOMPARE(moved_session, QStringLiteral("s0"));
  QCOMPARE(moved_action, QStringLiteral("move:p2"));
}

void SidebarTest::inboxNavRowShowsUnreadBadge() {
  hermes::ui::Theme theme = hermes::ui::Theme::Light();
  hermes::ui::Sidebar sidebar(theme);
  sidebar.resize(theme.sidebar_width, 620);
  sidebar.show();
  hermes::ui::ProfileSnapshot snapshot = SnapshotWithSessions();
  snapshot.inbox_unread = 0;
  sidebar.SetSnapshot(snapshot);
  QCoreApplication::processEvents();

  // The badge is the accent pill on the Inbox row; with nothing unread the row
  // carries no accent pixels of its own, so counting them is a real check that
  // the count is painted rather than merely stored.
  const auto accent_pixels = [&theme](const QImage& image) {
    int count = 0;
    for (int y = 0; y < image.height(); ++y) {
      for (int x = 0; x < image.width(); ++x) {
        const QColor pixel = image.pixelColor(x, y);
        // Antialiasing blends the pill's edge, so compare with a small
        // tolerance rather than for an exact fill colour.
        if (std::abs(pixel.red() - theme.accent.red()) <= 6 &&
            std::abs(pixel.green() - theme.accent.green()) <= 6 &&
            std::abs(pixel.blue() - theme.accent.blue()) <= 6) {
          ++count;
        }
      }
    }
    return count;
  };
  const int without = accent_pixels(sidebar.grab().toImage());

  snapshot.inbox_unread = 3;
  sidebar.SetSnapshot(snapshot);
  QCoreApplication::processEvents();
  const int with_three = accent_pixels(sidebar.grab().toImage());
  QVERIFY(with_three > without);

  // The Inbox row is still a live nav target with a badge on it.
  bool inbox_target = false;
  for (const hermes::ui::ClickTarget& target : sidebar.ClickTargets()) {
    if (target.name == QStringLiteral("sidebar:nav:inbox")) {
      inbox_target = true;
    }
  }
  QVERIFY(inbox_target);
}

QTEST_MAIN(SidebarTest)

#include "sidebar_test.moc"
