#include "downstream-keyer.hpp"
#include "preview-renderer.hpp"
#include <obs.hpp>

#include <QCheckBox>
#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QThread>
#include <QToolBar>
#include <QToolTip>
#include <QVBoxLayout>
#include <obs-frontend-api.h>

#include "obs-module.h"

#define QT_UTF8(str) QString::fromUtf8(str)
#define QT_TO_UTF8(str) str.toUtf8().constData()

extern obs_websocket_vendor vendor;

DownstreamKeyer::DownstreamKeyer(int channel, QString name, obs_view_t *v, obs_canvas_t *c, get_transitions_callback_t gt,
				 void *gtd)
	: outputChannel(channel),
	  transition(nullptr),
	  showTransition(nullptr),
	  hideTransition(nullptr),
	  overrideTransition(nullptr),
	  transitionDuration(300),
	  showTransitionDuration(300),
	  hideTransitionDuration(300),
	  overrideTransitionDuration(300),
	  hideAfter(0),
	  view(v),
	  canvas(c),
	  get_transitions(gt),
	  get_transitions_data(gtd)
{
	setObjectName(name);
	auto layout = new QVBoxLayout(this);
	layout->setSpacing(0);
	layout->setContentsMargins(0, 0, 0, 0);

	scenesList = new QListWidget(this);
	scenesList->setObjectName(QStringLiteral("scenes"));
	QSizePolicy sizePolicy6(QSizePolicy::Preferred, QSizePolicy::Expanding);
	sizePolicy6.setHorizontalStretch(0);
	sizePolicy6.setVerticalStretch(0);
	sizePolicy6.setHeightForWidth(scenesList->sizePolicy().hasHeightForWidth());
	scenesList->setSizePolicy(sizePolicy6);
	scenesList->setContextMenuPolicy(Qt::CustomContextMenu);
	scenesList->setFrameShape(QFrame::NoFrame);
	scenesList->setFrameShadow(QFrame::Plain);
	scenesList->setProperty("showDropIndicator", QVariant(true));
	scenesList->setDragEnabled(true);
	scenesList->setDragDropMode(QAbstractItemView::InternalMove);
	scenesList->setDefaultDropAction(Qt::TargetMoveAction);
	connect(scenesList, SIGNAL(itemSelectionChanged()), this, SLOT(on_scenesList_itemSelectionChanged()));
	connect(scenesList, &QListWidget::itemClicked, this, [this](QListWidgetItem *) {
		if (IsPreviewBeforeTakeActive())
			preview_selected_source();
	});

	layout->addWidget(scenesList);
	programStatus = new QLabel(this);
	programStatus->setTextFormat(Qt::PlainText);
	programStatus->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
	layout->addWidget(programStatus);
	countdown.setSingleShot(true);
	connect(&countdown, &QTimer::timeout, this, &DownstreamKeyer::UpdateProgramStatus);

	scenesToolbar = new QToolBar(this);
	scenesToolbar->setObjectName(QStringLiteral("scenesToolbar"));
	scenesToolbar->setIconSize(QSize(16, 16));
	scenesToolbar->setFloatable(false);

	auto actionAddScene = new QAction(this);
	actionAddScene->setObjectName(QStringLiteral("actionAddScene"));
	actionAddScene->setProperty("themeID", "addIconSmall");
	actionAddScene->setProperty("class", "icon-plus");
	actionAddScene->setText(QT_UTF8(obs_module_text("Add")));
	connect(actionAddScene, SIGNAL(triggered()), this, SLOT(on_actionAddScene_triggered()));
	scenesToolbar->addAction(actionAddScene);

	auto actionRemoveScene = new QAction(this);
	actionRemoveScene->setObjectName(QStringLiteral("actionRemoveScene"));
	actionRemoveScene->setShortcutContext(Qt::WidgetWithChildrenShortcut);
	actionRemoveScene->setProperty("themeID", "removeIconSmall");
	actionRemoveScene->setProperty("class", "icon-minus");
	actionRemoveScene->setText(QT_UTF8(obs_module_text("Remove")));
	connect(actionRemoveScene, SIGNAL(triggered()), this, SLOT(on_actionRemoveScene_triggered()));
	scenesToolbar->addAction(actionRemoveScene);

	scenesToolbar->addSeparator();

	auto actionSceneUp = new QAction(this);
	actionSceneUp->setObjectName(QStringLiteral("actionSceneUp"));
	actionSceneUp->setProperty("themeID", "upArrowIconSmall");
	actionSceneUp->setProperty("class", "icon-up");
	actionSceneUp->setText(QT_UTF8(obs_module_text("MoveUp")));
	connect(actionSceneUp, SIGNAL(triggered()), this, SLOT(on_actionSceneUp_triggered()));
	scenesToolbar->addAction(actionSceneUp);

	auto actionSceneDown = new QAction(this);
	actionSceneDown->setObjectName(QStringLiteral("actionSceneDown"));
	actionSceneDown->setProperty("themeID", "downArrowIconSmall");
	actionSceneDown->setProperty("class", "icon-down");
	actionSceneDown->setText(QT_UTF8(obs_module_text("MoveDown")));
	connect(actionSceneDown, SIGNAL(triggered()), this, SLOT(on_actionSceneDown_triggered()));
	scenesToolbar->addAction(actionSceneDown);

	scenesToolbar->addSeparator();

	auto actionSceneNull = new QAction(this);
	actionSceneNull->setObjectName(QStringLiteral("actionSceneNull"));
	actionSceneNull->setProperty("themeID", "pauseIconSmall");
	actionSceneNull->setProperty("class", "icon-media-pause");
	actionSceneNull->setText(QT_UTF8(obs_module_text("None")));
	connect(actionSceneNull, SIGNAL(triggered()), this, SLOT(on_actionSceneNull_triggered()));
	scenesToolbar->addAction(actionSceneNull);

	scenesToolbar->addSeparator();

	tie = new LockedCheckBox(this);
	tie->setObjectName(QStringLiteral("tie"));
	tie->setToolTip(QT_UTF8(obs_module_text("Tie")));
	scenesToolbar->addWidget(tie);

	// Themes need the QAction dynamic properties
	for (QAction *x : scenesToolbar->actions()) {
		QWidget *temp = scenesToolbar->widgetForAction(x);
		if (!temp)
			continue;

		for (QByteArray &y : x->dynamicPropertyNames()) {
			temp->setProperty(y, x->property(y));
		}
	}

	layout->addWidget(scenesToolbar);

	auto previewLayout = new QHBoxLayout();
	previewLayout->setContentsMargins(0, 2, 0, 2);
	previewLayout->setSpacing(2);

	previewBeforeTake = new QCheckBox(QT_UTF8(obs_module_text("PreviewBeforeTake")), this);
	previewBeforeTake->setObjectName(QStringLiteral("previewBeforeTake"));
	previewBeforeTake->setToolTip(QT_UTF8(obs_module_text("PreviewBeforeTakeTooltip")));
	layout->addWidget(previewBeforeTake);

	takeButton = new QToolButton(this);
	takeButton->setObjectName(QStringLiteral("takeToDSK"));
	takeButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	takeButton->setText(QT_UTF8(obs_module_text("TakeToDSK")));
	previewLayout->addWidget(takeButton);
	removeFromProgramButton = new QToolButton(this);
	removeFromProgramButton->setObjectName(QStringLiteral("removeDskFromProgram"));
	removeFromProgramButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
	removeFromProgramButton->setText(QT_UTF8(obs_module_text("RemoveDskFromProgram")));
	removeFromProgramButton->setToolTip(QT_UTF8(obs_module_text("RemoveDskFromProgramTooltip")));
	previewLayout->addWidget(removeFromProgramButton);
	takeButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	removeFromProgramButton->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
	scenesList->setTextElideMode(Qt::ElideRight);

	layout->addLayout(previewLayout);

	connect(previewBeforeTake, &QCheckBox::toggled, this, [this](bool) {
		UpdatePreviewControls();
	});
	connect(tie, &QCheckBox::toggled, this, [this](bool enabled) {
		if (enabled)
			previewBeforeTake->setChecked(false);
		UpdatePreviewControls();
	});
	connect(takeButton, &QToolButton::clicked, this, &DownstreamKeyer::on_take_button_clicked);
	connect(removeFromProgramButton, &QToolButton::clicked, this, &DownstreamKeyer::ProgramOff);
	UpdatePreviewControls();

	const auto sh = obs_get_signal_handler();
	signal_handler_connect(sh, "source_rename", source_rename, this);
	signal_handler_connect(sh, "source_remove", source_remove, this);

	setLayout(layout);
	QString disableDskHotkeyName = QT_UTF8(obs_module_text("DisableDSK"));
	disableDskHotkeyName += " ";
	disableDskHotkeyName += name;

	null_hotkey_id =
		obs_hotkey_register_frontend(QT_TO_UTF8(disableDskHotkeyName), QT_TO_UTF8(disableDskHotkeyName), null_hotkey, this);
	QString enableTieHotkeyName = QT_UTF8(obs_module_text("EnableTie"));
	enableTieHotkeyName += " ";
	enableTieHotkeyName += name;
	QString disableTieHotkeyName = QT_UTF8(obs_module_text("DisableTie"));
	disableTieHotkeyName += " ";
	disableTieHotkeyName += name;

	tie_hotkey_id = obs_hotkey_pair_register_frontend(QT_TO_UTF8(enableTieHotkeyName), QT_TO_UTF8(enableTieHotkeyName),
							  QT_TO_UTF8(disableTieHotkeyName), QT_TO_UTF8(disableTieHotkeyName),
							  enable_tie_hotkey, disable_tie_hotkey, this, this);

	connect(&hideTimer, &QTimer::timeout, this, [this]() {
		hideTimer.stop();
		appliedSceneName.clear();
		if (!IsPreviewBeforeTakeActive()) {
			QSignalBlocker blocker(scenesList);
			for (int i = 0; i < scenesList->count(); i++) {
				auto item = scenesList->item(i);
				if (item)
					item->setSelected(false);
			}
			scenesList->setCurrentRow(-1);
		}
		apply_source(nullptr);
		preview_selected_source();
	});
}

