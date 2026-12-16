#pragma once
#include <cstdint>

// シェイクのプリセット名からIDを作る(FNV-1a)。例: CameraShakeId("heavy_hit")
constexpr uint32_t CameraShakeId(const char* name) {
	uint32_t hash = 2166136261u;
	for (; *name != '\0'; ++name) {
		hash = (hash ^ static_cast<uint8_t>(*name)) * 16777619u;
	}
	return hash;
}

// 未指定/未登録のときに使うプリセットのID(JSONの"default")
inline constexpr uint32_t kDefaultShakePresetId = CameraShakeId("default");
