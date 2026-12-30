// Copyright 2026 The Hermes Qt Spike Authors.

#include "src/composer.h"

#include <QAbstractItemView>
#include <QAction>
#include <QCheckBox>
#include <QClipboard>
#include <QCursor>
#include <QDialog>
#include <QDir>
#include <QDragEnterEvent>
#include <QDropEvent>
#include <QFontMetricsF>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeyEvent>
#include <QLabel>
#include <QListWidget>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QResizeEvent>
#include <QSaveFile>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QUrl>
#include <QUuid>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

#include "src/model_visibility.h"
#include "src/native_prefs.h"
#include "src/paint_utils.h"
#include "src/slash_commands.h"

namespace hermes::ui {
namespace {

constexpr int kSendSize = 26;
constexpr int kEditorHeight = 40;
constexpr int kEditorMaxHeight = 288;  // 18rem, the desktop input ceiling
constexpr int kComposerHeight = 116;

QString CssColor(const QColor& color) {
  return QStringLiteral("rgba(%1,%2,%3,%4)")
      .arg(color.red())
      .arg(color.green())
      .arg(color.blue())
      .arg(color.alpha());
}

// Popups are separate tool windows, so a translucent theme surface would let
// the transcript show through the list. Composite it over the opaque window
// background and keep the resulting token fully opaque.
QColor OpaqueColor(const QColor& color, const QColor& backdrop) {
  QColor base = backdrop;
  base.setAlpha(255);
  if (color.alpha() >= 255) {
    QColor opaque = color;
    opaque.setAlpha(255);
    return opaque;
  }
  const double alpha = color.alphaF();
  return QColor::fromRgbF(
      color.redF() * alpha + base.redF() * (1.0 - alpha),
      color.greenF() * alpha + base.greenF() * (1.0 - alpha),
      color.blueF() * alpha + base.blueF() * (1.0 - alpha));
}

// The slash query is the text in the first block before the caret. Existing
// draft text after the caret is not part of the query, so a command can be
// prepended without mistaking the draft's first word for command letters.
struct SlashPrefix {
  bool valid = false;
  int cursor_position = 0;
  QString text;
};

SlashPrefix SlashPrefixAtCursor(const QTextDocument* document,
                                const QTextCursor& cursor) {
  SlashPrefix result;
  if (document == nullptr) {
    return result;
  }
  const QTextBlock first = document->firstBlock();
  if (!first.isValid() || cursor.block() != first) {
    return result;
  }
  const int position = cursor.positionInBlock();
  if (position <= 0) {
    return result;
  }
  const QString block = first.text();
  if (!block.startsWith(QLatin1Char('/'))) {
    return result;
  }
  const QString prefix = block.left(position);
  for (const QChar ch : prefix) {
    if (ch.isSpace()) {
      return result;
    }
  }
  result.valid = true;
  result.cursor_position = cursor.position();
  result.text = prefix;
  return result;
}

QString PasteSizeLabel(qsizetype bytes) {
  if (bytes < 1024) {
    return QStringLiteral("%1 B").arg(bytes);
  }
  if (bytes < 1024 * 1024) {
    return QStringLiteral("%1 KB").arg(bytes / 1024.0, 0, 'f', 1);
  }
  return QStringLiteral("%1 MB").arg(bytes / (1024.0 * 1024.0), 0, 'f', 1);
}

// Every paste route (Cmd+V, Shift+Insert, the context menu, middle click)
// ends in insertFromMimeData, so one override catches an oversized paste
// wherever it came from.
class ComposerEditor : public QTextEdit {
 public:
  explicit ComposerEditor(QWidget* parent) : QTextEdit(parent) {}

  std::function<bool(const QString&)> on_large_paste;

 protected:
  void insertFromMimeData(const QMimeData* source) override {
    if (source != nullptr && on_large_paste && source->hasText() &&
        !source->hasUrls() && !source->hasImage()) {
      const QString text = source->text();
      if (!text.trimmed().isEmpty() && on_large_paste(text)) {
        return;
      }
    }
    QTextEdit::insertFromMimeData(source);
  }
};

}  // namespace

Composer::Composer(const Theme& theme, QWidget* parent)
    : QWidget(parent), theme_(theme) {
  setObjectName(QStringLiteral("composer"));
  setFixedHeight(kComposerHeight);
  setMouseTracking(true);
  setAcceptDrops(true);
  auto* editor = new ComposerEditor(this);
  editor->on_large_paste = [this](const QString& text) {
    return AttachLargePaste(text);
  };
  editor_ = editor;
  editor_->setObjectName(QStringLiteral("composerEditor"));
  // The shell stores this editor under a profile + session key; generic
  // widget-path caching would let one chat's draft leak into another.
  editor_->setProperty("noDraftCache", true);
  editor_->setFrameShape(QFrame::NoFrame);
  editor_->setAcceptRichText(false);
  editor_->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  editor_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  editor_->setPlaceholderText(QStringLiteral("Ask Hermes..."));
  editor_->setAcceptDrops(false);
  editor_->installEventFilter(this);
  UpdateEditorStyle();

  model_button_ = new QPushButton(this);
  model_button_->setObjectName(QStringLiteral("modelPicker"));
  model_button_->setAccessibleName(QStringLiteral("Choose model"));
  model_button_->setFlat(true);
  model_button_->setCursor(Qt::PointingHandCursor);
  connect(model_button_, &QPushButton::clicked, this,
          [this]() { ShowModelMenu(); });

  reasoning_button_ = new QPushButton(this);
  reasoning_button_->setObjectName(QStringLiteral("reasoningPill"));
  reasoning_button_->setAccessibleName(QStringLiteral("Reasoning effort"));
  reasoning_button_->setFlat(true);
  reasoning_button_->setCursor(Qt::PointingHandCursor);
  connect(reasoning_button_, &QPushButton::clicked, this,
          [this]() { ShowReasoningMenu(); });

  provider_button_ = new QPushButton(this);
  provider_button_->setObjectName(QStringLiteral("providerPill"));
  provider_button_->setAccessibleName(QStringLiteral("Provider"));
  provider_button_->setFlat(true);
  provider_button_->setCursor(Qt::PointingHandCursor);
  connect(provider_button_, &QPushButton::clicked, this,
          [this]() { ShowModelMenu(); });

  model_button_->setText(model_label_);
  reasoning_button_->setText(reasoning_);
  UpdateModelChip();
  UpdateChipStyles();
  slash_commands_ = SlashCommandCatalog();

  // Completion popup: a tool window so it can float above the composer card
  // without stealing focus from the editor (typing keeps filtering it).
  slash_menu_ = new QListWidget(nullptr);
  slash_menu_->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint |
                              Qt::NoDropShadowWindowHint);
  slash_menu_->setObjectName(QStringLiteral("slashMenu"));
  slash_menu_->setAttribute(Qt::WA_ShowWithoutActivating);
  slash_menu_->setFocusPolicy(Qt::NoFocus);
  slash_menu_->setUniformItemSizes(true);
  slash_menu_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  slash_menu_->setMouseTracking(true);
  connect(slash_menu_, &QListWidget::itemClicked, this,
          [this](QListWidgetItem*) { AcceptSlashCommand(); });
  mention_menu_ = new QListWidget(nullptr);
  mention_menu_->setWindowFlags(Qt::Tool | Qt::FramelessWindowHint |
                                Qt::NoDropShadowWindowHint);
  mention_menu_->setObjectName(QStringLiteral("mentionMenu"));
  mention_menu_->setAttribute(Qt::WA_ShowWithoutActivating);
  mention_menu_->setFocusPolicy(Qt::NoFocus);
  mention_menu_->setUniformItemSizes(true);
  mention_menu_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  connect(mention_menu_, &QListWidget::itemClicked, this,
          [this](QListWidgetItem*) { AcceptMention(); });
  StyleCompletionMenu(slash_menu_);
  StyleCompletionMenu(mention_menu_);
  connect(editor_, &QTextEdit::textChanged, this, [this]() {
    UpdateSlashMenu();
    UpdateMentionMenu();
    UpdateEditorHeight();
    if (!suppress_draft_changed_) {
      emit DraftChanged(editor_->toPlainText());
    }
  });
}

Composer::~Composer() {
  delete slash_menu_;
  slash_menu_ = nullptr;
  delete mention_menu_;
  mention_menu_ = nullptr;
}

void Composer::SetModelCatalog(const std::vector<ModelProvider>& providers,
                               const QString& provider, const QString& model,
                               int catalog_serial,
                               const QString& catalog_error) {
  providers_ = providers;
  provider_ = provider;
  if (!model.isEmpty()) {
    SetModelLabel(model);
  } else {
    UpdateModelChip();
  }
  model_catalog_serial_ = catalog_serial;
  if (model_visibility_dialog_ != nullptr) {
    const bool refreshed =
        model_refresh_pending_ && catalog_serial > model_refresh_serial_;
    if (refreshed) {
      model_refresh_pending_ = false;
      if (model_visibility_refresh_ != nullptr) {
        model_visibility_refresh_->setEnabled(true);
        model_visibility_refresh_->setText(QStringLiteral("Refresh models"));
      }
    }
    // Fill the open list in place: rejecting the dialog on every catalog answer
    // made Refresh look like it did nothing at all.
    PopulateModelVisibility();
    if (refreshed && model_visibility_status_ != nullptr) {
      int models = 0;
      for (const ModelProvider& entry : providers_) {
        models += static_cast<int>(entry.models.size());
      }
      model_visibility_status_->setText(
          catalog_error.isEmpty()
              ? QStringLiteral("%1 providers \u00b7 %2 models")
                    .arg(providers_.size())
                    .arg(models)
              : QStringLiteral("Catalog refresh failed: %1")
                    .arg(catalog_error));
    }
  }
  update();
}

void Composer::SetHiddenModels(const QSet<QString>& hidden) {
  hidden_models_ = hidden;
  update();
}