DownstreamKeyer::~DownstreamKeyer()
{
	DskPreview::Set(this, outputChannel, nullptr);
	hideTimer.stop();
	if (view) {
		//obs_view_set_source(view, outputChannel, nullptr);
	} else if (canvas) {
		//obs_canvas_set_channel(canvas, outputChannel, nullptr);
	} else {
		obs_set_output_source(outputChannel, nullptr);
	}
	obs_hotkey_unregister(null_hotkey_id);
	obs_hotkey_pair_unregister(tie_hotkey_id);

	if (transition) {
		obs_transition_clear(transition);
		obs_source_release(transition);
		transition = nullptr;
	}
	if (showTransition) {
		obs_transition_clear(showTransition);
		obs_source_release(showTransition);
		showTransition = nullptr;
	}
	if (hideTransition) {
		obs_transition_clear(hideTransition);
		obs_source_release(hideTransition);
		hideTransition = nullptr;
	}
	if (overrideTransition) {
		obs_transition_clear(overrideTransition);
		obs_source_release(overrideTransition);
		overrideTransition = nullptr;
	}
	const auto sh = obs_get_signal_handler();
	signal_handler_disconnect(sh, "source_rename", source_rename, this);
	signal_handler_disconnect(sh, "source_remove", source_remove, this);
	{
		QSignalBlocker blocker(scenesList);
		while (scenesList->count()) {
			const auto item = scenesList->item(0);
			scenesList->removeItemWidget(item);
			obs_hotkey_pair_unregister(item->data(Qt::UserRole).toUInt());
			delete item;
		}
	}
	delete scenesList;
	delete scenesToolbar;
}

void DownstreamKeyer::on_actionAddScene_triggered()
{
	obs_source_t *scene = nullptr;
	if (view) {
		obs_source_t *source = obs_view_get_source(view, 0);
		while (source && obs_source_get_type(source) == OBS_SOURCE_TYPE_TRANSITION) {
			obs_source_t *ts = obs_transition_get_active_source(source);
			if (ts) {
				obs_source_release(source);
				source = ts;
			} else {
				break;
			}
		}
		if (source && obs_source_is_scene(source)) {
			scene = source;
		} else {
			obs_source_release(source);
		}
	} else if (canvas) {
		obs_source_t *source = obs_canvas_get_channel(canvas, 0);
		while (source && obs_source_get_type(source) == OBS_SOURCE_TYPE_TRANSITION) {
			obs_source_t *ts = obs_transition_get_active_source(source);
			if (ts) {
				obs_source_release(source);
				source = ts;
			} else {
				break;
			}
		}
		if (source && obs_source_is_scene(source)) {
			scene = source;
		} else {
			obs_source_release(source);
		}
	} else {
		scene = obs_frontend_preview_program_mode_active() ? obs_frontend_get_current_preview_scene()
								   : obs_frontend_get_current_scene();
	}
	if (!scene)
		return;
	auto sceneName = QT_UTF8(obs_source_get_name(scene));
	if (scenesList->findItems(sceneName, Qt::MatchFixedString).count() == 0) {
		const auto currentRow = scenesList->currentRow();
		add_scene(sceneName, scene, currentRow);
	}

	obs_source_release(scene);
}

