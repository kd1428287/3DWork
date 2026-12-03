#pragma once

// 旧Prefabのparams互換のためだけに残す(演出は被弾側のFeedbackコンポーネントへ移った)。登録側を整理したら削除する。
#include "Application/Definitions/Character/Common/CombatData.h"

// パリィ時だけ、攻撃側データのカメラシェイク/ヒットストップ/歪みを上書きする共通演出。
struct ParryFeedbackConfig
{
	bool  enableCameraShake = true;
	float cameraShakeIntensity = 0.6f;
	bool  enableHitStop = true;
	float hitStopDurationSeconds = 0.08f;
	bool  enableDistortion = true;
};

// カメラシェイクの性格。CameraShakeSettingイベントへそのまま渡す。
struct CameraShakeProfile
{
	float perSecond = 1.5f;
	float frequency = 12.0f;
	Math::Vector3 posAmplitude = { 0.05f, 0.05f, 0.0f };
	Math::Vector3 rotAmplitude = { 0.1f, 0.1f, 0.15f };
};

struct HitFeedbackConfig
{
	ParryFeedbackConfig parry;
	CameraShakeProfile hitShake;
	CameraShakeProfile parryShake{ 6.0f, 25.0f, { 0.04f, 0.04f, 0.0f }, { 0.06f, 0.06f, 0.08f } };
};