namespace {

// Provider header + model boxes. The header tri-state is derived from the
// boxes, so it is re-synced after any toggle instead of being stored.
struct VisibilityGroup {
  QCheckBox* header = nullptr;
  std::vector<QCheckBox*> boxes;
};

void SyncVisibilityHeader(const VisibilityGroup& group) {
  int checked = 0;
  for (QCheckBox* box : group.boxes) {
    if (box->isChecked()) {
      ++checked;
    }
  }
  const Qt::CheckState state = checked == 0 ? Qt::Unchecked
                               : checked == static_cast<int>(group.boxes.size())
                                   ? Qt::Checked
                                   : Qt::PartiallyChecked;
  if (group.header->checkState() != state) {
    group.header->setCheckState(state);
  }
}

}  // namespace

QDialog* Composer::BuildModelVisibilityDialog() {
  auto* dialog = new QDialog(this);
  dialog->setObjectName(QStringLiteral("modelVisibilityDialog"));
  dialog->setWindowTitle(QStringLiteral("Visible models"));
  dialog->setMinimumWidth(520);
  // A QScrollArea viewport paints QPalette::Base, which defaults to the light
  // platform palette even when QDialog is dark. Set both the palette and the
  // stylesheet so a dark theme cannot produce light checkbox text on a white
  // scrolling surface.
  QPalette dialog_palette = dialog->palette();
  dialog_palette.setColor(QPalette::Window, theme_.surface);
  dialog_palette.setColor(QPalette::Base, theme_.surface);
  dialog_palette.setColor(QPalette::WindowText, theme_.foreground);
  dialog_palette.setColor(QPalette::Text, theme_.foreground);
  dialog->setPalette(dialog_palette);
  dialog->setStyleSheet(
      QStringLiteral(
          "QDialog#modelVisibilityDialog { background: %1; color: %2; }"
          "QScrollArea#modelVisibilityScroll { background: %1; border: none; }"
          "QScrollArea#modelVisibilityScroll > QWidget > QWidget { "
          "background: %1; }"
          "QWidget#modelVisibilityContent { background: %1; }"
          "QLabel { color: %2; }"
          "QLabel#modelVisibilityHint { color: %3; }"
          "QLabel#modelVisibilityStatus { color: %3; }"
          "QCheckBox { color: %2; spacing: 8px; min-height: 20px; }"
          "QCheckBox::indicator { width: 13px; height: 13px; "
          "border: 1px solid %5; border-radius: 3px; background: %4; }"
          "QToolButton { color: %3; background: transparent; border: none; "
          "padding: 0; }"
          "QCheckBox::indicator:hover { border-color: %7; }"
          "QCheckBox::indicator:checked { background: %7; border-color: %7; "
          "image: url(:/check.svg); }"
          "QCheckBox::indicator:indeterminate { background: %7; "
          "border-color: %7; image: url(:/dash.svg); }"
          "QPushButton { background: %4; color: %2; border: 1px solid %5; "
          "border-radius: 8px; padding: 6px 12px; }"
          "QPushButton:hover { background: %6; }"
          "QPushButton:disabled { color: %3; }"
          "QPushButton#modelVisibilitySave { background: %7; color: white; "
          "border-color: %7; }")
          .arg(theme_.surface.name(), theme_.foreground.name(),
               theme_.text_secondary.name(), theme_.surface_raised.name(),
               CssColor(theme_.stroke), CssColor(theme_.hover),
               theme_.accent.name()));
  auto* root = new QVBoxLayout(dialog);
  auto* hint = new QLabel(
      QStringLiteral("Unchecked models stay in the catalog but disappear from "
                     "the composer picker."),
      dialog);
  hint->setObjectName(QStringLiteral("modelVisibilityHint"));
  hint->setWordWrap(true);
  root->addWidget(hint);

  auto* scroll = new QScrollArea(dialog);
  scroll->setObjectName(QStringLiteral("modelVisibilityScroll"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setMaximumHeight(480);
  QPalette scroll_palette = scroll->palette();
  scroll_palette.setColor(QPalette::Window, theme_.surface);
  scroll_palette.setColor(QPalette::Base, theme_.surface);
  scroll_palette.setColor(QPalette::WindowText, theme_.foreground);
  scroll_palette.setColor(QPalette::Text, theme_.foreground);
  scroll->setPalette(scroll_palette);
  scroll->viewport()->setPalette(scroll_palette);
  auto* content = new QWidget(scroll);
  content->setObjectName(QStringLiteral("modelVisibilityContent"));
  content->setAutoFillBackground(true);
  QPalette content_palette = content->palette();
  content_palette.setColor(QPalette::Window, theme_.surface);
  content_palette.setColor(QPalette::WindowText, theme_.foreground);
  content->setPalette(content_palette);
  auto* form = new QVBoxLayout(content);
  form->setContentsMargins(12, 8, 12, 8);
  form->setSpacing(6);
  scroll->setWidget(content);
  root->addWidget(scroll);

  auto* status = new QLabel(dialog);
  status->setObjectName(QStringLiteral("modelVisibilityStatus"));
  status->setWordWrap(true);
  root->addWidget(status);

  auto* actions = new QHBoxLayout();
  auto* show_all = new QPushButton(QStringLiteral("Show all"), dialog);
  show_all->setObjectName(QStringLiteral("modelVisibilityAll"));
  actions->addWidget(show_all);
  auto* refresh = new QPushButton(QStringLiteral("Refresh models"), dialog);
  refresh->setObjectName(QStringLiteral("modelVisibilityRefresh"));
  actions->addWidget(refresh);
  actions->addStretch(1);
  auto* cancel = new QPushButton(QStringLiteral("Cancel"), dialog);
  cancel->setObjectName(QStringLiteral("modelVisibilityCancel"));
  actions->addWidget(cancel);
  auto* save = new QPushButton(QStringLiteral("Save"), dialog);
  save->setObjectName(QStringLiteral("modelVisibilitySave"));
  save->setDefault(true);
  actions->addWidget(save);
  root->addLayout(actions);

  model_visibility_dialog_ = dialog;
  model_visibility_content_ = content;
  model_visibility_form_ = form;
  model_visibility_status_ = status;
  model_visibility_refresh_ = refresh;
  // Open on the provider the session routes to; the rest stay collapsed.
  if (model_visibility_open_.isEmpty() && !provider_.isEmpty()) {
    model_visibility_open_.insert(provider_);
  }

  QObject::connect(show_all, &QPushButton::clicked, dialog, [this]() {
    for (QCheckBox* box : model_visibility_boxes_) {
      box->setChecked(true);
    }
    for (const auto& group : model_visibility_groups_) {
      SyncVisibilityHeader(VisibilityGroup{group.first, group.second});
    }
  });
  QObject::connect(refresh, &QPushButton::clicked, dialog, [this]() {
    if (!on_refresh_models || model_refresh_pending_) {
      return;
    }
    model_refresh_pending_ = true;
    model_refresh_serial_ = model_catalog_serial_;
    model_visibility_refresh_->setEnabled(false);
    model_visibility_refresh_->setText(QStringLiteral("Refreshing\u2026"));
    model_visibility_status_->setText(
        QStringLiteral("Asking the gateway for the provider catalog\u2026"));
    on_refresh_models();
  });
  QObject::connect(cancel, &QPushButton::clicked, dialog, &QDialog::reject);
  QObject::connect(save, &QPushButton::clicked, dialog, [this, dialog]() {
    QSet<QString> hidden;
    for (auto it = model_visibility_boxes_.constBegin();
         it != model_visibility_boxes_.constEnd(); ++it) {
      if (!it.value()->isChecked()) {
        hidden.insert(it.key());
      }
    }
    SetHiddenModels(hidden);
    SetNativePref(QStringLiteral("native.model_visibility"),
                  FormatHiddenModels(hidden));
    dialog->accept();
  });
  PopulateModelVisibility();
  return dialog;
}

void Composer::PopulateModelVisibility() {
  if (model_visibility_form_ == nullptr) {
    return;
  }
  // A refresh lands while the user may already have toggled boxes and expanded
  // providers. Capture both before the rows go away so rebuilding is invisible
  // apart from the new models.
  QHash<QString, bool> toggled;
  for (auto it = model_visibility_boxes_.constBegin();
       it != model_visibility_boxes_.constEnd(); ++it) {
    toggled.insert(it.key(), it.value()->isChecked());
  }
  model_visibility_boxes_.clear();
  model_visibility_groups_.clear();
  while (QLayoutItem* item = model_visibility_form_->takeAt(0)) {
    if (QWidget* widget = item->widget()) {
      // Disconnect only this window's handlers: rows capture sibling boxes
      // that are about to go away, but a fully wildcard disconnect would also
      // tear down the destroyed() hook Qt installs on every child widget.
      QObject::disconnect(widget, nullptr, this, nullptr);
      widget->hide();
      widget->deleteLater();
    }
    delete item;
  }
  QDialog* dialog = model_visibility_dialog_;
  if (dialog == nullptr) {
    return;
  }

  bool first_provider = true;
  for (const ModelProvider& provider : providers_) {
    if (!first_provider) {
      model_visibility_form_->addSpacing(4);
    }
    first_provider = false;
    const QString provider_name =
        provider.name.isEmpty() ? provider.slug : provider.name;
    auto* header = new QWidget(model_visibility_content_);
    auto* header_row = new QHBoxLayout(header);
    header_row->setContentsMargins(0, 0, 0, 0);
    header_row->setSpacing(4);
    auto* expand = new QToolButton(header);
    expand->setObjectName(
        QStringLiteral("modelVisibilityExpand_%1").arg(provider.slug));
    expand->setAccessibleName(
        QStringLiteral("Show or hide %1 models").arg(provider_name));
    expand->setFixedSize(18, 18);
    expand->setAutoRaise(true);
    header_row->addWidget(expand);
    auto* provider_box = new QCheckBox(provider_name, header);
    provider_box->setObjectName(
        QStringLiteral("modelVisibilityProvider_%1").arg(provider.slug));
    provider_box->setFont(theme_.UiFont(12, QFont::DemiBold));
    provider_box->setTristate(true);
    provider_box->setToolTip(
        QStringLiteral("Select or clear all %1 models").arg(provider_name));
    provider_box->setAccessibleName(
        QStringLiteral("All %1 models").arg(provider_name));
    header_row->addWidget(provider_box);
    header_row->addStretch(1);
    model_visibility_form_->addWidget(header);

    auto* body = new QWidget(model_visibility_content_);
    body->setObjectName(
        QStringLiteral("modelVisibilityModels_%1").arg(provider.slug));
    auto* body_layout = new QVBoxLayout(body);
    body_layout->setContentsMargins(28, 2, 0, 2);
    body_layout->setSpacing(4);
    const bool expanded = model_visibility_open_.contains(provider.slug);
    body->setVisible(expanded);
    expand->setText(expanded ? QStringLiteral("\u25be")
                             : QStringLiteral("\u25b8"));
    const QString slug = provider.slug;
    QObject::connect(expand, &QToolButton::clicked, dialog,
                     [this, body, expand, slug]() {
                       const bool show = !body->isVisible();
                       body->setVisible(show);
                       expand->setText(show ? QStringLiteral("\u25be")
                                            : QStringLiteral("\u25b8"));
                       if (show) {
                         model_visibility_open_.insert(slug);
                       } else {
                         model_visibility_open_.remove(slug);
                       }
                     });

    VisibilityGroup group;
    group.header = provider_box;
    for (const QString& model : provider.models) {
      const QString key = ModelVisibilityKey(provider.slug, model);
      auto* box = new QCheckBox(model, body);
      box->setObjectName(
          QStringLiteral("modelVisibility_%1_%2").arg(provider.slug, model));
      box->setChecked(toggled.contains(key) ? toggled.value(key)
                                            : !hidden_models_.contains(key));
      model_visibility_boxes_.insert(key, box);
      group.boxes.push_back(box);
      body_layout->addWidget(box);
    }
    model_visibility_form_->addWidget(body);
    SyncVisibilityHeader(group);
    QObject::connect(provider_box, &QCheckBox::clicked, dialog, [group]() {
      const bool all_checked =
          std::all_of(group.boxes.begin(), group.boxes.end(),
                      [](const QCheckBox* box) { return box->isChecked(); });
      for (QCheckBox* box : group.boxes) {
        box->setChecked(!all_checked);
      }
      SyncVisibilityHeader(group);
    });
    for (QCheckBox* box : group.boxes) {
      QObject::connect(box, &QCheckBox::toggled, dialog,
                       [group]() { SyncVisibilityHeader(group); });
    }
    model_visibility_groups_.emplace_back(provider_box, group.boxes);
  }
  if (providers_.empty()) {
    auto* none = new QLabel(
        QStringLiteral("The gateway has not returned a model catalog yet."),
        model_visibility_content_);
    none->setWordWrap(true);
    model_visibility_form_->addWidget(none);
  }
  model_visibility_form_->addStretch(1);
  if (model_visibility_status_ != nullptr) {
    int models = 0;
    for (const ModelProvider& provider : providers_) {
      models += static_cast<int>(provider.models.size());
    }
    model_visibility_status_->setText(
        providers_.empty()
            ? QStringLiteral("No models cached yet \u2014 press Refresh.")
            : QStringLiteral("%1 providers \u00b7 %2 models")
                  .arg(providers_.size())
                  .arg(models));
  }
}

QDialog* Composer::ShowModelVisibilityDialogForTest() {
  return BuildModelVisibilityDialog();
}

void Composer::ShowModelVisibilityDialog() {
  QDialog* dialog = BuildModelVisibilityDialog();
  dialog->exec();
  // The dialog is one-shot: drop the member pointers before the deferred
  // delete so a catalog landing on the next tick cannot populate a dying list.
  model_visibility_dialog_ = nullptr;
  model_visibility_content_ = nullptr;
  model_visibility_form_ = nullptr;
  model_visibility_status_ = nullptr;
  model_visibility_refresh_ = nullptr;
  model_visibility_boxes_.clear();
  model_visibility_groups_.clear();
  dialog->deleteLater();
}

namespace {

QString CompactTokens(qint64 value) {
  if (value >= 1000000) {
    return QStringLiteral("%1m").arg(value / 1000000.0, 0, 'f', 1);
  }
  if (value >= 1000) {
    const double thousands = value / 1000.0;
    return QStringLiteral("%1k").arg(thousands, 0, 'f',
                                     thousands < 10.0 ? 1 : 0);
  }
  return QString::number(value);
}

}  // namespace

void Composer::SetUsage(qint64 context_used, qint64 context_max) {
  if (context_used_ == context_used && context_max_ == context_max) {
    return;
  }
  context_used_ = context_used;
  context_max_ = context_max;
  update();
}

QString Composer::TokenUsageText() const {
  if (context_max_ <= 0) {
    return QString();
  }
  const int percent = static_cast<int>(std::min<qint64>(
      100, (context_used_ * 100 + context_max_ / 2) / context_max_));
  return QStringLiteral("%1 / %2 · %3%")
      .arg(CompactTokens(context_used_), CompactTokens(context_max_))
      .arg(percent);
}

void Composer::SetVoiceState(bool recording, const QString& partial,
                             const QString& status) {
  if (voice_recording_ == recording && voice_partial_ == partial &&
      voice_status_ == status) {
    return;
  }
  voice_recording_ = recording;
  voice_partial_ = partial;
  voice_status_ = status;
  update();
}

QString Composer::VoiceStatusText() const {
  if (!voice_partial_.trimmed().isEmpty()) {
    return voice_partial_.trimmed();
  }
  if (voice_recording_) {
    return QStringLiteral("Listening…");
  }
  return voice_status_;
}

void Composer::SetPinnedContextCount(int count) {
  const int next = std::max(0, count);
  if (pinned_context_count_ == next) {
    return;
  }
  pinned_context_count_ = next;
  update();
}

void Composer::SetHistory(const QStringList& history) {
  // Transcript updates arrive continuously while a reply streams. If the user
  // is already browsing, keep them on the same prompt instead of resetting to
  // the newest entry on every update (which made repeated Up presses look
  // like they did nothing).
  if (history_cursor_ >= 0 && history_cursor_ < history_.size()) {
    const QString selected = history_.at(history_cursor_);
    const int next = history.indexOf(selected);
    if (next >= 0) {
      history_ = history;
      history_cursor_ = next;
      return;
    }
  }
  history_ = history;
  history_cursor_ = -1;
  history_draft_.clear();
}

void Composer::SetPathLister(
    std::function<void(const QString&, PathListCallback)> lister) {
  path_lister_ = std::move(lister);
  path_cache_.clear();
  path_pending_.clear();
  ++mention_generation_;
}

void Composer::SetMentionRoot(const QString& root) {
  if (mention_root_ == root) {
    return;
  }
  mention_root_ = root;
  path_cache_.clear();
  path_pending_.clear();
  ++mention_generation_;
}

bool Composer::MentionMenuVisible() const {
  return mention_menu_ != nullptr && mention_menu_->isVisible();
}

QStringList Composer::MentionMenuEntries() const {
  QStringList entries;
  if (mention_menu_ == nullptr) {
    return entries;
  }
  for (int i = 0; i < mention_menu_->count(); ++i) {
    entries.append(mention_menu_->item(i)->text());
  }
  return entries;
}

QString Composer::MentionDisplayPath(const QString& absolute) const {
  if (mention_root_.isEmpty()) {
    return absolute;
  }
  QString root = mention_root_;
  if (!root.endsWith(QLatin1Char('/'))) {
    root += QLatin1Char('/');
  }
  return absolute.startsWith(root) ? absolute.mid(root.size()) : absolute;
}

void Composer::StyleCompletionMenu(QListWidget* menu) {
  if (menu == nullptr) {
    return;
  }
  const QColor surface = OpaqueColor(theme_.surface, theme_.background);
  const QColor border = OpaqueColor(theme_.stroke, surface);
  const QColor selected = OpaqueColor(theme_.hover, surface);
  menu->setStyleSheet(
      QStringLiteral(
          "QListWidget { background: %1; color: %2; border: 1px solid %3; "
          "border-radius: 8px; padding: 4px; outline: none; "
          "selection-background-color: %4; selection-color: %2; }"
          "QListWidget::item { padding: 5px 8px; border-radius: 5px; "
          "color: %2; }"
          "QListWidget::item:selected { background: %4; color: %2; }")
          .arg(surface.name(QColor::HexArgb),
               theme_.foreground.name(QColor::HexArgb),
               border.name(QColor::HexArgb), selected.name(QColor::HexArgb)));
  // The tool window has no parent surface behind it; without an explicit
  // opaque palette the platform can paint the list viewport through.
  QPalette palette = menu->palette();
  palette.setColor(QPalette::Base, surface);
  palette.setColor(QPalette::Window, surface);
  palette.setColor(QPalette::Text, theme_.foreground);
  palette.setColor(QPalette::Highlight, selected);
  palette.setColor(QPalette::HighlightedText, theme_.foreground);
  menu->setPalette(palette);
  menu->viewport()->setPalette(palette);
  // QStyleSheetStyle clears the viewport's auto-fill flag during polish; set
  // it after polishing and mark the viewport styled so the opaque surface is
  // painted even though the tool window has no backing parent.
  menu->ensurePolished();
  menu->viewport()->setAttribute(Qt::WA_StyledBackground, true);
  menu->setAutoFillBackground(true);
  menu->viewport()->setAutoFillBackground(true);
}

void Composer::UpdateMentionMenu() {
  if (mention_menu_ == nullptr || !path_lister_ || mention_root_.isEmpty()) {
    HideMentionMenu();
    return;
  }
  // A leading slash command owns the popup while it has matches. Typing
  // `/Volumes/...` stops matching the catalog and falls through to paths.
  if (SlashMenuVisible()) {
    HideMentionMenu();
    return;
  }
  const QTextCursor cursor = editor_->textCursor();
  // Paths live inside the current paragraph. Reading the block avoids
  // copying the whole draft into a temporary string for every keystroke.
  const QString before = cursor.block().text().left(cursor.positionInBlock());
  // A trigger only opens the popup at the start of a whitespace-delimited
  // token. Scanning to the token boundary also keeps `/` inside an absolute
  // path (`/work/src`) from being mistaken for a second trigger, and leaves
  // prose such as `and/or`, `http://`, or `(@name` untouched.
  int trigger_position = before.size();
  while (trigger_position > 0 && !before.at(trigger_position - 1).isSpace()) {
    --trigger_position;
  }
  if (trigger_position >= before.size()) {
    HideMentionMenu();
    return;
  }
  const QChar trigger = before.at(trigger_position);
  if (trigger != QLatin1Char('@') && trigger != QLatin1Char('/')) {
    HideMentionMenu();
    return;
  }
  const QString token = before.mid(trigger_position);
  for (const QChar ch : token) {
    if (ch.isSpace()) {
      HideMentionMenu();
      return;
    }
  }
  if (trigger == QLatin1Char('@') &&
      (token.startsWith(QStringLiteral("@file:")) ||
       token.startsWith(QStringLiteral("@folder:")))) {
    HideMentionMenu();
    return;
  }
  const QString after_trigger = token.mid(1);
  const int separator = after_trigger.lastIndexOf(QLatin1Char('/'));
  const QString prefix =
      separator >= 0 ? after_trigger.mid(separator + 1) : after_trigger;
  QString directory_part;
  if (trigger == QLatin1Char('/')) {
    // The sigil is the path's first slash, so keep it when resolving an
    // absolute path. A slash path is always shown and inserted absolutely.
    directory_part = token.left(token.lastIndexOf(QLatin1Char('/')) + 1);
  } else if (separator >= 0) {
    directory_part = after_trigger.left(separator + 1);
  }

  QString directory;
  if (directory_part.isEmpty()) {
    directory = mention_root_;
  } else if (directory_part.startsWith(QLatin1Char('/'))) {
    directory = directory_part;
  } else if (directory_part.startsWith(QStringLiteral("~/"))) {
    directory = mention_root_ + directory_part.mid(1);
  } else {
    directory = mention_root_;
    if (!directory.endsWith(QLatin1Char('/'))) {
      directory += QLatin1Char('/');
    }
    directory += directory_part;
  }
  while (directory.size() > 1 && directory.endsWith(QLatin1Char('/'))) {
    directory.chop(1);
  }

  if (!path_cache_.contains(directory)) {
    if (!path_pending_.contains(directory)) {
      path_pending_.insert(directory);
      const int generation = mention_generation_;
      QPointer<Composer> self(this);
      path_lister_(directory,
                   [self, directory, generation](const QJsonArray& entries,
                                                 const QString& error) {
                     if (self == nullptr) {
                       return;
                     }
                     self->path_pending_.remove(directory);
                     if (generation != self->mention_generation_) {
                       return;
                     }
                     if (!error.isEmpty()) {
                       self->HideMentionMenu();
                       return;
                     }
                     self->path_cache_.insert(directory, entries);
                     self->UpdateMentionMenu();
                   });
    }
    return;
  }
  const QJsonArray entries = path_cache_.value(directory);
  mention_menu_->clear();
  for (const QJsonValue& value : entries) {
    const QJsonObject entry = value.toObject();
    const QString name = entry.value(QStringLiteral("name")).toString();
    if (!name.startsWith(prefix, Qt::CaseInsensitive)) {
      continue;
    }
    const bool is_directory =
        entry.value(QStringLiteral("isDirectory")).toBool();
    auto* item = new QListWidgetItem(
        is_directory ? name + QLatin1Char('/') : name, mention_menu_);
    const QString absolute = entry.value(QStringLiteral("path")).toString();
    item->setData(Qt::UserRole, absolute);
    item->setData(Qt::UserRole + 1, is_directory);
  }
  if (mention_menu_->count() == 0) {
    HideMentionMenu();
    return;
  }
  mention_directory_ = directory;
  mention_prefix_ = prefix;
  mention_token_ = token;
  mention_trigger_ = trigger;
  mention_menu_->setCurrentRow(0);
  const QRectF card = CardRect();
  const int width = std::min<int>(440, std::max<int>(240, card.width()));
  const QPoint origin = mapToGlobal(QPoint(static_cast<int>(card.left()) + 14,
                                           static_cast<int>(card.top()) - 188));
  mention_menu_->setGeometry(
      origin.x(), origin.y(), width,
      std::min<int>(180, mention_menu_->count() * 24 + 8));
  mention_menu_->show();
  mention_menu_->viewport()->setAutoFillBackground(true);
}

void Composer::HideMentionMenu() {
  if (mention_menu_ != nullptr && mention_menu_->isVisible()) {
    mention_menu_->hide();
  }
}

void Composer::AcceptMention() {
  if (mention_menu_ == nullptr || mention_menu_->currentItem() == nullptr) {
    return;
  }
  QListWidgetItem* item = mention_menu_->currentItem();
  const QString absolute = item->data(Qt::UserRole).toString();
  const bool is_directory = item->data(Qt::UserRole + 1).toBool();
  // `@` mentions are shown relative to the project so they survive moves;
  // slash paths are absolute and must keep their leading directories.
  const QString display = mention_trigger_ == QLatin1Char('/')
                              ? absolute
                              : MentionDisplayPath(absolute);
  QString replacement = mention_trigger_ == QLatin1Char('/')
                            ? display
                            : QStringLiteral("@") + display;
  if (is_directory && !replacement.endsWith(QLatin1Char('/'))) {
    replacement += QLatin1Char('/');
  }
  const QTextCursor cursor = editor_->textCursor();
  const int end = cursor.position();
  const int start = end - mention_token_.size();
  QTextCursor edit = cursor;
  edit.setPosition(std::max(0, start));
  edit.setPosition(end, QTextCursor::KeepAnchor);
  edit.insertText(is_directory ? replacement : replacement + QLatin1Char(' '));
  editor_->setTextCursor(edit);
  HideMentionMenu();
  if (is_directory) {
    UpdateMentionMenu();
  } else {
    FocusEditor();
  }
}

QString Composer::PromotePathRefs(const QString& text) {
  static const QRegularExpression bare_path(QStringLiteral(
      R"((?<![\w@/])@((?!(?:file|folder|url|image|tool|line|terminal|session|git):)[^\s@:]*/[^\s@:]*))"));
  QString out;
  int cursor = 0;
  auto matches = bare_path.globalMatch(text);
  while (matches.hasNext()) {
    const QRegularExpressionMatch match = matches.next();
    const QString path = match.captured(1);
    QString trimmed = path;
    while (trimmed.endsWith(QLatin1Char('/'))) {
      trimmed.chop(1);
    }
    if (trimmed.isEmpty()) {
      continue;
    }
    trimmed.replace(QLatin1Char('"'), QStringLiteral("\\\""));
    out += text.mid(cursor, match.capturedStart() - cursor);
    out += path.endsWith(QLatin1Char('/'))
               ? QStringLiteral("@folder:\"%1\"").arg(trimmed)
               : QStringLiteral("@file:\"%1\"").arg(trimmed);
    cursor = match.capturedEnd();
  }
  return out + text.mid(cursor);
}

void Composer::SetReasoning(const QString& effort) {
  if (effort.isEmpty()) {
    return;
  }
  reasoning_ = effort;
  if (reasoning_button_ != nullptr) {
    reasoning_button_->setText(effort);
    reasoning_button_->setToolTip(
        QStringLiteral("Reasoning effort: %1").arg(effort));
  }
  LayoutEditor();
  update();
}

void Composer::ShowModelMenu() {
  QMenu menu(this);
  menu.setFont(theme_.UiFont(11, QFont::Normal));
  menu.setStyleSheet(
      QStringLiteral(
          "QMenu { background: %1; color: %2; border: 1px solid %3; "
          "padding: 4px; }"
          "QMenu::item { padding: 5px 18px 5px 10px; border-radius: 5px; }"
          // Without an explicit box the platform check mark is scaled to the
          // whole item rect, which draws a 22px tick beside 11pt text.
          "QMenu::indicator { width: 12px; height: 12px; }"
          "QMenu::item:selected { background: %4; }"
          "QMenu::item:disabled { color: %5; }")
          .arg(theme_.surface.name(), theme_.foreground.name(),
               theme_.stroke.name(), theme_.selected.name(),
               theme_.text_tertiary.name()));
  // The catalog groups models by provider but never said which provider the
  // turn actually routes to. Keep that route visible before the lists.
  QAction* current = menu.addAction(ModelSwitcherHeaderText());
  current->setEnabled(false);
  QFont current_font = theme_.UiFont(10, QFont::Normal);
  current_font.setBold(true);
  current->setFont(current_font);
  menu.addSeparator();
  const std::vector<ModelProvider> visible =
      VisibleModelCatalog(providers_, hidden_models_);
  for (const ModelProvider& provider : visible) {
    const bool is_current_provider =
        !provider_.isEmpty() && provider.slug == provider_;
    const QString title =
        provider.name.isEmpty() ? provider.slug : provider.name;
    QMenu* submenu = menu.addMenu(title);
    submenu->setFont(theme_.UiFont(11, QFont::Normal));
    if (is_current_provider) {
      // A "\u2713 " prefix drew a tick as tall as the label, twice the size of
      // the check the model rows use; the header line above already names the
      // route, so hold the current provider with weight instead of a glyph.
      submenu->menuAction()->setFont(theme_.UiFont(11, QFont::DemiBold));
    }
    for (const QString& model : provider.models) {
      QAction* action = submenu->addAction(model);
      const bool is_current_model =
          is_current_provider && model == model_label_;
      action->setCheckable(true);
      action->setChecked(is_current_model);
      if (is_current_model) {
        action->setFont(theme_.UiFont(11, QFont::DemiBold));
      }
      connect(action, &QAction::triggered, this, [this, provider, model]() {
        provider_ = provider.slug;
        SetModelLabel(model);
        if (on_model_selected) {
          on_model_selected(provider.slug, model);
        }
      });
    }
  }
  if (providers_.empty()) {
    QAction* none = menu.addAction(QStringLiteral("No models available"));
    none->setEnabled(false);
  } else if (visible.empty()) {
    QAction* none = menu.addAction(QStringLiteral("All models hidden"));
    none->setEnabled(false);
  }
  menu.addSeparator();
  QAction* use_default = menu.addAction(QStringLiteral("Use profile default"));
  connect(use_default, &QAction::triggered, this, [this]() {
    if (on_use_default_model) {
      on_use_default_model();
    }
  });
  QAction* set_default =
      menu.addAction(QStringLiteral("Set as profile default"));
  set_default->setEnabled(!provider_.isEmpty() && !model_label_.isEmpty());
  connect(set_default, &QAction::triggered, this, [this]() {
    if (on_set_default_model) {
      on_set_default_model(provider_, model_label_);
    }
  });
  QAction* visibility = menu.addAction(QStringLiteral("Visible models…"));
  connect(visibility, &QAction::triggered, this,
          [this]() { ShowModelVisibilityDialog(); });
  menu.exec(
      model_button_->mapToGlobal(QPoint(0, -menu.sizeHint().height() - 4)));
}

void Composer::ShowReasoningMenu() {
  QMenu menu(this);
  menu.setFont(theme_.UiFont(11, QFont::Normal));
  menu.setStyleSheet(
      QStringLiteral(
          "QMenu { background: %1; color: %2; border: 1px solid %3; "
          "padding: 4px; }"
          "QMenu::item { padding: 5px 18px 5px 10px; border-radius: 5px; }"
          "QMenu::indicator { width: 12px; height: 12px; }"
          "QMenu::item:selected { background: %4; }")
          .arg(theme_.surface.name(), theme_.foreground.name(),
               theme_.stroke.name(), theme_.selected.name()));
  for (const QString& level :
       {QStringLiteral("off"), QStringLiteral("low"), QStringLiteral("medium"),
        QStringLiteral("high")}) {
    QAction* action = menu.addAction(level);
    action->setCheckable(true);
    action->setChecked(level == reasoning_);
    connect(action, &QAction::triggered, this, [this, level]() {
      SetReasoning(level);
      if (on_reasoning_selected) {
        on_reasoning_selected(level);
      }
    });
  }
  menu.exec(
      reasoning_button_->mapToGlobal(QPoint(0, -menu.sizeHint().height() - 4)));
}

void Composer::UpdateChipStyles() {
  if (model_button_ == nullptr || reasoning_button_ == nullptr ||
      provider_button_ == nullptr) {
    return;
  }
  const QString common = QStringLiteral(
      "QPushButton { border: none; text-align: left; padding: "
      "0 0 0 10px; font-size: 11px; font-weight: 600; }");
  model_button_->setStyleSheet(
      common +
      QStringLiteral("QPushButton { background: transparent; color: %1; "
                     "} QPushButton:hover { color: %2; }")
          .arg(theme_.text_secondary.name(), theme_.foreground.name()));
  const QColor pill = Mix(theme_.surface, theme_.foreground, 0.08);
  const QColor pill_hover = Mix(theme_.surface, theme_.foreground, 0.14);
  reasoning_button_->setStyleSheet(
      common +
      QStringLiteral("QPushButton { background: %1; color: %2; "
                     "border-radius: 10px; padding: 0 8px; } "
                     "QPushButton:hover { background: %3; }")
          .arg(pill.name(), theme_.text_secondary.name(), pill_hover.name()));
  const QColor provider_pill = Mix(theme_.surface, theme_.accent, 0.10);
  const QColor provider_hover = Mix(theme_.surface, theme_.accent, 0.18);
  provider_button_->setStyleSheet(
      common + QStringLiteral("QPushButton { background: %1; color: %2; "
                              "border-radius: 10px; padding: 0 8px; } "
                              "QPushButton:hover { background: %3; }")
                   .arg(provider_pill.name(), theme_.accent.name(),
                        provider_hover.name()));
}

void Composer::SetTheme(const Theme& theme) {
  theme_ = theme;
  UpdateEditorStyle();
  UpdateChipStyles();
  StyleCompletionMenu(slash_menu_);
  StyleCompletionMenu(mention_menu_);
  update();
}

void Composer::UpdateEditorStyle() {
  editor_->setFont(theme_.UiFont(13, QFont::Normal));
  QPalette palette = editor_->palette();
  palette.setColor(QPalette::Text, theme_.foreground);
  palette.setColor(QPalette::PlaceholderText, theme_.text_tertiary);
  palette.setColor(QPalette::Highlight, theme_.selected);
  palette.setColor(QPalette::HighlightedText, theme_.foreground);
  palette.setColor(QPalette::Base, Qt::transparent);
  editor_->setPalette(palette);
  editor_->setStyleSheet(
      QStringLiteral(
          "QTextEdit { background: transparent; border: none; padding: 0px; "
          "color: %1; }"
          "QScrollBar:vertical { background: transparent; width: 10px; "
          "margin: 4px 2px 4px 0px; }"
          "QScrollBar::handle:vertical { background: rgba(127,127,127,0.30); "
          "border-radius: 3px; min-height: 24px; }"
          "QScrollBar::add-line:vertical, QScrollBar::sub-line:vertical "
          "{ height: 0; }"
          "QScrollBar::add-page:vertical, QScrollBar::sub-page:vertical "
          "{ background: transparent; }")
          .arg(theme_.foreground.name()));
}

void Composer::SetText(const QString& text) {
  suppress_draft_changed_ = true;
  editor_->setPlainText(text);
  suppress_draft_changed_ = false;
  QTextCursor cursor = editor_->textCursor();
  cursor.movePosition(QTextCursor::End);
  editor_->setTextCursor(cursor);
  // textChanged fires inside setPlainText, before the caret reaches the end,
  // so the popup update is repeated once the caret is where the user sees it.
  UpdateSlashMenu();
  UpdateMentionMenu();
}

void Composer::SetModelLabel(const QString& model) {
  if (model.isEmpty() || model_label_ == model) {
    UpdateModelChip();
    return;
  }
  model_label_ = model;
  UpdateModelChip();
  update();
}

QString Composer::CurrentProviderName() const {
  if (provider_.isEmpty()) {
    return {};
  }
  for (const ModelProvider& provider : providers_) {
    if (provider.slug == provider_) {
      return provider.name.isEmpty() ? provider.slug : provider.name;
    }
  }
  return provider_;
}

QString Composer::ModelSwitcherHeaderText() const {
  const QString provider = CurrentProviderName();
  if (provider.isEmpty()) {
    return model_label_ == QStringLiteral("model")
               ? QStringLiteral("Profile default model")
               : QStringLiteral("Profile default \u00b7 %1").arg(model_label_);
  }
  return QStringLiteral("Using %1 \u00b7 %2").arg(provider, model_label_);
}

void Composer::UpdateModelChip() {
  if (model_button_ == nullptr) {
    return;
  }
  model_button_->setText(model_label_);
  const QString provider = CurrentProviderName();
  const QString route =
      provider.isEmpty()
          ? model_label_
          : QStringLiteral("%1 \u00b7 %2").arg(provider, model_label_);
  if (provider_button_ != nullptr) {
    provider_button_->setText(
        provider.isEmpty() ? QStringLiteral("Profile default") : provider);
    provider_button_->setToolTip(
        QStringLiteral("Provider: %1 \u2014 click to change provider or model")
            .arg(provider.isEmpty() ? QStringLiteral("profile default")
                                    : provider));
    provider_button_->setAccessibleDescription(route);
  }
  model_button_->setToolTip(
      QStringLiteral("%1 \u2014 click to change provider or model").arg(route));
  model_button_->setAccessibleDescription(route);
  LayoutEditor();
}

void Composer::SetSlashCommands(std::vector<SlashCommand> commands) {
  if (commands.empty()) {
    return;
  }
  slash_commands_ = std::move(commands);
  if (SlashMenuVisible()) {
    UpdateSlashMenu();
  }
}

void Composer::SetRunning(bool running, qint64 started_ms) {
  Q_UNUSED(started_ms);
  if (running_ == running) {
    return;
  }
  running_ = running;
  update();
}

void Composer::SetQueuedPrompts(int count) {
  const int bounded = std::max(0, count);
  if (queued_prompts_ == bounded) {
    return;
  }
  queued_prompts_ = bounded;
  update();
}

void Composer::Clear() {
  editor_->clear();
  attachments_.clear();
  // A submitted prompt (or a handled command) starts a new shell-history
  // session; the next Up should recall the newest entry, not resume a browse
  // position from before the submission.
  history_cursor_ = -1;
  history_draft_.clear();
  ResetEditorHeight();
  update();
}

QString Composer::Text() const { return editor_->toPlainText(); }

void Composer::FocusEditor() { editor_->setFocus(Qt::ShortcutFocusReason); }

QRectF Composer::CardRect() const {
  return QRectF(0, 4, width(), height() - 10);
}

QRectF Composer::SendRect() const {
  const qreal action_bottom = CardRect().bottom() - 10;
  return QRectF(CardRect().right() - 14 - kSendSize, action_bottom - kSendSize,
                kSendSize, kSendSize);
}

QRectF Composer::AttachRect() const {
  const qreal action_bottom = CardRect().bottom() - 10;
  return QRectF(CardRect().left() + 14, action_bottom - kSendSize, 18,
                kSendSize);
}

QRectF Composer::VoiceRect() const {
  const QRectF attach = AttachRect();
  return QRectF(attach.right() + 4, attach.top(), 20, attach.height());
}

QRectF Composer::AttachmentChipRect(int index) const {
  if (index < 0 || index >= static_cast<int>(attachments_.size())) {
    return QRectF();
  }
  const QRectF card = CardRect();
  const QFontMetricsF metrics(theme_.UiFont(10, QFont::Normal));
  const int top = static_cast<int>(card.top() + 16 + editor_height_);
  int left = static_cast<int>(card.left() + 14);
  const int max_right = static_cast<int>(card.right() - 18);
  const auto width_for = [&](int item) {
    return std::min<qreal>(
        180.0, metrics.horizontalAdvance(attachments_[item].first) + 50.0);
  };
  for (int i = 0; i < index; ++i) {
    left += static_cast<int>(width_for(i)) + 6;
  }
  const qreal width = width_for(index);
  if (left + width > max_right) {
    return QRectF();
  }
  return QRectF(left, top, width, 20);
}

int Composer::VisibleAttachmentCount() const {
  for (int i = 0; i < static_cast<int>(attachments_.size()); ++i) {
    if (AttachmentChipRect(i).isNull()) {
      return i;
    }
  }
  return static_cast<int>(attachments_.size());
}

QRectF Composer::AttachmentDrawerRect() const {
  const int visible = VisibleAttachmentCount();
  if (visible >= static_cast<int>(attachments_.size())) {
    return QRectF();
  }
  const QRectF card = CardRect();
  int left = static_cast<int>(card.left() + 14);
  if (visible > 0) {
    left = static_cast<int>(AttachmentChipRect(visible - 1).right()) + 6;
  }
  const int hidden = static_cast<int>(attachments_.size()) - visible;
  const QFontMetricsF metrics(theme_.UiFont(10, QFont::Normal));
  const qreal width = std::max<qreal>(
      34.0, metrics.horizontalAdvance(QStringLiteral("+%1").arg(hidden)) + 20);
  return QRectF(left, card.top() + 16 + editor_height_, width, 20);
}

void Composer::ShowAttachmentDrawer() {
  const int visible = VisibleAttachmentCount();
  if (visible >= static_cast<int>(attachments_.size())) {
    return;
  }
  auto* menu = new QMenu(this);
  menu->setObjectName(QStringLiteral("composerAttachmentDrawer"));
  menu->setAttribute(Qt::WA_DeleteOnClose);
  for (int i = visible; i < static_cast<int>(attachments_.size()); ++i) {
    QAction* action =
        menu->addAction(QStringLiteral("Remove %1").arg(attachments_[i].first));
    action->setData(i);
    QObject::connect(action, &QAction::triggered, this,
                     [this, i]() { RemoveAttachment(i); });
  }
  menu->popup(mapToGlobal(AttachmentDrawerRect().bottomLeft().toPoint()));
}

QMenu* Composer::ShowAttachmentDrawerForTest() {
  const int visible = VisibleAttachmentCount();
  if (visible >= static_cast<int>(attachments_.size())) {
    return nullptr;
  }
  auto* menu = new QMenu(this);
  menu->setObjectName(QStringLiteral("composerAttachmentDrawer"));
  for (int i = visible; i < static_cast<int>(attachments_.size()); ++i) {
    QAction* action =
        menu->addAction(QStringLiteral("Remove %1").arg(attachments_[i].first));
    QObject::connect(action, &QAction::triggered, this,
                     [this, i]() { RemoveAttachment(i); });
  }
  return menu;
}

void Composer::RemoveAttachment(int index) {
  if (index < 0 || index >= static_cast<int>(attachments_.size())) {
    return;
  }
  attachments_.erase(attachments_.begin() + index);
  update();
}

QRectF Composer::ProviderChipRect() const {
  if (provider_button_ == nullptr || provider_button_->text().isEmpty()) {
    return QRectF();
  }
  const qreal action_bottom = CardRect().bottom() - 10;
  const QFontMetricsF metrics(theme_.UiFont(11, QFont::DemiBold));
  const qreal width = std::max<qreal>(
      54, metrics.horizontalAdvance(provider_button_->text()) + 22);
  return QRectF(VoiceRect().right() + 8, action_bottom - kSendSize + 3, width,
                20);
}

QRectF Composer::ModelChipRect() const {
  const qreal action_bottom = CardRect().bottom() - 10;
  const QRectF provider = ProviderChipRect();
  const qreal left =
      provider.isNull() ? VoiceRect().right() + 8 : provider.right() + 6;
  const QFontMetricsF metrics(theme_.UiFont(11, QFont::DemiBold));
  const qreal needed =
      std::max<qreal>(110, metrics.horizontalAdvance(model_label_) + 38);
  const qreal reasoning_width =
      std::max<qreal>(64, metrics.horizontalAdvance(reasoning_) + 24);
  const qreal right_limit = SendRect().left() - 12;
  const qreal max_width =
      std::max<qreal>(90, right_limit - left - 8 - reasoning_width);
  return QRectF(left, action_bottom - kSendSize + 3,
                std::min(needed, max_width), 20);
}

QRectF Composer::ReasoningChipRect() const {
  const QRectF model = ModelChipRect();
  const QFontMetricsF metrics(theme_.UiFont(11, QFont::DemiBold));
  const qreal width =
      std::max<qreal>(64, metrics.horizontalAdvance(reasoning_) + 24);
  return QRectF(model.right() + 8, model.top(), width, model.height());
}

bool Composer::ShowEnterHint() const {
  return SendRect().left() - ReasoningChipRect().right() >= 120;
}

void Composer::paintEvent(QPaintEvent* event) {
  Q_UNUSED(event);
  QPainter painter(this);
  painter.setRenderHint(QPainter::Antialiasing, true);

  const QRectF card = CardRect();
  DrawSoftShadow(painter, card, theme_.radius_large, 22, 10);
  FillRounded(painter, card, theme_.radius_large, theme_.surface);
  StrokeRounded(painter, card, theme_.radius_large,
                editor_focused_ ? theme_.accent : theme_.stroke,
                editor_focused_ ? 1.2 : 1.0);

  DrawCodicon(painter, AttachRect(), 0xEA7B, theme_.text_tertiary, 13);
  const QRectF voice = VoiceRect();
  if (voice_recording_) {
    painter.setPen(Qt::NoPen);
    painter.setBrush(theme_.accent);
    painter.drawEllipse(voice.adjusted(1, 3, -1, -3));
    DrawCodicon(painter, voice, 0xEC1C, QColor(QStringLiteral("#FFFFFF")), 13);
  } else {
    DrawCodicon(painter, voice, 0xEC12, theme_.text_tertiary, 13);
  }

  // Staged attachment chips: name plus a remove affordance. A chip only shows
  // when it fits the row; extra files stay attached but unlisted, and the
  // prompt still names every path.
  painter.setFont(theme_.UiFont(10, QFont::Normal));
  for (int i = 0; i < static_cast<int>(attachments_.size()); ++i) {
    const QRectF chip_rect = AttachmentChipRect(i);
    if (chip_rect.isNull()) {
      break;
    }
    FillRounded(painter, chip_rect, 9, theme_.hover);
    StrokeRounded(painter, chip_rect, 9, theme_.stroke, 1.0);
    const QPixmap thumb = AttachmentThumbnail(attachments_[i].second);
    qreal text_left = chip_rect.left() + 8;
    if (!thumb.isNull()) {
      painter.drawPixmap(
          QRectF(chip_rect.left() + 5, chip_rect.top() + 3, 14, 14).toRect(),
          thumb);
      text_left = chip_rect.left() + 23;
    }
    const QRectF text_rect(text_left, chip_rect.top(),
                           chip_rect.right() - 18 - text_left,
                           chip_rect.height());
    painter.setPen(theme_.text_secondary);
    painter.drawText(text_rect, Qt::AlignVCenter | Qt::AlignLeft,
                     QFontMetricsF(painter.font())
                         .elidedText(attachments_[i].first, Qt::ElideMiddle,
                                     static_cast<int>(text_rect.width())));
    painter.setPen(theme_.text_tertiary);
    painter.drawText(
        QRectF(chip_rect.right() - 18, chip_rect.top(), 14, chip_rect.height()),
        Qt::AlignVCenter | Qt::AlignCenter, QStringLiteral("×"));
  }

  const QRectF drawer = AttachmentDrawerRect();
  if (!drawer.isNull()) {
    FillRounded(painter, drawer, 9, theme_.hover);
    StrokeRounded(painter, drawer, 9, theme_.stroke, 1.0);
    painter.setPen(theme_.text_secondary);
    painter.drawText(
        drawer, Qt::AlignCenter,
        QStringLiteral("+%1").arg(static_cast<int>(attachments_.size()) -
                                  VisibleAttachmentCount()));
  }

  const QRectF chip = ModelChipRect();
  FillRounded(painter, chip, 10, theme_.hover);
  DrawCodicon(painter, QRectF(chip.right() - 18, chip.top(), 14, chip.height()),
              0xEAB4, theme_.text_tertiary, 9);

  const QRectF send = SendRect();
  const bool enabled = running_ || !Text().trimmed().isEmpty();
  QColor send_fill = running_ ? theme_.danger : theme_.accent;
  if (!enabled) {
    send_fill = Mix(theme_.surface, theme_.foreground, 0.10);
  } else if (send_hovered_) {
    send_fill = send_fill.darker(112);
  }
  painter.setPen(Qt::NoPen);
  painter.setBrush(send_fill);
  painter.drawEllipse(send);
  if (running_) {
    painter.setPen(Qt::NoPen);
    painter.setBrush(QColor("#FFFFFF"));
    painter.drawRoundedRect(
        QRectF(send.center().x() - 4, send.center().y() - 4, 8, 8), 2, 2);
  } else {
    DrawCodicon(painter, send, 0xEAA1,
                enabled ? QColor("#FFFFFF") : theme_.text_tertiary, 12);
  }

  painter.setFont(theme_.UiFont(10, QFont::Normal));
  painter.setPen(theme_.text_tertiary);
  if (ShowEnterHint()) {
    painter.drawText(QRectF(send.left() - 120, send.top(), 108, send.height()),
                     Qt::AlignVCenter | Qt::AlignRight,
                     QStringLiteral("enter to send"));
  }
}

void Composer::LayoutEditor() {
  const QRectF card = CardRect();
  editor_->setGeometry(
      static_cast<int>(card.left() + 14), static_cast<int>(card.top() + 12),
      std::max(1, static_cast<int>(card.width() - 28)), editor_height_);
  if (provider_button_ != nullptr) {
    const QRectF provider = ProviderChipRect();
    provider_button_->setVisible(!provider.isNull());
    if (!provider.isNull()) {
      provider_button_->setGeometry(provider.toRect());
    }
  }
  if (model_button_ != nullptr) {
    const QRectF chip = ModelChipRect();
    model_button_->setGeometry(
        QRectF(chip.left() + 1, chip.top(), chip.width() - 20, chip.height())
            .toRect());
    reasoning_button_->setGeometry(ReasoningChipRect().toRect());
  }
}

int Composer::EditorMaxHeight() const {
  // 40dvh of the window, not of the immediate parent: the composer is wrapped
  // in a host widget whose height tracks the composer itself, so measuring
  // that host would cap the field at a couple of lines.
  const QWidget* top = window();
  // A composer shown on its own (tests, previews) is its own window: its own
  // height is the field, not the viewport, so fall back to the 18rem cap.
  const int viewport = (top != nullptr && top != this) ? top->height() : 0;
  const int dynamic =
      viewport > 0 ? viewport * 2 / 5 : kEditorMaxHeight;  // 40dvh
  return std::max(kEditorHeight, std::min(kEditorMaxHeight, dynamic));
}

void Composer::UpdateEditorHeight() {
  if (editor_ == nullptr || height_syncing_) {
    return;
  }
  // Measure the wrapped document at the current editor width. The text area
  // starts one row tall and expands upward with the composer card; the action
  // row stays pinned to the bottom.
  const qreal document_height = editor_->document()->size().height();
  const int measured =
      std::max(kEditorHeight, static_cast<int>(std::ceil(document_height)) + 4);
  const int cap = EditorMaxHeight();
  const int wanted = std::min(measured, cap);
  // Past the cap the field scrolls instead of growing: without this a long
  // prompt pushed the composer past the window and its end could not be seen
  // (the editor's vertical scrollbar was forced off). Mirrors the desktop's
  // overflow-y-auto input.
  const bool scrolls = measured > cap;
  if (scrolls != editor_scrolls_) {
    editor_scrolls_ = scrolls;
    editor_->setVerticalScrollBarPolicy(scrolls ? Qt::ScrollBarAsNeeded
                                                : Qt::ScrollBarAlwaysOff);
  }
  if (wanted == editor_height_) {
    return;
  }
  editor_height_ = wanted;
  const int total = kComposerHeight + (editor_height_ - kEditorHeight);
  height_syncing_ = true;
  setFixedHeight(total);
  height_syncing_ = false;
  LayoutEditor();
  emit HeightChanged(total);
}

void Composer::ResetEditorHeight() {
  if (editor_height_ == kEditorHeight) {
    return;
  }
  editor_height_ = kEditorHeight;
  height_syncing_ = true;
  setFixedHeight(kComposerHeight);
  height_syncing_ = false;
  LayoutEditor();
  emit HeightChanged(kComposerHeight);
}

void Composer::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  LayoutEditor();
  if (!height_syncing_) {
    UpdateEditorHeight();
  }
}

QString Composer::SubmissionText() const {
  QString text = PromotePathRefs(Text().trimmed());
  if (text.isEmpty()) {
    return text;
  }
  if (!attachments_.empty()) {
    QStringList lines;
    for (const auto& attachment : attachments_) {
      lines.append(
          QStringLiteral("- %1 (%2)").arg(attachment.first, attachment.second));
    }
    text += QStringLiteral("\n\nAttached files:\n") + lines.join('\n');
  }
  return text;
}

QPixmap Composer::AttachmentThumbnail(const QString& path) {
  if (attachment_thumbnails_.contains(path)) {
    return attachment_thumbnails_.value(path);
  }
  QImageReader reader(path);
  reader.setAutoTransform(true);
  QSize size = reader.size();
  QPixmap thumb;
  if (size.isValid() && !size.isEmpty()) {
    size.scale(28, 28, Qt::KeepAspectRatio);
    reader.setScaledSize(size);
    const QImage image = reader.read();
    if (!image.isNull()) {
      thumb = QPixmap::fromImage(image);
    }
  }
  attachment_thumbnails_.insert(path, thumb);
  return thumb;
}

void Composer::Submit() {
  const QString text = SubmissionText();
  if (text.isEmpty()) {
    return;
  }
  emit Submitted(text);
  attachments_.clear();
  attachment_thumbnails_.clear();
  history_cursor_ = -1;
  history_draft_.clear();
  ResetEditorHeight();
  update();
}

bool Composer::SlashMenuVisible() const {
  return slash_menu_ != nullptr && slash_menu_->isVisible();
}

QStringList Composer::SlashMenuEntries() const {
  QStringList entries;
  if (slash_menu_ == nullptr) {
    return entries;
  }
  for (int i = 0; i < slash_menu_->count(); ++i) {
    entries.append(slash_menu_->item(i)->text());
  }
  return entries;
}

void Composer::HideSlashMenu() {
  if (slash_menu_ != nullptr && slash_menu_->isVisible()) {
    slash_menu_->hide();
  }
}

void Composer::UpdateSlashMenu() {
  if (slash_menu_ == nullptr) {
    return;
  }
  // Ask the first block instead of flattening the whole editor on every
  // keystroke: toPlainText() allocates a copy of the entire draft, and this
  // runs from textChanged() while typing. The caret divides the query from an
  // existing draft, so "/" in front of a paragraph still completes.
  const SlashPrefix input =
      SlashPrefixAtCursor(editor_->document(), editor_->textCursor());
  if (!input.valid) {
    HideSlashMenu();
    return;
  }
  const auto matches = MatchSlashCommands(slash_commands_, input.text);
  if (matches.empty()) {
    HideSlashMenu();
    return;
  }
  slash_menu_->clear();
  for (const SlashCommand* command : matches) {
    const QString label = command->takes_args
                              ? QStringLiteral("%1 %2    %3")
                                    .arg(command->name, command->argument_hint,
                                         command->description)
                              : QStringLiteral("%1    %2")
                                    .arg(command->name, command->description);
    auto* item = new QListWidgetItem(label, slash_menu_);
    item->setData(Qt::UserRole, command->name);
  }
  slash_menu_->setCurrentRow(0);
  const QRectF card = CardRect();
  const int width = std::min<int>(440, std::max<int>(240, card.width()));
  const int height = std::min<int>(8, slash_menu_->count()) * 28 + 10;
  slash_menu_->resize(width, height);
  const QPoint anchor =
      mapToGlobal(QPoint(static_cast<int>(card.left()),
                         static_cast<int>(card.top()) - height - 6));
  slash_menu_->move(anchor);
  slash_menu_->show();
  slash_menu_->viewport()->setAutoFillBackground(true);
}

void Composer::AcceptSlashCommand() {
  if (slash_menu_ == nullptr) {
    return;
  }
  QListWidgetItem* item = slash_menu_->currentItem();
  if (item == nullptr) {
    return;
  }
  const SlashPrefix input =
      SlashPrefixAtCursor(editor_->document(), editor_->textCursor());
  if (!input.valid) {
    HideSlashMenu();
    return;
  }
  const QString name = item->data(Qt::UserRole).toString();
  // Resolve against the active catalog (the gateway's list): commands the
  // built-in table does not know, like /steer, still take arguments.
  bool takes_args = false;
  const SlashCommand* builtin = FindSlashCommand(name);
  if (builtin != nullptr) {
    takes_args = builtin->takes_args;
  }
  for (const SlashCommand& candidate : slash_commands_) {
    if (candidate.name.compare(name, Qt::CaseInsensitive) == 0) {
      // Gateway catalog rows do not carry argument metadata, but most accept
      // one ("/steer <text>", "/profile [name]"), so completion offers a space.
      takes_args = true;
      break;
    }
  }
  // Keep whatever the user had already typed after the caret. A command that
  // must sit in front of that text needs one separator, even when it takes no
  // arguments; otherwise "/new" and the draft would fuse into one token.
  QString suffix = Text().mid(input.cursor_position);
  const bool has_suffix = !suffix.isEmpty();
  const QString completed =
      (takes_args || has_suffix) ? name + QLatin1Char(' ') : name;
  while (suffix.startsWith(QLatin1Char(' ')) ||
         suffix.startsWith(QLatin1Char('\t'))) {
    suffix.remove(0, 1);
  }
  SetText(completed + suffix);
  QTextCursor caret = editor_->textCursor();
  caret.setPosition(completed.size());
  editor_->setTextCursor(caret);
  // Completing a slash command is a user edit even though the text was set
  // programmatically; keep the crash draft in sync with what is on screen.
  emit DraftChanged(Text());
  HideSlashMenu();
  FocusEditor();
}

std::vector<ClickTarget> Composer::ClickTargets() const {
  std::vector<ClickTarget> targets;
  targets.push_back({QStringLiteral("composer:attach"), AttachRect(), true});
  targets.push_back({QStringLiteral("composer:voice"), VoiceRect(), true});
  targets.push_back({QStringLiteral("composer:send"), SendRect()});
  for (int i = 0; i < static_cast<int>(attachments_.size()); ++i) {
    const QRectF rect = AttachmentChipRect(i);
    if (rect.isNull()) {
      break;
    }
    targets.push_back({QStringLiteral("composer:attachment:%1").arg(i), rect});
  }
  const QRectF drawer = AttachmentDrawerRect();
  if (!drawer.isNull()) {
    targets.push_back({QStringLiteral("composer:attachment-drawer"), drawer});
  }
  return targets;
}

void Composer::AddAttachment(const QString& name, const QString& path) {
  for (const auto& attachment : attachments_) {
    if (attachment.second == path) {
      return;
    }
  }
  attachments_.emplace_back(name, path);
  update();
}

void Composer::SetLargePasteThreshold(int characters) {
  large_paste_threshold_ = std::max(0, characters);
}

bool Composer::AttachLargePaste(const QString& pasted) {
  if (large_paste_threshold_ <= 0) {
    return false;
  }
  const QString text = pasted.trimmed();
  if (text.size() <= large_paste_threshold_) {
    return false;
  }
  const QString path =
      QDir::tempPath() +
      QStringLiteral("/hermes-paste-%1.txt")
          .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
  QSaveFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    return false;
  }
  const QByteArray bytes = text.toUtf8();
  if (file.write(bytes) != bytes.size() || !file.commit()) {
    return false;
  }
  // The desktop's chip label for a converted paste; the file rides the normal
  // attachment pipeline (file.attach on send), so the model reads it as a file.
  AddAttachment(
      QStringLiteral("Pasted content (%1)").arg(PasteSizeLabel(bytes.size())),
      path);
  return true;
}