void DownstreamKeyer::on_actionRemoveScene_triggered()
{
	auto item = scenesList->currentItem();
	if (!item)
		return;
	if (!appliedSceneName.isEmpty() && item->text() == appliedSceneName) {
		QToolTip::showText(scenesList->mapToGlobal(scenesList->visualItemRect(item).center()),
				   QStringLiteral("송출 중인 키입니다. Off 후 삭제하세요."), scenesList);
		return;
	}
	{
		QSignalBlocker guard(scenesList);
		obs_hotkey_pair_unregister(item->data(Qt::UserRole).toUInt());
		delete item;
		scenesList->clearSelection();
		scenesList->setCurrentRow(-1);
	}
	preview_selected_source();
}

void DownstreamKeyer::on_actionSceneUp_triggered()
{
	ChangeSceneIndex(true, -1, 0);
}

void DownstreamKeyer::on_actionSceneDown_triggered()
{
	ChangeSceneIndex(true, 1, scenesList->count() - 1);
}

void DownstreamKeyer::on_actionSceneNull_triggered()
{
	{
		QSignalBlocker blocker(scenesList);
		for (int i = 0; i < scenesList->count(); i++) {
			auto item = scenesList->item(i);
			if (item)
				item->setSelected(false);
		}
		scenesList->setCurrentRow(-1);
	}
	if (IsPreviewBeforeTakeActive()) {
		preview_selected_source();
	} else if (!tie->isChecked()) {
		appliedSceneName.clear();
		apply_source(nullptr);
	}
}

void DownstreamKeyer::on_actionDisableDSK_triggered()
{
	if (IsPreviewBeforeTakeActive()) {
		on_actionSceneNull_triggered();
		return;
	}
	{
		QSignalBlocker blocker(scenesList);
		for (int i = 0; i < scenesList->count(); i++) {
			auto item = scenesList->item(i);
			if (item)
				item->setSelected(false);
		}
		scenesList->setCurrentRow(-1);
	}
	appliedSceneName.clear();
	apply_source(nullptr);
}

void DownstreamKeyer::apply_source(obs_source_t *const newSource)
{
	hideTimer.stop();
	if (newSource && hideAfter > 0) {
		hideTimer.setInterval(hideAfter);
		hideTimer.start();
	}
	UpdateProgramStatus();
	obs_source_t *prevSource = view     ? obs_view_get_source(view, outputChannel)
				   : canvas ? obs_canvas_get_channel(canvas, outputChannel)
					    : obs_get_output_source(outputChannel);
	obs_source_t *prevTransition = nullptr;
	if (prevSource && obs_source_get_type(prevSource) == OBS_SOURCE_TYPE_TRANSITION) {
		prevTransition = prevSource;
		prevSource = obs_transition_get_active_source(prevSource);
	}
	obs_source_t *newTransition = nullptr;
	uint32_t newTransitionDuration = transitionDuration;
	if (prevSource == newSource) {
	} else if (!prevSource && newSource && showTransition) {
		newTransition = showTransition;
		newTransitionDuration = showTransitionDuration;
	} else if (prevSource && !newSource && hideTransition) {
		newTransition = hideTransition;
		newTransitionDuration = hideTransitionDuration;
	} else {
		auto ph = obs_get_proc_handler();
		calldata_t cd = {0};
		calldata_set_string(&cd, "from_scene", obs_source_get_name(prevSource));
		calldata_set_string(&cd, "to_scene", obs_source_get_name(newSource));
		if (proc_handler_call(ph, "get_transition_table_transition", &cd)) {
			const char *p = calldata_string(&cd, "transition");
			SetTransition(p ? p : "", transitionType::override);
			SetTransitionDuration(calldata_int(&cd, "duration"), transitionType::override);
		} else {
			SetTransition("", transitionType::override);
		}
		calldata_free(&cd);
		if (overrideTransition) {
			newTransition = overrideTransition;
			newTransitionDuration = overrideTransitionDuration;
		} else if (transition)
			newTransition = transition;
	}
	if (prevSource == newSource) {
		//skip if nothing changed
	} else {
		if (!newTransition) {
			if (view) {
				obs_view_set_source(view, outputChannel, newSource);
			} else if (canvas) {
				obs_canvas_set_channel(canvas, outputChannel, newSource);
			} else {
				obs_set_output_source(outputChannel, newSource);
			}
		} else {
			/* Keep the live child attached across a fade-out. Replacing the
             * transition can deactivate asynchronous images and media. */
            if (!newSource && prevTransition &&
                strcmp(obs_source_get_id(prevTransition), "fade_transition") == 0 &&
                strcmp(obs_source_get_id(newTransition), "fade_transition") == 0)
                newTransition = prevTransition;
            if (newTransition != prevTransition)
                obs_transition_set(newTransition, prevSource);

			if (!obs_transition_start(newTransition, OBS_TRANSITION_MODE_AUTO, newTransitionDuration, newSource))
                obs_transition_set(newTransition, newSource);

			if (prevTransition != newTransition) {
				if (view) {
					obs_view_set_source(view, outputChannel, newTransition);
				} else if (canvas) {
					obs_canvas_set_channel(canvas, outputChannel, newTransition);
				} else {
					obs_set_output_source(outputChannel, newTransition);
				}
			}
		}
		if (vendor) {
			const auto data = obs_data_create();
			obs_data_set_string(data, "dsk_name", QT_TO_UTF8(objectName()));
			obs_data_set_int(data, "dsk_channel", outputChannel);
			obs_data_set_string(data, "new_scene", newSource ? obs_source_get_name(newSource) : "");
			obs_data_set_string(data, "old_scene", prevSource ? obs_source_get_name(prevSource) : "");
			obs_websocket_vendor_emit_event(vendor, "dsk_scene_changed", data);
			obs_data_release(data);
		}
	}

	obs_source_release(prevSource);
	obs_source_release(prevTransition);
}

void DownstreamKeyer::apply_selected_source()
{
	const auto l = scenesList->selectedItems();
	const QString selectedName = l.count() ? l.value(0)->text() : QString();
	const auto newSource = !selectedName.isEmpty()
				       ? (canvas ? obs_canvas_get_source_by_name(canvas, QT_TO_UTF8(selectedName))
						 : obs_get_source_by_name(QT_TO_UTF8(selectedName)))
				       : nullptr;
	if (!newSource && !selectedName.isEmpty() && IsPreviewBeforeTakeActive())
		return;
	appliedSceneName = newSource ? selectedName : QString();

	apply_source(newSource);
	obs_source_release(newSource);
}

void DownstreamKeyer::apply_committed_source()
{
	const auto newSource = !appliedSceneName.isEmpty()
				       ? (canvas ? obs_canvas_get_source_by_name(canvas, QT_TO_UTF8(appliedSceneName))
						 : obs_get_source_by_name(QT_TO_UTF8(appliedSceneName)))
				       : nullptr;
	if (!newSource)
		appliedSceneName.clear();

	apply_source(newSource);
	obs_source_release(newSource);
}

