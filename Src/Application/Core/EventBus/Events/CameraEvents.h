#pragma once

#include "Event.h"
#include "Application/Definitions/Camera/CameraShakeId.h"

class CameraTargetComponent;

namespace Events
{
	// カメラシェイクの発生イベント。presetIdはcamera_shake_presets.jsonの名前(CameraShakeId("名前"))。
	struct CameraShake : public Event
	{
		float trauma = 0.f;
		uint32_t presetId = kDefaultShakePresetId;
	};

	// カメラ追従対象の生成・優先度/cameraId変更の通知(シーンバス)。
	// targetはPublish中のみ有効。受け手は保持せず、必要ならHandleへ変換する。
	struct CameraTargetChanged : public Event
	{
		CameraTargetComponent* target = nullptr;
	};

	// Publishヘルパー
	inline void PublishCameraShake(EventBus& bus, const float& trauma, uint32_t presetId = kDefaultShakePresetId)
	{
		CameraShake e;
		e.trauma = trauma;
		e.presetId = presetId;
		bus.Publish(e);
	}

	inline void PublishCameraTargetChanged(EventBus& bus, CameraTargetComponent* target)
	{
		CameraTargetChanged e;
		e.target = target;
		bus.Publish(e);
	}
}
