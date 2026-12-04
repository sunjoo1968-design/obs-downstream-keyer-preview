#pragma once

#include <cstdint>

struct obs_source;

constexpr uint32_t DskPreviewHookVersion = 1;
constexpr char DskPreviewHookExport[] = "obs_sunjoo_set_dsk_preview_renderer";
using DskPreviewDraw = void (*)(obs_source *background);
using DskPreviewSetRenderer = bool (*)(uint32_t version, DskPreviewDraw draw);