void DownstreamKeyer::preview_selected_source()
{
	const bool active = IsPreviewBeforeTakeActive();
	const QString selected = active ? GetScene() : QString();
	OBSSourceAutoRelease source = selected.isEmpty() ? nullptr : obs_get_source_by_name(QT_TO_UTF8(selected));
	DskPreview::Set(this, outputChannel, source);
	UpdateProgramStatus();
	previewBeforeTake->setStyleSheet(active ? QStringLiteral("color:#59d789;") : QString());
	takeButton->setEnabled(active && source && selected != appliedSceneName);
	removeFromProgramButton->setEnabled(active && !appliedSceneName.isEmpty());
}

void DownstreamKeyer::UpdateProgramStatus()
{
	countdown.stop();
	QString prefix = QStringLiteral("PGM ");
	const int ms = hideTimer.remainingTime();
	if (ms > 0 && !appliedSceneName.isEmpty()) {
		prefix += QString::number(1 + (ms - 1) / 1000) + QStringLiteral("s · ");
		countdown.start(qMax(50, 1 + (ms - 1) % 1000));
	}
	programStatus->setText(prefix + (appliedSceneName.isEmpty() ? QStringLiteral("OFF") : appliedSceneName));
	programStatus->setToolTip(programStatus->text().toHtmlEscaped());
	programStatus->setStyleSheet(appliedSceneName.isEmpty() ? QString() : QStringLiteral("color:#ff6969; font-weight:bold;"));
}

void DownstreamKeyer::ProgramOff()
{
	if (appliedSceneName.isEmpty())
		return;
	appliedSceneName.clear();
	apply_source(nullptr);
	if (!IsPreviewBeforeTakeActive() && !tie->isChecked())
		SyncSelectionToAppliedScene();
	preview_selected_source();
}

void DownstreamKeyer::on_take_button_clicked()
{
	const auto selected = GetScene();
	if (!IsPreviewBeforeTakeActive() || selected.isEmpty() || selected == appliedSceneName)
		return;
	apply_selected_source();
	preview_selected_source();
}

bool DownstreamKeyer::IsPreviewBeforeTakeActive() const
{
	return DskPreview::IsAvailable() && !view && !canvas && !tie->isChecked() && previewBeforeTake->isChecked() &&
	       obs_frontend_preview_program_mode_active();
}

void DownstreamKeyer::SyncSelectionToAppliedScene()
{
	QSignalBlocker blocker(scenesList);
	int matchedRow = -1;
	for (int i = 0; i < scenesList->count(); i++) {
		auto item = scenesList->item(i);
		if (!item)
			continue;
		const bool match = !appliedSceneName.isEmpty() && item->text() == appliedSceneName;
		item->setSelected(match);
		if (match)
			matchedRow = i;
	}
	scenesList->setCurrentRow(matchedRow);
}

void DownstreamKeyer::UpdatePreviewControls()
{
	const bool supported = DskPreview::IsAvailable() && !view && !canvas;
	previewBeforeTake->setToolTip(QT_UTF8(obs_module_text(supported || view || canvas ? "PreviewBeforeTakeTooltip"
									       : "DskPreviewRequiresBuild")));
	const bool studioMode = obs_frontend_preview_program_mode_active();
	previewBeforeTake->setEnabled(supported && !tie->isChecked() && (studioMode || previewBeforeTake->isChecked()));
	const bool active = IsPreviewBeforeTakeActive();

	if (previewModeActive && !active && !tie->isChecked()) {
		SyncSelectionToAppliedScene();
	}
	previewModeActive = active;
	preview_selected_source();
}

void DownstreamKeyer::on_scenesList_itemSelectionChanged()
{
	if (IsPreviewBeforeTakeActive()) {
		preview_selected_source();
		return;
	}
	if (tie->isChecked())
		return;

	apply_selected_source();
}

void DownstreamKeyer::ChangeSceneIndex(bool relative, int offset, int invalidIdx)
{
	int idx = scenesList->currentRow();
	if (idx == -1 || idx == invalidIdx)
		return;

	scenesList->blockSignals(true);
	QListWidgetItem *item = scenesList->takeItem(idx);

	if (!relative)
		idx = 0;

	scenesList->insertItem(idx + offset, item);
	scenesList->setCurrentRow(idx + offset);
	item->setSelected(true);
	scenesList->blockSignals(false);
}

void DownstreamKeyer::Save(obs_data_t *data)
{
	obs_data_set_string(data, "transition", transition ? obs_source_get_name(transition) : "");
	obs_data_set_int(data, "transition_duration", transitionDuration);
	obs_data_set_string(data, "show_transition", showTransition ? obs_source_get_name(showTransition) : "");
	obs_data_set_int(data, "show_transition_duration", showTransitionDuration);
	obs_data_set_string(data, "hide_transition", hideTransition ? obs_source_get_name(hideTransition) : "");
	obs_data_set_int(data, "hide_transition_duration", hideTransitionDuration);
	obs_data_set_int(data, "hide_after", hideAfter);
	obs_data_set_bool(data, "tie", tie->isChecked());
	obs_data_set_bool(data, "preview_before_take",
			  !view && !canvas && !tie->isChecked() && previewBeforeTake->isChecked());
	obs_data_array_t *sceneArray = obs_data_array_create();
	for (int i = 0; i < scenesList->count(); i++) {
		auto item = scenesList->item(i);
		if (!item)
			continue;
		auto sceneData = obs_data_create();
		obs_data_set_string(sceneData, "name", QT_TO_UTF8(item->text()));
		obs_data_array_push_back(sceneArray, sceneData);
		obs_data_release(sceneData);
	}
	obs_data_set_array(data, "scenes", sceneArray);
	const QString savedScene = tie->isChecked() ? GetScene() : appliedSceneName;
	obs_data_set_string(data, "scene", QT_TO_UTF8(savedScene));
	obs_data_array_release(sceneArray);

	obs_data_array_t *nh = obs_hotkey_save(null_hotkey_id);
	obs_data_set_array(data, "null_hotkey", nh);
	obs_data_array_release(nh);
	obs_data_array_t *eth = nullptr;
	obs_data_array_t *dth = nullptr;
	obs_hotkey_pair_save(tie_hotkey_id, &eth, &dth);
	obs_data_set_array(data, "enable_tie_hotkey", eth);
	obs_data_set_array(data, "disable_tie_hotkey", dth);
	obs_data_array_release(eth);
	obs_data_array_release(dth);
	auto excludes = obs_data_array_create();
	for (auto t : exclude_scenes) {
		const auto obj = obs_data_create();
		obs_data_set_string(obj, "name", t.c_str());
		obs_data_array_push_back(excludes, obj);
		obs_data_release(obj);
	}
	obs_data_set_array(data, "exclude_scenes", excludes);
	obs_data_array_release(excludes);
}

std::string DownstreamKeyer::GetTransition(enum transitionType transition_type)
{
	if (transition_type == transitionType::match && transition)
		return obs_source_get_name(transition);
	if (transition_type == transitionType::show && showTransition)
		return obs_source_get_name(showTransition);
	if (transition_type == transitionType::hide && hideTransition)
		return obs_source_get_name(hideTransition);
	if (transition_type == transitionType::override && overrideTransition)
		return obs_source_get_name(overrideTransition);
	return "";
}