QStringList Composer::AttachmentPaths() const {
  QStringList paths;
  for (const auto& attachment : attachments_) {
    paths.append(attachment.second);
  }
  return paths;
}

void Composer::mousePressEvent(QMouseEvent* event) {
  if (event->button() == Qt::LeftButton && !AttachmentDrawerRect().isNull() &&
      AttachmentDrawerRect().contains(event->position())) {
    ShowAttachmentDrawer();
    event->accept();
    return;
  }
  if (event->button() == Qt::LeftButton) {
    for (int i = 0; i < static_cast<int>(attachments_.size()); ++i) {
      const QRectF chip = AttachmentChipRect(i);
      if (!chip.isNull() && chip.contains(event->position())) {
        RemoveAttachment(i);
        event->accept();
        return;
      }
    }
  }
  if (event->button() == Qt::LeftButton &&
      AttachRect().contains(event->position())) {
    emit AttachRequested();
    event->accept();
    return;
  }
  if (event->button() == Qt::LeftButton &&
      VoiceRect().contains(event->position())) {
    emit VoiceToggleRequested();
    event->accept();
    return;
  }
  if (event->button() == Qt::LeftButton &&
      SendRect().contains(event->position())) {
    if (running_) {
      if (on_stop) {
        on_stop();
      }
      return;
    }
    if (!Text().trimmed().isEmpty()) {
      Submit();
      return;
    }
  }
  QWidget::mousePressEvent(event);
}

