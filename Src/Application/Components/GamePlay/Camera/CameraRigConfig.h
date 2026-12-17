#pragma once
#include <string>
#include "CameraCollisionSolver.h"

// 視点操作(マウス)の設定。
struct CameraOrbitParams
{
	float sensitivity = 0.0025f; // ピクセル移動量→ラジアンの変換係数
	float minPitch = -1.2f;      // 見下ろしの限界(約-69度)
	float maxPitch = 1.2f;       // 見上げの限界(約+69度)
	bool invertPitch = true;     // マウスを上に動かしたときの見上げ/見下ろしの向き
};

// ズームの設定。
struct CameraZoomParams
{
	float minScale = 0.4f;
	float maxScale = 2.0f;
	float inputSensitivity = 0.1f; // 入力1単位あたりの変化の強さ
};

// ============================================================
// カメラの構成設定。追従対象は含まない
// (対象は、CameraComponentがシーン内のCameraTargetComponentから決める)。
//
// 距離・FOV・ロック中の構図などは、ここではなくcamera_profiles.json(CameraProfile)で決める。
// ここにあるのは、プロファイルの対象外の設定だけ。
// ============================================================
struct CameraRigConfig
{
	// このカメラが追うCameraTargetComponentのcameraId(通常は0)
	int cameraId = 0;

	// camera_profiles.jsonのパス。空ならCameraFactory側の既定パスを使う。
	std::string profilePath;

	// プロファイルを読み込めなかった場合の基準距離
	float fallbackDistance = 3.5f;

	// 追従対象がある間の、対象の再走査間隔(秒)。0以下で毎フレーム。
	// 対象が無い間は常に毎フレーム走査する。
	float targetRescanInterval = 0.5f;

	// 対象を初めて取得したとき、視線を対象の背後へ合わせるか
	bool alignAimOnAcquire = false;

	CameraOrbitParams orbit;
	CameraZoomParams zoom;
	CameraCollisionParams collision;

	// camera_shake_presets.jsonのパス。空ならシェイクは組み込みの既定値だけで動く。
	std::string shakePresetPath;
};
