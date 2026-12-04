#pragma once

struct obs_source;

namespace DskPreview {
void Start();
void Stop();
bool IsAvailable();
void Set(const void *keyer, int channel, obs_source *source);
} // namespace DskPreview