void DownstreamKeyer::SetTransition(const char *transition_name, enum transitionType transition_type)
{
	obs_source_t *oldTransition = transition;
	if (transition_type == transitionType::show)
		oldTransition = showTransition;
	else if (transition_type == transitionType::hide)
		oldTransition = hideTransition;
	else if (transition_type == transitionType::override)
		oldTransition = overrideTransition;

	if (oldTransition && transition_name && strcmp(obs_source_get_id(oldTransition), "fade_transition") == 0 && strcmp(obs_source_get_name(oldTransition), transition_name) == 0) return;
    if (!oldTransition && (!transition_name || !strlen(transition_name)))
		return;

	obs_source_t *newTransition = nullptr;
	obs_frontend_source_list transitions = {};
	get_transitions(get_transitions_data, &transitions);
	for (size_t i = 0; i < transitions.sources.num; i++) {
		const char *n = obs_source_get_name(transitions.sources.array[i]);
		if (!n)
			continue;
		if (strcmp(transition_name, n) == 0) {
			newTransition = obs_source_duplicate(transitions.sources.array[i],
							     obs_source_get_name(transitions.sources.array[i]), true);
			break;
		}
	}
	obs_frontend_source_list_free(&transitions);

	if (transition_type == transitionType::show)
		showTransition = newTransition;
	else if (transition_type == transitionType::hide)
		hideTransition = newTransition;
	else if (transition_type == transitionType::override)
		overrideTransition = newTransition;
	else
		transition = newTransition;
	obs_source_t *prevSource = view     ? obs_view_get_source(view, outputChannel)
				   : canvas ? obs_canvas_get_channel(canvas, outputChannel)
					    : obs_get_output_source(outputChannel);
	if (oldTransition && prevSource == oldTransition) {
		if (newTransition) {
			//swap transition
			obs_transition_swap_begin(newTransition, oldTransition);
			if (view) {
				obs_view_set_source(view, outputChannel, newTransition);
			} else if (canvas) {
				obs_canvas_set_channel(canvas, outputChannel, newTransition);
			} else {
				obs_set_output_source(outputChannel, newTransition);
			}
			obs_transition_swap_end(newTransition, oldTransition);
		} else {
			obs_source_t *activeScene = obs_transition_get_active_source(oldTransition);
			if (view) {
				obs_view_set_source(view, outputChannel, activeScene);
			} else if (canvas) {
				obs_canvas_set_channel(canvas, outputChannel, activeScene);
			} else {
				obs_set_output_source(outputChannel, activeScene);
			}
			obs_source_release(activeScene);
		}
	}
	obs_source_release(prevSource);
	if (oldTransition) {
		obs_transition_clear(oldTransition);
		obs_source_release(oldTransition);
	}
}

void DownstreamKeyer::SetTransitionDuration(int duration, enum transitionType transition_type)
{
	if (transition_type == match)
		transitionDuration = duration;
	else if (transition_type == transitionType::show)
		showTransitionDuration = duration;
	else if (transition_type == transitionType::hide)
		hideTransitionDuration = duration;
	else if (transition_type == transitionType::override)
		overrideTransitionDuration = duration;
}

int DownstreamKeyer::GetTransitionDuration(enum transitionType transition_type)
{
	if (transition_type == transitionType::show)
		return showTransitionDuration;
	if (transition_type == transitionType::hide)
		return hideTransitionDuration;
	if (transition_type == transitionType::override)
		return overrideTransitionDuration;
	return transitionDuration;
}

void DownstreamKeyer::SetHideAfter(int duration)
{
	hideAfter = duration;
	if (duration == 0)
		hideTimer.stop();
	UpdateProgramStatus();
}

int DownstreamKeyer::GetHideAfter()
{
	return hideAfter;
}

void DownstreamKeyer::SceneChanged(std::string scene)
{
	auto found = false;
	for (const auto &e : exclude_scenes) {
		if (scene == e)
			found = true;
	}

	if (found) {
		apply_source(nullptr);
		return;
	}

	if (tie->isChecked()) {
		apply_selected_source();
		return;
	}

	obs_source_t *prevSource = view     ? obs_view_get_source(view, outputChannel)
				   : canvas ? obs_canvas_get_channel(canvas, outputChannel)
					    : obs_get_output_source(outputChannel);
	if (prevSource && obs_source_get_type(prevSource) == OBS_SOURCE_TYPE_TRANSITION) {
		obs_source_t *prevTransition = prevSource;
		prevSource = obs_transition_get_active_source(prevTransition);
		obs_source_release(prevTransition);
	}
	if (prevSource == nullptr) {
		if (!appliedSceneName.isEmpty())
			apply_committed_source();
		return;
	}
	obs_source_release(prevSource);
}