void Composer::mouseMoveEvent(QMouseEvent* event) {
  const bool hovered = SendRect().contains(event->position());
  if (hovered != send_hovered_) {
    send_hovered_ = hovered;
    setCursor(hovered ? Qt::PointingHandCursor : Qt::ArrowCursor);
    update();
  }
  QWidget::mouseMoveEvent(event);
}

void Composer::leaveEvent(QEvent* event) {
  send_hovered_ = false;
  update();
  QWidget::leaveEvent(event);
}

void Composer::dragEnterEvent(QDragEnterEvent* event) {
  if (event->mimeData() != nullptr && event->mimeData()->hasUrls()) {
    event->acceptProposedAction();
    return;
  }
  QWidget::dragEnterEvent(event);
}

void Composer::dropEvent(QDropEvent* event) {
  if (event->mimeData() == nullptr || !event->mimeData()->hasUrls()) {
    QWidget::dropEvent(event);
    return;
  }
  QStringList paths;
  for (const QUrl& url : event->mimeData()->urls()) {
    if (url.isLocalFile()) {
      paths.append(url.toLocalFile());
    }
  }
  if (!paths.isEmpty()) {
    emit FilesDropped(paths);
    event->acceptProposedAction();
    return;
  }
  QWidget::dropEvent(event);
}

