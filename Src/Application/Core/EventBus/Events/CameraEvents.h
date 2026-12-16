#pragma once

#include "Event.h"
#include "Application/Definitions/Camera/CameraShakeId.h"

namespace Events
{
	// カメラシェイクの発生イベント。presetIdはcamera_shake_presets.jsonの名前(CameraShakeId("名前"))。
	struct CameraShake : public Event
	{
		float trauma = 0.f;
		uint32_t presetId = kDefaultShakePresetId;
	};

	// Publishヘルパー
	inline void PublishCameraShake(EventBus& bus, const float& trauma, uint32_t presetId = kDefaultShakePresetId)
	{
		CameraShake e;
		e.trauma = trauma;
		e.presetId = presetId;
		bus.Publish(e);
	}
}