void DownstreamKeyer::Load(obs_data_t *data)
{
	SetTransition(obs_data_get_string(data, "transition"));
	transitionDuration = obs_data_get_int(data, "transition_duration");
	SetTransition(obs_data_get_string(data, "show_transition"), transitionType::show);
	showTransitionDuration = obs_data_get_int(data, "show_transition_duration");
	SetTransition(obs_data_get_string(data, "hide_transition"), transitionType::hide);
	hideTransitionDuration = obs_data_get_int(data, "hide_transition_duration");
	hideAfter = obs_data_get_int(data, "hide_after");
	hideTimer.stop();
	appliedSceneName.clear();
	previewModeActive = false;

	const bool tieEnabled = obs_data_get_bool(data, "tie");
	{
		QSignalBlocker tieBlocker(tie);
		QSignalBlocker previewBlocker(previewBeforeTake);
		tie->setChecked(tieEnabled);
		previewBeforeTake->setChecked(!view && !canvas && !tieEnabled && obs_data_get_bool(data, "preview_before_take"));
	}

	scenesList->blockSignals(true);
	scenesList->clear();
	obs_data_array_t *sceneArray = obs_data_get_array(data, "scenes");
	const auto sceneName = QT_UTF8(obs_data_get_string(data, "scene"));
	if (sceneArray) {
		auto count = obs_data_array_count(sceneArray);
		for (size_t i = 0; i < count; i++) {
			const auto sceneData = obs_data_array_item(sceneArray, i);
			const auto source_name = obs_data_get_string(sceneData, "name");
			const auto item = new QListWidgetItem(QT_UTF8(source_name));
			item->setToolTip(item->text().toHtmlEscaped());
			scenesList->addItem(item);
			obs_source_t *source = canvas ? obs_canvas_get_source_by_name(canvas, source_name)
						      : obs_get_source_by_name(source_name);
			if (!sceneName.isEmpty() && item->text() == sceneName) {
				if (source) {
					appliedSceneName = sceneName;
					if (view) {
						obs_view_set_source(view, outputChannel, source);
					} else if (canvas) {
						obs_canvas_set_channel(canvas, outputChannel, source);
					} else {
						obs_set_output_source(outputChannel, source);
					}
					if (hideAfter > 0) {
						hideTimer.setInterval(hideAfter);
						hideTimer.start();
					}
				}
				scenesList->setCurrentItem(item);
				item->setSelected(true);
			}
			obs_data_release(sceneData);

			if (source) {
				std::string enable_hotkey = obs_module_text("EnableDSK");
				enable_hotkey += " ";
				enable_hotkey += QT_TO_UTF8(objectName());
				std::string disable_hotkey = obs_module_text("DisableDSK");
				disable_hotkey += " ";
				disable_hotkey += QT_TO_UTF8(objectName());
				uint64_t h = obs_hotkey_pair_register_source(source, enable_hotkey.c_str(), enable_hotkey.c_str(),
									     disable_hotkey.c_str(), disable_hotkey.c_str(),
									     enable_DSK_hotkey, disable_DSK_hotkey, this, this);

				if (h != OBS_INVALID_HOTKEY_PAIR_ID) {
					item->setData(Qt::UserRole, static_cast<uint>(h));
				}
				obs_source_release(source);
			}
		}
		obs_data_array_release(sceneArray);
	}
	if (sceneName.isEmpty()) {
		for (int i = 0; i < scenesList->count(); i++) {
			scenesList->item(i)->setSelected(false);
		}
		const auto row = scenesList->currentRow();
		if (row != -1)
			scenesList->setCurrentRow(-1);
	}
	scenesList->blockSignals(false);
	obs_data_array_t *nh = obs_data_get_array(data, "null_hotkey");
	obs_hotkey_load(null_hotkey_id, nh);
	obs_data_array_release(nh);
	obs_data_array_t *eth = obs_data_get_array(data, "enable_tie_hotkey");
	obs_data_array_t *dth = obs_data_get_array(data, "disable_tie_hotkey");
	obs_hotkey_pair_load(tie_hotkey_id, eth, dth);
	obs_data_array_release(eth);
	obs_data_array_release(dth);

	auto excludes = obs_data_get_array(data, "exclude_scenes");
	exclude_scenes.clear();
	if (excludes) {
		auto count = obs_data_array_count(excludes);
		for (size_t i = 0; i < count; i++) {
			const auto sceneData = obs_data_array_item(excludes, i);
			exclude_scenes.emplace(obs_data_get_string(sceneData, "name"));
			obs_data_release(sceneData);
		}
		obs_data_array_release(excludes);
	}
	UpdatePreviewControls();
}

void DownstreamKeyer::source_rename(void *data, calldata_t *calldata)
{
	const auto downstreamKeyer = static_cast<DownstreamKeyer *>(data);
	const auto newName = QT_UTF8(calldata_string(calldata, "new_name"));
	const auto prevName = QT_UTF8(calldata_string(calldata, "prev_name"));
	QMetaObject::invokeMethod(downstreamKeyer, [downstreamKeyer, newName, prevName] {
		if (downstreamKeyer->appliedSceneName == prevName)
			downstreamKeyer->appliedSceneName = newName;
		const auto items = downstreamKeyer->scenesList->findItems(prevName, Qt::MatchExactly);
		for (auto item : items) {
			item->setText(newName);
			item->setToolTip(newName.toHtmlEscaped());
		}
		downstreamKeyer->preview_selected_source();
	});
}

void DownstreamKeyer::source_remove(void *data, calldata_t *calldata)
{
	const auto downstreamKeyer = static_cast<DownstreamKeyer *>(data);
	const auto name = QT_UTF8(obs_source_get_name(static_cast<obs_source_t *>(calldata_ptr(calldata, "source"))));
	QMetaObject::invokeMethod(downstreamKeyer, [downstreamKeyer, name] {
		const QSignalBlocker blocker(downstreamKeyer->scenesList);
		const auto items = downstreamKeyer->scenesList->findItems(name, Qt::MatchExactly);
		for (auto item : items) {
			downstreamKeyer->scenesList->removeItemWidget(item);
			obs_hotkey_pair_unregister(item->data(Qt::UserRole).toUInt());
			delete item;
		}
		if (!name.isEmpty() && downstreamKeyer->appliedSceneName == name) {
			downstreamKeyer->appliedSceneName.clear();
			downstreamKeyer->apply_source(nullptr);
		}
		downstreamKeyer->preview_selected_source();
	});
}

bool DownstreamKeyer::enable_DSK_hotkey(void *data, obs_hotkey_pair_id id, obs_hotkey_t *hotkey, bool pressed)
{
	UNUSED_PARAMETER(hotkey);
	if (!pressed)
		return false;
	const auto downstreamKeyer = static_cast<DownstreamKeyer *>(data);
	bool changed = false;
	for (int i = 0; i < downstreamKeyer->scenesList->count(); i++) {
		auto item = downstreamKeyer->scenesList->item(i);
		if (!item)
			continue;
		if (item->data(Qt::UserRole).toUInt() == id) {
			if (!item->isSelected()) {
				changed = true;
				break;
			}
		}
	}
	if (changed) {
		auto applyEnable = [downstreamKeyer, id]() {
			for (int i = 0; i < downstreamKeyer->scenesList->count(); i++) {
				auto item = downstreamKeyer->scenesList->item(i);
				if (!item)
					continue;
				if (item->data(Qt::UserRole).toUInt() == id && !item->isSelected()) {
					downstreamKeyer->scenesList->setCurrentItem(item);
					item->setSelected(true);
				}
			}
		};
		if (QThread::currentThread() == downstreamKeyer->thread())
			applyEnable();
		else
			QMetaObject::invokeMethod(downstreamKeyer, applyEnable, Qt::QueuedConnection);
	}
	return changed;
}

