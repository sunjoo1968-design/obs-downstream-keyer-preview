#include "preview-renderer.hpp"
#include "dsk-preview-hook.hpp"

#include <obs.hpp>
#include <array>
#include <map>
#include <mutex>
#include <utility>

#ifdef _WIN32
#include <windows.h>
#endif

#ifdef DSK_STOCK_OBS_SHA256
#include <obs-frontend-api.h>
#include <utility/display-helpers.hpp>
#include <widgets/OBSBasicPreview.hpp>

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QFile>
#include <QPointer>
#include <QTimer>
#include <memory>
#endif

namespace DskPreview {
namespace {
struct Key {
	int channel;
	OBSSource source;
};

DskPreviewSetRenderer setRenderer = nullptr;
std::mutex keysMutex;
std::map<const void *, Key> keys;

void Draw(obs_source_t *background)
{
	std::array<OBSSource, MAX_CHANNELS> layers;
	{
		const std::lock_guard guard(keysMutex);
		for (const auto &[owner, key] : keys)
			layers[key.channel] = key.source;
	}

	for (const auto &source : layers) {
		if (source && source != background && !obs_source_removed(source))
			obs_source_video_render(source);
	}
}

#ifdef DSK_STOCK_OBS_SHA256
constexpr int PreviewBorder = 10;
struct PreviewGeometry {
	OBSWeakSource background;
	float scale = 0;
	float scrollX = 0;
	float scrollY = 0;
	bool fixed = false;
};

QPointer<QWidget> preview;
std::unique_ptr<QTimer> refresh;
obs_display_t *previewDisplay = nullptr;
std::mutex geometryMutex;
PreviewGeometry geometry;

void DrawOnStockDisplay(void *, uint32_t width, uint32_t height)
{
	PreviewGeometry view;
	{
		const std::lock_guard guard(geometryMutex);
		view = geometry;
	}
	OBSSourceAutoRelease background = obs_weak_source_get_source(view.background);
	obs_video_info video;
	const int availableWidth = int(width) - 2 * PreviewBorder;
	const int availableHeight = int(height) - 2 * PreviewBorder;
	if (!background || availableWidth <= 0 || availableHeight <= 0 || !obs_get_video_info(&video) ||
	    !video.base_width || !video.base_height)
		return;

	int x, y;
	if (view.fixed) {
		GetCenterPosFromFixedScale(video.base_width, video.base_height, availableWidth, availableHeight, x, y,
					   view.scale);
		x += view.scrollX;
		y += view.scrollY;
	} else {
		GetScaleAndCenterPos(video.base_width, video.base_height, availableWidth, availableHeight, x, y, view.scale);
	}

	gs_projection_push();
	gs_viewport_push();
	gs_ortho(0, float(video.base_width), 0, float(video.base_height), -100, 100);
	gs_set_viewport(x + PreviewBorder, y + PreviewBorder, int(float(video.base_width) * view.scale),
			int(float(video.base_height) * view.scale));
	Draw(background);
	gs_viewport_pop();
	gs_projection_pop();
}

void RefreshStockPreview()
{
	if (!preview)
		return;
	auto *widget = static_cast<OBSBasicPreview *>(preview.data());
	auto *display = widget->GetDisplay();
	if (display != previewDisplay) {
		// The widget owns the old display and has already destroyed it.
		previewDisplay = display;
		if (display)
			obs_display_add_draw_callback(display, DrawOnStockDisplay, nullptr);
	}
	OBSSourceAutoRelease background = obs_frontend_get_current_preview_scene();
	OBSWeakSourceAutoRelease weak = background ? obs_source_get_weak_source(background) : nullptr;
	const std::lock_guard guard(geometryMutex);
	geometry = {weak.Get(), widget->GetScalingAmount(), widget->GetScrollX(), widget->GetScrollY(),
		    widget->IsFixedScaling()};
}

void StartStockPreview()
{
	// These are OBS frontend classes, so only use the layout with the exact verified executable.
	QFile executable(QCoreApplication::applicationFilePath());
	QCryptographicHash hash(QCryptographicHash::Sha256);
	if (!executable.open(QIODevice::ReadOnly) || !hash.addData(&executable) ||
	    hash.result().toHex() != DSK_STOCK_OBS_SHA256 || QByteArrayView(qVersion()) != QT_VERSION_STR)
		return;
	auto *main = static_cast<QWidget *>(obs_frontend_get_main_window());
	if (!main)
		return;
	for (auto *child : main->findChildren<QWidget *>(QStringLiteral("preview"))) {
		if (child->inherits("OBSBasicPreview")) {
			preview = child;
			break;
		}
	}
	if (!preview)
		return;
	refresh = std::make_unique<QTimer>();
	QObject::connect(refresh.get(), &QTimer::timeout, RefreshStockPreview);
}

void DetachStockPreview()
{
	if (preview && previewDisplay && static_cast<OBSBasicPreview *>(preview.data())->GetDisplay() == previewDisplay)
		obs_display_remove_draw_callback(previewDisplay, DrawOnStockDisplay, nullptr);
	previewDisplay = nullptr;
	const std::lock_guard guard(geometryMutex);
	geometry = {};
}

void SetStockPreviewActive(bool active)
{
	if (!refresh || refresh->isActive() == active)
		return;
	if (active) {
		RefreshStockPreview();
		refresh->start(16);
	} else {
		refresh->stop();
		DetachStockPreview();
	}
}
#endif
} // namespace

void Start()
{
#ifdef _WIN32
	const HMODULE host = GetModuleHandleW(nullptr);
	const auto connect = reinterpret_cast<DskPreviewSetRenderer>(GetProcAddress(host, DskPreviewHookExport));
	if (connect && connect(DskPreviewHookVersion, Draw))
		setRenderer = connect;
#endif
#ifdef DSK_STOCK_OBS_SHA256
	if (!setRenderer)
		StartStockPreview();
#endif
}

void Stop()
{
	if (setRenderer) {
		setRenderer(DskPreviewHookVersion, nullptr);
		setRenderer = nullptr;
	}
#ifdef DSK_STOCK_OBS_SHA256
	SetStockPreviewActive(false);
	refresh.reset();
	preview.clear();
#endif

	decltype(keys) previous;
	{
		const std::lock_guard guard(keysMutex);
		previous.swap(keys);
	}
	for (const auto &[owner, key] : previous)
		obs_source_dec_showing(key.source);
}

bool IsAvailable()
{
#ifdef DSK_STOCK_OBS_SHA256
	if (preview)
		return true;
#endif
	return setRenderer != nullptr;
}

void Set(const void *keyer, int channel, obs_source_t *source)
{
	if (!IsAvailable())
		return;
	if (channel < 1 || channel >= MAX_CHANNELS || (source && obs_source_removed(source)))
		source = nullptr;
	{
		const std::lock_guard guard(keysMutex);
		const auto current = keys.find(keyer);
		if (current != keys.end() && current->second.source == source) {
			current->second.channel = channel;
			return;
		}
	}

	if (source)
		obs_source_inc_showing(source);

	OBSSource previous;
#ifdef DSK_STOCK_OBS_SHA256
	bool hasLayers;
#endif
	{
		const std::lock_guard guard(keysMutex);
		auto current = keys.find(keyer);
		if (current != keys.end()) {
			previous = std::move(current->second.source);
			keys.erase(current);
		}
		if (source)
			keys.emplace(keyer, Key{channel, source});
#ifdef DSK_STOCK_OBS_SHA256
		hasLayers = !keys.empty();
#endif
	}
	if (previous)
		obs_source_dec_showing(previous);
#ifdef DSK_STOCK_OBS_SHA256
	SetStockPreviewActive(hasLayers);
#endif
}
} // namespace DskPreview
