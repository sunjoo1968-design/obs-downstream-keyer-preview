#include <obs-module.h>
#include <obs-frontend-api.h>
#include <graphics/vec4.h>
#include <util/config-file.h>

#include <QAbstractButton>
#include <QCheckBox>
#include <QDockWidget>
#include <QFile>
#include <QLayout>
#include <QLabel>
#include <QListWidget>
#include <QMainWindow>
#include <QMenu>
#include <QTabWidget>
#include <QTimer>
#include <QWindow>
#include <array>
#include <atomic>
#include <windows.h>

OBS_DECLARE_MODULE()

namespace {
struct Swatch {
	vec4 color;
	uint32_t width;
	uint32_t height;
	std::atomic_uint frames{0};
};

std::array<Swatch, 3> swatches;
std::array<obs_scene_t *, 3> scenes{};
QMainWindow *window = nullptr;
QListWidget *list = nullptr;
QCheckBox *preview = nullptr;
QAbstractButton *take = nullptr;
QAbstractButton *removeFromProgram = nullptr;
QString resultPath;
QByteArray mode;
int channel = -1;
int phase = 0;
unsigned previewFrames = 0;
uint32_t recordingStartFrame = 0;
int swaps = 0;

void Finish()
{
	for (auto &scene : scenes) {
		obs_scene_release(scene);
		scene = nullptr;
	}
	window->close();
}

void *CreateSwatch(obs_data_t *settings, obs_source_t *)
{
	return &swatches.at(static_cast<size_t>(obs_data_get_int(settings, "swatch")));
}

void DrawSwatch(void *data, gs_effect_t *)
{
	auto &swatch = *static_cast<Swatch *>(data);
	++swatch.frames;
	auto solid = obs_get_base_effect(OBS_EFFECT_SOLID);
	gs_effect_set_vec4(gs_effect_get_param_by_name(solid, "color"), &swatch.color);
	while (gs_effect_loop(solid, "Solid"))
		gs_draw_sprite(nullptr, 0, swatch.width, swatch.height);
}

void Report(const char *message)
{
	QFile file(resultPath);
	if (file.open(QIODevice::Append)) {
		file.write(message);
		file.write("\n");
	}
	blog(LOG_INFO, "[DSK preview test] %s", message);
}

bool Expect(bool ok, const char *message)
{
	if (ok)
		return true;
	Report((QByteArray("FAIL ") + message).constData());
	if (obs_frontend_recording_active())
		obs_frontend_recording_stop();
	QTimer::singleShot(1800, window, Finish);
	return false;
}

bool HasSource(obs_source_t *source, obs_scene_t *scene)
{
	const bool same = source == obs_scene_get_source(scene);
	obs_source_release(source);
	return same;
}

bool LiveIs(int key)
{
	return HasSource(obs_get_output_source(static_cast<uint32_t>(channel)), scenes[key]);
}

bool LiveIsClear()
{
	auto source = obs_get_output_source(static_cast<uint32_t>(channel));
	const bool clear = !source;
	obs_source_release(source);
	return clear;
}

bool BackgroundIsA()
{
	return HasSource(obs_frontend_get_current_preview_scene(), scenes[0]) &&
	       HasSource(obs_frontend_get_current_scene(), scenes[0]);
}

void ReportState()
{
	auto program = obs_frontend_get_current_scene();
	auto base = obs_frontend_get_current_preview_scene();
	auto live = channel > 0 ? obs_get_output_source(static_cast<uint32_t>(channel)) : nullptr;
	const auto name = [](obs_source_t *source) { return source ? obs_source_get_name(source) : "(null)"; };
	const auto result = QString("STATE phase=%1 program=%2 preview=%3 key=%4 render0=%5 render1=%6 render2=%7 active2=%8 selected=%9")
				    .arg(phase).arg(name(program)).arg(name(base)).arg(name(live))
				    .arg(swatches[0].frames.load()).arg(swatches[1].frames.load()).arg(swatches[2].frames.load())
				    .arg(obs_source_active(obs_scene_get_source(scenes[2]))).arg(list->currentRow());
	Report(result.toUtf8().constData());
	obs_source_release(program);
	obs_source_release(base);
	obs_source_release(live);
}

void Next();

void Continue(int delay = 550)
{
	QTimer::singleShot(delay, window, Next);
}

void Next()
{
	if (mode == "original") {
		if (swaps++ == 0) {
			Report("BASELINE original selection invoked");
			if (!Expect(HasSource(obs_frontend_get_current_preview_scene(), scenes[2]), "original fork did not change preview scene"))
				return;
			Report("BASELINE original fork replaces the background");
		}
		if (swaps < 161) {
			list->setCurrentRow(swaps % 2);
			Continue(12);
			return;
		}
		if (swaps == 161) {
			list->setCurrentRow(1);
			Continue(180);
			return;
		}
		if (!Expect(HasSource(obs_frontend_get_current_preview_scene(), scenes[2]), "original did not stage the scene to remove"))
			return;
		obs_source_remove(obs_scene_get_source(scenes[2]));
		Report("BASELINE 160 selections and scene removal completed");
		Finish();
		return;
	}

	if (phase < 8)
		ReportState();
	switch (phase++) {
	case 0:
		if (!Expect(BackgroundIsA() && LiveIs(1) && removeFromProgram->isEnabled(), "initial background or program key"))
			return;
		obs_frontend_recording_start();
		Continue(1100);
		return;
	case 1:
		if (!Expect(obs_frontend_recording_active(), "recording did not start"))
			return;
		previewFrames = swatches[2].frames.load();
		list->setCurrentRow(1);
		Continue(1100);
		return;
	case 2:
		if (!Expect(BackgroundIsA() && LiveIs(1) && swatches[2].frames.load() > previewFrames &&
				!obs_source_active(obs_scene_get_source(scenes[2])),
			    "staged key did not render independently in the native preview"))
			return;
		Report("PASS staged key rendered over unchanged preview background with original key live");
		preview->setChecked(false);
		previewFrames = swatches[2].frames.load();
		Continue();
		return;
	case 3:
		if (!Expect(BackgroundIsA() && LiveIs(1) && !take->isEnabled() && list->currentRow() == 0 &&
				swatches[2].frames.load() <= previewFrames + 1,
			    "turning Preview off did not discard the pending key without changing Program"))
			return;
		Report("PASS turning Preview off discards the pending key and leaves Program unchanged");
		preview->setChecked(true);
		list->setCurrentRow(1);
		Continue();
		return;
	case 4:
		if (!Expect(BackgroundIsA() && LiveIs(1), "second selection leaked before Take"))
			return;
		Report((QByteArray("TAKE videoFrames=") + QByteArray::number(obs_get_total_frames() - recordingStartFrame)).constData());
		take->click();
		Continue(1700);
		return;
	case 5:
		if (!Expect(BackgroundIsA() && LiveIs(2) && obs_source_active(obs_scene_get_source(scenes[2])) &&
				removeFromProgram->isEnabled(),
			    "Take did not change the actual program channel"))
			return;
		Report("PASS Take applied the staged key with unchanged program background");
		previewFrames = swatches[2].frames.load();
		Report((QByteArray("REMOVE videoFrames=") + QByteArray::number(obs_get_total_frames() - recordingStartFrame)).constData());
		removeFromProgram->click();
		Continue(900);
		return;
	case 6:
		if (!Expect(BackgroundIsA() && LiveIsClear() && list->currentRow() == 1 &&
				!obs_source_active(obs_scene_get_source(scenes[2])) && swatches[2].frames.load() > previewFrames &&
				!removeFromProgram->isEnabled(),
			    "Remove DSK did not clear only Program while keeping the key visible in Preview"))
			return;
		Report("PASS Remove DSK clears Program in one click and keeps the staged key in Preview");
		obs_frontend_recording_stop();
		Continue(1000);
		return;
	case 7:
		if (!Expect(!obs_frontend_recording_active(), "recording did not stop"))
			return;
		take->click();
		if (!Expect(BackgroundIsA() && LiveIs(2) && removeFromProgram->isEnabled(), "Take could not restore the staged key"))
			return;
		Report("PASS Take restores the same key after Remove DSK");
		Continue();
		return;
	default:
		if (swaps++ < 160) {
			list->setCurrentRow(swaps % 2);
			if (swaps % 20 == 0) {
				obs_frontend_set_preview_program_mode(false);
				obs_frontend_set_preview_program_mode(true);
				window->resize(swaps % 40 ? QSize(980, 620) : QSize(1100, 680));
			}
			Continue(12);
			return;
		}
		if (swaps == 161) {
			previewFrames = swatches[1].frames.load();
			list->setCurrentRow(0);
			Continue(180);
			return;
		}
		if (!Expect(swatches[1].frames.load() > previewFrames, "pending source did not render before removal"))
			return;
		obs_source_remove(obs_scene_get_source(scenes[1]));
		if (!Expect(BackgroundIsA() && LiveIs(2), "staging, mode switch or pending deletion changed program"))
			return;
		Report("PASS 160 rapid selections, Studio Mode switches, window resizing and pending scene removal");
		if (!Expect(QMetaObject::invokeMethod(preview->parentWidget(), "on_actionSceneNull_triggered"), "preview clear control missing"))
			return;
		if (!Expect(LiveIs(2), "clearing preview removed the live key before Take"))
			return;
		if (!Expect(!take->isEnabled() && removeFromProgram->isEnabled(), "empty selection must allow only Off"))
            return;
        take->click();
        if (!Expect(LiveIs(2), "empty Take changed the live key"))
            return;
        removeFromProgram->click();
        if (!Expect(LiveIsClear(), "Off did not clear the live key"))
            return;
        Report("PASS Off clears a live key when the staged selection is empty");
		list->setCurrentRow(0);
		Finish();
	}
}

void Prepare()
{
	window->hide();
	window->resize(1100, 680);
	window->showNormal();
	ShowWindow(reinterpret_cast<HWND>(window->winId()), SW_SHOWNORMAL);
	window->raise();
	if (qEnvironmentVariableIsSet("DSK_TEST_BROWSER_DOCKS")) {
		const auto docks = window->findChild<QMenu *>("menuDocks");
		const auto name = QString::fromUtf8(obs_frontend_get_locale_string("Basic.MainMenu.Docks.CustomBrowserDocks"));
		bool available = false;
		if (docks) {
			for (const auto action : docks->actions())
				available |= action->text() == name;
		}
		if (!Expect(available, "stock browser dock interface did not load"))
			return;
		Report("PASS official browser module supplies the custom browser dock menu");
	}
	auto dock = window->findChild<QDockWidget *>("DownstreamKeyerDock");
	if (!Expect(dock && dock->widget(), "Downstream Keyer dock missing"))
		return;
	const bool checkCompactLayout = qEnvironmentVariableIsSet("DSK_TEST_COMPACT_LABELS");
	if (mode == "layout" || checkCompactLayout) {
		if (mode == "layout") {
			for (const char *name : {"DownstreamKeyerDock", "scene_anchor_dock"}) {
				auto *panel = window->findChild<QDockWidget *>(name);
				if (!panel)
					continue;
				for (auto *label : panel->findChildren<QLabel *>())
					if (!Expect(!label->text().startsWith("SunjooAn"), "unexpected footer"))
						return;
				Report((QByteArray("PASS no footer: ") + name).constData());
			}
			const char *id = "SJCollisionDownstreamKeyerDock";
			auto *owner = new QWidget;
			if (!Expect(obs_frontend_add_dock_by_id(id, "Collision fixture", owner), "fixture registration"))
				return;
			window->hide();
			calldata_t args{};
			calldata_set_string(&args, "view_name", "SJCollision");
			const bool called = proc_handler_call(obs_get_proc_handler(), "downstream_keyer_add_view", &args);
			calldata_free(&args);
			window->show();
			int orphans = 0;
			for (auto *child : window->findChildren<QWidget *>(QString(), Qt::FindDirectChildrenOnly)) {
				if (child->inherits("DownstreamKeyerDock")) {
					++orphans;
					Report(QString("orphan DSK x=%1 y=%2 visible=%3").arg(child->x()).arg(child->y())
						       .arg(child->isVisible()).toUtf8().constData());
				}
			}
			auto *existing = window->findChild<QDockWidget *>(id);
			if (!Expect(called && !orphans && existing && existing->widget() == owner, "duplicate ID left an orphan DSK"))
				return;
			obs_frontend_remove_dock(id);
			Report("PASS duplicate ID leaves no DSK on main window");
		}
		auto tabs = dock->widget()->findChild<QTabWidget *>();
		if (!Expect(tabs && tabs->count() == 1 &&
				QMetaObject::invokeMethod(dock->widget(), "Add", Qt::DirectConnection,
							  Q_ARG(QString, QString("DSK 2"))) &&
				tabs->count() == 2,
			    "could not prepare two tabs to measure the dock"))
			return;
		tabs->setCurrentIndex(0);
		dock->show();
		dock->widget()->layout()->activate();
		Report(QString("DOCK minimum width with two tabs: %1 px").arg(dock->minimumSizeHint().width()).toUtf8().constData());
		if (mode == "layout") {
			Finish();
			return;
		}
	}
	preview = dock->findChild<QCheckBox *>("previewBeforeTake");
	if (!preview) {
		QMetaObject::invokeMethod(dock->widget(), "Add", Qt::DirectConnection, Q_ARG(QString, QString("DSK Test")));
		preview = dock->findChild<QCheckBox *>("previewBeforeTake");
	}
	if (!Expect(preview, "Downstream Keyer dock missing"))
		return;
	list = preview->parentWidget()->findChild<QListWidget *>();
	take = preview->parentWidget()->findChild<QAbstractButton *>("takeToDSK");
	removeFromProgram = preview->parentWidget()->findChild<QAbstractButton *>("removeDskFromProgram");
	if (!Expect(list && take && (mode == "original" || removeFromProgram), "DSK controls missing"))
		return;
	if (checkCompactLayout) {
		if (!Expect(preview->text() == QStringLiteral("Preview") && take->text() == QStringLiteral("Take") &&
				removeFromProgram->text() == QStringLiteral("Off") && !preview->toolTip().isEmpty() &&
				!dock->findChild<QAbstractButton *>("cancelDskPreview"),
			    "expected the compact Preview, Take, and Off controls"))
			return;
		Report("PASS compact controls: Preview, Take, Off");
	}

	obs_video_info video{};
	obs_get_video_info(&video);
	for (int i = 0; i < 3; ++i) {
		const bool mark = i != 0;
		vec4_set(&swatches[i].color, i == 2 ? 1.0f : 0.0f, i == 1 ? 1.0f : 0.0f,
			 mark ? 0.0f : 1.0f, 1.0f);
		swatches[i].width = video.base_width / (mark ? 3 : 1);
		swatches[i].height = video.base_height / (mark ? 3 : 1);
		const auto name = QString("DSK Test Scene %1").arg(i).toUtf8();
		const auto item = QString("DSK Test Swatch %1").arg(i).toUtf8();
		scenes[i] = obs_scene_create(name.constData());
		auto settings = obs_data_create();
		obs_data_set_int(settings, "swatch", i);
		auto source = obs_source_create("sunjoo_dsk_test_swatch", item.constData(), settings, nullptr);
		obs_data_release(settings);
		obs_scene_add(scenes[i], source);
		obs_source_release(source);
	}

	obs_frontend_set_preview_program_mode(false);
	obs_frontend_source_list transitions{};
	obs_frontend_get_transitions(&transitions);
	for (size_t i = 0; i < transitions.sources.num; ++i) {
		auto transition = transitions.sources.array[i];
		if (qstrcmp(obs_source_get_id(transition), "cut_transition") == 0) {
			obs_frontend_set_current_transition(transition);
			break;
		}
	}
	obs_frontend_source_list_free(&transitions);
	obs_frontend_set_current_scene(obs_scene_get_source(scenes[0]));
	list->clear();
	for (int i = 1; i < 3; ++i)
		list->addItem(QString::fromUtf8(obs_source_get_name(obs_scene_get_source(scenes[i]))));
	list->setCurrentRow(0);
	for (uint32_t i = 1; i < MAX_CHANNELS; ++i) {
		if (HasSource(obs_get_output_source(i), scenes[1])) {
			channel = static_cast<int>(i);
			break;
		}
	}
	if (!Expect(channel > 0, "initial key did not go live"))
		return;

	QTimer::singleShot(350, window, [] {
		obs_frontend_set_preview_program_mode(true);
		obs_frontend_set_current_scene(obs_scene_get_source(scenes[0]));
		obs_frontend_set_current_preview_scene(obs_scene_get_source(scenes[0]));
	});
	QTimer::singleShot(750, window, [] {
		const auto video = window->findChild<QWidget *>("preview");
		const auto native = video ? video->windowHandle() : nullptr;
		Report((QByteArray("DISPLAY nativeExposed=") + QByteArray::number(native && native->isExposed()) +
			" nativeVisible=" + QByteArray::number(native && native->isVisible())).constData());
		if (!Expect(preview->isEnabled(), "native preview control disabled"))
			return;
		preview->setChecked(true);
		if (mode == "original")
			list->setCurrentRow(1);
		Continue();
	});
}

void Event(enum obs_frontend_event event, void *)
{
	if (event == OBS_FRONTEND_EVENT_FINISHED_LOADING) {
		window = static_cast<QMainWindow *>(obs_frontend_get_main_window());
		if (mode == "removed") {
			if (Expect(!window->findChild<QDockWidget *>("DownstreamKeyerDock"), "DSK still loaded after removal")) {
				Report("PASS original OBS starts after DSK removal");
				QTimer::singleShot(0, window, Finish);
			}
			return;
		}
		window->showNormal();
		auto config = obs_frontend_get_profile_config();
		config_set_string(config, "Output", "Mode", "Simple");
		config_set_string(config, "SimpleOutput", "FilePath", qgetenv("DSK_TEST_RECORDINGS").constData());
		config_set_string(config, "SimpleOutput", "RecFormat2", "mkv");
		config_set_string(config, "SimpleOutput", "RecQuality", "Small");
		config_set_string(config, "SimpleOutput", "RecEncoder", "x264");
		QTimer::singleShot(800, window, Prepare);
	} else if (event == OBS_FRONTEND_EVENT_RECORDING_STARTED) {
		recordingStartFrame = obs_get_total_frames();
	} else if (event == OBS_FRONTEND_EVENT_EXIT) {
		Report("EXIT event");
	}
}
} // namespace

bool obs_module_load()
{
	mode = qgetenv("DSK_TEST_MODE");
	resultPath = QString::fromUtf8(qgetenv("DSK_TEST_RESULT"));
	if (mode.isEmpty() || resultPath.isEmpty())
		return false;
	obs_source_info info{};
	info.id = "sunjoo_dsk_test_swatch";
	info.type = OBS_SOURCE_TYPE_INPUT;
	info.output_flags = OBS_SOURCE_VIDEO | OBS_SOURCE_CUSTOM_DRAW;
	info.get_name = [](void *) { return "DSK preview test swatch"; };
	info.create = CreateSwatch;
	info.destroy = [](void *) {};
	info.get_width = [](void *data) { return static_cast<Swatch *>(data)->width; };
	info.get_height = [](void *data) { return static_cast<Swatch *>(data)->height; };
	info.video_render = DrawSwatch;
	obs_register_source(&info);
	obs_frontend_add_event_callback(Event, nullptr);
	return true;
}
