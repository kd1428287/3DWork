#pragma once
#include "Application/Components/GamePlay/Camera/CameraSmoothing.h"

// ============================================================
// カメラの「振る舞い」を表す設定のまとまり(解決済みプロファイル)。
//
// 設計方針:
//   ・値は「全項目が値を持つ」完成形。既定値は、CameraFollowComponentの
//     既定値と同じにしてある(何も設定しなければ従来どおりの挙動)。
//   ・角度は度(degree)で持つ。ラジアンへの変換はApplyProfile()の1か所で行う。
//     JSONに書く値が読みやすく、単位の取り違えが起きにくい。
//   ・被写体固有の値(プレイヤーの目の高さ、ボスの狙い位置・大きさなど)は
//     ここに含めない。それらは被写体側のデータに置く。
//   ・JSONのキー名は、各メンバー名と同じにする想定(ステップ2のローダーで使用)。
//     継承(extends)や部分上書きは、ローダー側で解決してからこの構造体に落とす。
// ============================================================

// ロック中の構え
struct CameraLockOnProfile {
	float turnSmoothTime = 0.15f;                 // 対象へ向き直る速さ(秒)。小さいほど機敏
	float basePitchDeg = CameraMath::RadToDeg(0.15f); // 基準の見下ろし角(度)
	float pitchFollow = 0.5f;                     // 対象との高低差を視線に反映する度合い(0..1)
	float pitchMinDeg = CameraMath::RadToDeg(-1.2f);  // 見上げの限界(度)
	float pitchMaxDeg = CameraMath::RadToDeg(1.2f);   // 見下ろしの限界(度)
	float yawBiasDeg = 0.0f;                      // 視線ごと回す左右の偏り(度)
	float anchorOffsetY = -0.4f;                  // 追従の中心の上下ずらし(m、負で下げる)
	float shoulder = 0.0f;                        // 肩越しの横ずらし(m、正でカメラが右へ寄る)
	float focusHorizontal = 0.0f;                 // 注視の重み(左右)。0=プレイヤーが画面中央
	float focusVertical = 0.0f;                   // 注視の重み(上下)
	float focusSmoothTime = 0.12f;                // 注視点の追従の滑らかさ(秒)
	float targetOffsetY = 1.5f;                   // LockOnTargetを持たない対象の注視点の高さ(フォールバック)
};

// ボス引き: framingRadiusが標準サイズを超える敵のとき、ロック中だけ距離を足す
//   引き量 = clamp((framingRadius - refRadius) * gain, 0, maxPullback)
struct CameraBossPullbackProfile {
	float refRadius = 1.5f;
	float gain = 1.0f;
	float maxPullback = 6.0f;
};

struct CameraProfile {
	// 基本の構え
	float distance = 5.0f;          // 基準距離(ズーム倍率1.0、ボス引き無し)
	float minDistance = 1.5f;       // ズーム/ボス引きを含めた最終距離の下限
	float maxDistance = 30.0f;      // 同、上限
	float fov = 60.0f;              // 度
	bool followRotation = true;     // falseなら位置だけ追従し、向きは固定

	// 追従と遷移
	float followEaseSpeed = 8.0f;           // プレイヤーの水平移動への追従の速さ(0以下で即時)
	float followEaseSpeedVertical = 0.0f;   // 垂直方向(0=イージングなし)
	float paramSmoothTime = 0.15f;          // 距離・高さ・肩越し・注視の遷移の滑らかさ(秒)

	CameraLockOnProfile lockOn;
	CameraBossPullbackProfile boss;
};