bool DownstreamKeyer::disable_DSK_hotkey(void *data, obs_hotkey_pair_id id, obs_hotkey_t *hotkey, bool pressed)
{
	UNUSED_PARAMETER(hotkey);
	if (!pressed)
		return false;
	const auto downstreamKeyer = static_cast<DownstreamKeyer *>(data);
	obs_source_t *activeSource =
		downstreamKeyer->view     ? obs_view_get_source(downstreamKeyer->view, downstreamKeyer->outputChannel)
		: downstreamKeyer->canvas ? obs_canvas_get_channel(downstreamKeyer->canvas, downstreamKeyer->outputChannel)
					  : obs_get_output_source(downstreamKeyer->outputChannel);
	if (activeSource && obs_source_get_type(activeSource) == OBS_SOURCE_TYPE_TRANSITION) {
		obs_source_t *ts = obs_transition_get_active_source(activeSource);
		obs_source_release(activeSource);
		activeSource = ts;
	}
	const QString activeName = activeSource ? QT_UTF8(obs_source_get_name(activeSource)) : QString();
	obs_source_release(activeSource);

	bool changed = false;
	for (int i = 0; i < downstreamKeyer->scenesList->count(); i++) {
		auto item = downstreamKeyer->scenesList->item(i);
		if (!item)
			continue;
		if (item->data(Qt::UserRole).toUInt() == id) {
			const QString itemName = item->text();
			if (item->isSelected() ||
			    (!itemName.isEmpty() && (itemName == activeName || itemName == downstreamKeyer->appliedSceneName))) {
				changed = true;
				break;
			}
		}
	}
	if (changed) {
		auto applyDisable = [downstreamKeyer, id]() {
			obs_source_t *curSource =
				downstreamKeyer->view     ? obs_view_get_source(downstreamKeyer->view, downstreamKeyer->outputChannel)
				: downstreamKeyer->canvas ? obs_canvas_get_channel(downstreamKeyer->canvas, downstreamKeyer->outputChannel)
							  : obs_get_output_source(downstreamKeyer->outputChannel);
			if (curSource && obs_source_get_type(curSource) == OBS_SOURCE_TYPE_TRANSITION) {
				obs_source_t *ts = obs_transition_get_active_source(curSource);
				obs_source_release(curSource);
				curSource = ts;
			}
			const QString curName = curSource ? QT_UTF8(obs_source_get_name(curSource)) : QString();
			obs_source_release(curSource);

			for (int i = 0; i < downstreamKeyer->scenesList->count(); i++) {
				auto item = downstreamKeyer->scenesList->item(i);
				if (!item || item->data(Qt::UserRole).toUInt() != id)
					continue;
				const QString itemName = item->text();
				const bool isLive = !itemName.isEmpty() &&
						    (itemName == curName || itemName == downstreamKeyer->appliedSceneName);
				if (item->isSelected()) {
					QSignalBlocker blocker(downstreamKeyer->scenesList);
					item->setSelected(false);
					if (downstreamKeyer->scenesList->currentItem() == item)
						downstreamKeyer->scenesList->setCurrentRow(-1);
				}
			if (downstreamKeyer->IsPreviewBeforeTakeActive()) {
				if (isLive)
					downstreamKeyer->on_actionSceneNull_triggered();
				else
					downstreamKeyer->preview_selected_source();
			} else if (isLive || !downstreamKeyer->tie->isChecked()) {
					downstreamKeyer->appliedSceneName.clear();
					downstreamKeyer->apply_source(nullptr);
				}
			}
		};
		if (QThread::currentThread() == downstreamKeyer->thread())
			applyDisable();
		else
			QMetaObject::invokeMethod(downstreamKeyer, applyDisable, Qt::QueuedConnection);
	}
	return changed;
}

void DownstreamKeyer::null_hotkey(void *data, obs_hotkey_id id, obs_hotkey_t *hotkey, bool pressed)
{
	UNUSED_PARAMETER(id);
	UNUSED_PARAMETER(hotkey);
	if (!pressed)
		return;
	const auto downstreamKeyer = static_cast<DownstreamKeyer *>(data);
	QMetaObject::invokeMethod(downstreamKeyer, "on_actionDisableDSK_triggered", Qt::QueuedConnection);
}

bool DownstreamKeyer::enable_tie_hotkey(void *data, obs_hotkey_pair_id id, obs_hotkey_t *hotkey, bool pressed)
{
	UNUSED_PARAMETER(id);
	UNUSED_PARAMETER(hotkey);
	if (!pressed)
		return false;
	const auto downstreamKeyer = static_cast<DownstreamKeyer *>(data);
	if (downstreamKeyer->tie->isChecked())
		return false;
	if (QThread::currentThread() == downstreamKeyer->thread())
		downstreamKeyer->tie->setChecked(true);
	else
		QMetaObject::invokeMethod(downstreamKeyer, [downstreamKeyer]() { downstreamKeyer->tie->setChecked(true); },
					  Qt::QueuedConnection);
	return true;
}
bool DownstreamKeyer::disable_tie_hotkey(void *data, obs_hotkey_pair_id id, obs_hotkey_t *hotkey, bool pressed)
{
	UNUSED_PARAMETER(id);
	UNUSED_PARAMETER(hotkey);
	if (!pressed)
		return false;
	const auto downstreamKeyer = static_cast<DownstreamKeyer *>(data);
	if (!downstreamKeyer->tie->isChecked())
		return false;
	if (QThread::currentThread() == downstreamKeyer->thread())
		downstreamKeyer->tie->setChecked(false);
	else
		QMetaObject::invokeMethod(downstreamKeyer, [downstreamKeyer]() { downstreamKeyer->tie->setChecked(false); },
					  Qt::QueuedConnection);
	return true;
}

void DownstreamKeyer::AddExcludeScene(const char *scene_name)
{
	if (exclude_scenes.count(scene_name) > 0)
		return;
	exclude_scenes.emplace(scene_name);
	obs_source_t *scene = nullptr;
	if (view) {
		obs_source_t *source = obs_view_get_source(view, 0);
		while (source && obs_source_get_type(source) == OBS_SOURCE_TYPE_TRANSITION) {
			obs_source_t *ts = obs_transition_get_active_source(source);
			if (ts) {
				obs_source_release(source);
				source = ts;
			} else {
				break;
			}
		}
		if (source && obs_source_is_scene(source)) {
			scene = source;
		} else {
			obs_source_release(source);
		}
	} else if (canvas) {
		obs_source_t *source = obs_canvas_get_channel(canvas, 0);
		while (source && obs_source_get_type(source) == OBS_SOURCE_TYPE_TRANSITION) {
			obs_source_t *ts = obs_transition_get_active_source(source);
			if (ts) {
				obs_source_release(source);
				source = ts;
			} else {
				break;
			}
		}
		if (source && obs_source_is_scene(source)) {
			scene = source;
		} else {
			obs_source_release(source);
		}
	} else {
		scene = obs_frontend_get_current_scene();
	}
	const auto sn = obs_source_get_name(scene);
	if (strcmp(sn, scene_name) == 0)
		SceneChanged(sn);
	obs_source_release(scene);
}

void DownstreamKeyer::RemoveExcludeScene(const char *scene_name)
{
	exclude_scenes.erase(scene_name);
	obs_source_t *scene = nullptr;
	if (view) {
		obs_source_t *source = obs_view_get_source(view, 0);
		while (source && obs_source_get_type(source) == OBS_SOURCE_TYPE_TRANSITION) {
			obs_source_t *ts = obs_transition_get_active_source(source);
			if (ts) {
				obs_source_release(source);
				source = ts;
			} else {
				break;
			}
		}
		if (source && obs_source_is_scene(source)) {
			scene = source;
		} else {
			obs_source_release(source);
		}
	} else if (canvas) {
		obs_source_t *source = obs_canvas_get_channel(canvas, 0);
		while (source && obs_source_get_type(source) == OBS_SOURCE_TYPE_TRANSITION) {
			obs_source_t *ts = obs_transition_get_active_source(source);
			if (ts) {
				obs_source_release(source);
				source = ts;
			} else {
				break;
			}
		}
		if (source && obs_source_is_scene(source)) {
			scene = source;
		} else {
			obs_source_release(source);
		}
	} else {
		scene = obs_frontend_get_current_scene();
	}
	const auto sn = obs_source_get_name(scene);
	if (strcmp(sn, scene_name) == 0)
		SceneChanged(sn);
	obs_source_release(scene);
}
bool DownstreamKeyer::IsSceneExcluded(const char *scene_name)
{
	return exclude_scenes.find(scene_name) != exclude_scenes.end();
}