bool Composer::eventFilter(QObject* watched, QEvent* event) {
  if (watched == editor_) {
    if (event->type() == QEvent::KeyPress) {
      auto* key_event = static_cast<QKeyEvent*>(event);
      if (MentionMenuVisible() && mention_menu_->count() > 0) {
        switch (key_event->key()) {
          case Qt::Key_Down: {
            const int next =
                (mention_menu_->currentRow() + 1) % mention_menu_->count();
            mention_menu_->setCurrentRow(next);
            return true;
          }
          case Qt::Key_Up: {
            const int previous =
                (mention_menu_->currentRow() - 1 + mention_menu_->count()) %
                mention_menu_->count();
            mention_menu_->setCurrentRow(previous);
            return true;
          }
          case Qt::Key_Tab:
          case Qt::Key_Return:
          case Qt::Key_Enter: {
            AcceptMention();
            return true;
          }
          case Qt::Key_Escape: {
            HideMentionMenu();
            return true;
          }
          default:
            break;
        }
      }
      const bool menu_open = SlashMenuVisible() && slash_menu_->count() > 0;
      if (menu_open) {
        switch (key_event->key()) {
          case Qt::Key_Down: {
            const int next =
                (slash_menu_->currentRow() + 1) % slash_menu_->count();
            slash_menu_->setCurrentRow(next);
            return true;
          }
          case Qt::Key_Up: {
            const int previous =
                (slash_menu_->currentRow() - 1 + slash_menu_->count()) %
                slash_menu_->count();
            slash_menu_->setCurrentRow(previous);
            return true;
          }
          case Qt::Key_Tab: {
            AcceptSlashCommand();
            return true;
          }
          case Qt::Key_Escape: {
            HideSlashMenu();
            return true;
          }
          case Qt::Key_Return:
          case Qt::Key_Enter: {
            // Enter completes an unfinished command, but submits when the
            // typed text already is the command (so "/new<Enter>" runs).
            const QString typed = Text().trimmed();
            const QString selected =
                slash_menu_->currentItem() == nullptr
                    ? QString()
                    : slash_menu_->currentItem()->data(Qt::UserRole).toString();
            if (typed.compare(selected, Qt::CaseInsensitive) != 0) {
              AcceptSlashCommand();
              return true;
            }
            break;
          }
          default:
            break;
        }
      }
      const Qt::KeyboardModifiers key_modifiers = key_event->modifiers();
      const bool paste_candidate =
          (key_event->key() == Qt::Key_V &&
           (key_modifiers &
            (Qt::ControlModifier | Qt::MetaModifier | Qt::AltModifier)) != 0) ||
          (key_event->key() == Qt::Key_Insert &&
           (key_modifiers & Qt::ShiftModifier) != 0);
      if (paste_candidate && key_event->matches(QKeySequence::Paste)) {
        const QImage image = QGuiApplication::clipboard()->image();
        if (!image.isNull()) {
          const QString path =
              QDir::tempPath() +
              QStringLiteral("/hermes-paste-%1.png")
                  .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
          if (image.save(path, "PNG")) {
            emit FilesDropped({path});
            return true;
          }
        }
      }
      if ((key_event->key() == Qt::Key_Return ||
           key_event->key() == Qt::Key_Enter) &&
          (key_event->modifiers() & Qt::ShiftModifier) == 0) {
        // Plain Enter always submits. While a turn is running the gateway
        // applies its busy-input policy (interrupt/redirect/queue); the client
        // must not invent a local block that makes the user choose /steer,
        // /queue or /bg first. Those commands remain explicit alternatives.
        Submit();
        return true;
      }
      // Some external keyboards report arrow keys with KeypadModifier. That
      // is still a plain Up/Down for history, not a shortcut chord.
      const Qt::KeyboardModifiers history_modifiers =
          key_event->modifiers() & ~Qt::KeypadModifier;
      if (history_modifiers == Qt::NoModifier &&
          (key_event->key() == Qt::Key_Up ||
           key_event->key() == Qt::Key_Down) &&
          !history_.isEmpty()) {
        const QTextCursor cursor = editor_->textCursor();
        // Up belongs to the start of the prompt. The one exception is an
        // unedited history entry whose caret is still at its end, which is how
        // repeated Up advances to older entries. Moving the caret into the
        // middle re-enables normal cursor movement instead of history.
        const bool untouched_history =
            history_cursor_ >= 0 && history_cursor_ < history_.size() &&
            cursor.atEnd() && Text() == history_.at(history_cursor_);
        if (!cursor.hasSelection() && key_event->key() == Qt::Key_Up &&
            (cursor.position() == 0 || untouched_history)) {
          if (history_cursor_ < 0) {
            // Keep whatever the user was composing before entering history.
            history_draft_ = Text();
            history_cursor_ = 0;
          } else if (history_cursor_ < history_.size() - 1) {
            ++history_cursor_;
          } else {
            return true;
          }
          SetText(history_.at(history_cursor_));
          editor_->moveCursor(QTextCursor::End);
          return true;
        }
        if (!cursor.hasSelection() && key_event->key() == Qt::Key_Down &&
            history_cursor_ >= 0 && cursor.atEnd()) {
          if (history_cursor_ > 0) {
            --history_cursor_;
            SetText(history_.at(history_cursor_));
          } else {
            history_cursor_ = -1;
            SetText(history_draft_);
            history_draft_.clear();
          }
          editor_->moveCursor(QTextCursor::End);
          return true;
        }
      }
    } else if (event->type() == QEvent::FocusIn) {
      editor_focused_ = true;
      update();
    } else if (event->type() == QEvent::FocusOut) {
      editor_focused_ = false;
      update();
    }
  }
  return QWidget::eventFilter(watched, event);
}

}  // namespace hermes::ui