QString DownstreamKeyer::GetScene()
{
	for (int i = 0; i < scenesList->count(); i++) {
		const auto item = scenesList->item(i);
		if (!item)
			continue;
		if (!item->isSelected())
			continue;
		return item->text();
	}
	return "";
}

bool DownstreamKeyer::SwitchToScene(QString scene_name)
{
	if (scene_name.isEmpty()) {
		on_actionSceneNull_triggered();
		return true;
	}
	for (int i = 0; i < scenesList->count(); i++) {
		const auto item = scenesList->item(i);
		if (!item)
			continue;
		if (item->text() == scene_name) {
			scenesList->setCurrentItem(item);
			if (!item->isSelected()) {
				item->setSelected(true);
			} else if (IsPreviewBeforeTakeActive()) {
				preview_selected_source();
			}
			return true;
		}
	}
	return false;
}

void DownstreamKeyer::add_scene(QString scene_name, obs_source_t *s, int insertBeforeRow)
{
	const auto item = new QListWidgetItem(scene_name);
	item->setToolTip(scene_name.toHtmlEscaped());
	int scenesListCount = scenesList->count();
	if ((insertBeforeRow > scenesListCount) || (insertBeforeRow < 0)) {
		insertBeforeRow = scenesListCount;
	}
	scenesList->insertItem(insertBeforeRow, item);

	std::string enable_hotkey = obs_module_text("EnableDSK");
	enable_hotkey += " ";
	enable_hotkey += QT_TO_UTF8(objectName());
	std::string disable_hotkey = obs_module_text("DisableDSK");
	disable_hotkey += " ";
	disable_hotkey += QT_TO_UTF8(objectName());
	uint64_t h = obs_hotkey_pair_register_source(s, enable_hotkey.c_str(), enable_hotkey.c_str(), disable_hotkey.c_str(),
						     disable_hotkey.c_str(), enable_DSK_hotkey, disable_DSK_hotkey, this, this);

	if (h != OBS_INVALID_HOTKEY_PAIR_ID) {
		item->setData(Qt::UserRole, static_cast<uint>(h));
	}
}

bool DownstreamKeyer::AddScene(QString scene_name, int insertBeforeRow)
{
	if (scene_name.isEmpty()) {
		return false;
	}
	if (scenesList->findItems(scene_name, Qt::MatchFixedString).count() != 0) {
		return true;
	}
	auto nameUtf8 = scene_name.toUtf8();
	auto name = nameUtf8.constData();
	auto s = canvas ? obs_canvas_get_source_by_name(canvas, name) : obs_get_source_by_name(name);
	if (obs_source_is_scene(s)) {
		add_scene(scene_name, s, insertBeforeRow);
		obs_source_release(s);
		return true;
	}
	obs_source_release(s);
	return false;
}

bool DownstreamKeyer::RemoveScene(QString scene_name)
{
	if (scene_name.isEmpty()) {
		return false;
	}
	for (int i = 0; i < scenesList->count(); i++) {
		const auto item = scenesList->item(i);
		if (!item)
			continue;

		if (item->text() == scene_name) {
			scenesList->removeItemWidget(item);
			obs_hotkey_pair_unregister(item->data(Qt::UserRole).toUInt());
			delete item;
			if (appliedSceneName == scene_name) {
				appliedSceneName.clear();
				apply_source(nullptr);
			}
			preview_selected_source();
			return true;
		}
	}
	return false;
}

void DownstreamKeyer::SetTie(bool tie)
{
	this->tie->setChecked(tie);
}

void DownstreamKeyer::SetOutputChannel(int oc)
{
	if (oc == outputChannel)
		return;
	obs_source_t *prevSource = view     ? obs_view_get_source(view, outputChannel)
				   : canvas ? obs_canvas_get_channel(canvas, outputChannel)
					    : obs_get_output_source(outputChannel);
	obs_source_t *prevTransition = nullptr;
	if (prevSource && obs_source_get_type(prevSource) == OBS_SOURCE_TYPE_TRANSITION) {
		prevTransition = prevSource;
		prevSource = obs_transition_get_active_source(prevSource);
	}
	if (prevTransition) {
		if (prevTransition == transition || prevTransition == showTransition || prevTransition == hideTransition ||
		    prevTransition == overrideTransition) {
			if (view) {
				obs_view_set_source(view, outputChannel, nullptr);
			} else if (canvas) {
				obs_canvas_set_channel(canvas, outputChannel, nullptr);
			} else {
				obs_set_output_source(outputChannel, nullptr);
			}
		} else {
			obs_source_release(prevTransition);
			prevTransition = nullptr;
		}
	} else if (prevSource) {
		const QString targetName = IsPreviewBeforeTakeActive() ? appliedSceneName : GetScene();
		const auto newSource = !targetName.isEmpty()
					       ? (canvas ? obs_canvas_get_source_by_name(canvas, QT_TO_UTF8(targetName))
							 : obs_get_source_by_name(QT_TO_UTF8(targetName)))
					       : nullptr;
		if (prevSource == newSource) {
			if (view) {
				obs_view_set_source(view, outputChannel, nullptr);
			} else if (canvas) {
				obs_canvas_set_channel(canvas, outputChannel, nullptr);
			} else {
				obs_set_output_source(outputChannel, nullptr);
			}
			obs_source_release(newSource);
		} else {
			obs_source_release(prevSource);
			prevSource = newSource;
		}
	}
	outputChannel = oc;
	preview_selected_source();
	if (prevTransition) {
		if (view) {
			obs_view_set_source(view, outputChannel, prevTransition);
		} else if (canvas) {
			obs_canvas_set_channel(canvas, outputChannel, prevTransition);
		} else {
			obs_set_output_source(outputChannel, prevTransition);
		}
	} else if (IsPreviewBeforeTakeActive()) {
		apply_committed_source();
	} else {
		apply_selected_source();
	}
	obs_source_release(prevSource);
	obs_source_release(prevTransition);
}

LockedCheckBox::LockedCheckBox()
{
	setProperty("lockCheckBox", true);
	setProperty("class", "indicator-lock");
}

LockedCheckBox::LockedCheckBox(QWidget *parent) : QCheckBox(parent) {}
