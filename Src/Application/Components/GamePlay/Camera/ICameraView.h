#pragma once

// ============================================================
// 「今のカメラの見え方」を読み取るための窓口。
// PlayerLockOnComponentなどゲームプレイ側は、CameraComponentの型ではなく
// これだけを見る。
//
// 返す値はすべて「シェイク適用前」の姿勢に基づく。
// (シェイクで移動方向やロック選定がぶれないようにするため)
// ============================================================
class ICameraView {
public:
	virtual ~ICameraView() = default;

	// カメラ位置(シェイク前)
	virtual Math::Vector3 GetViewPosition() const = 0;

	// カメラが実際に向いている方向(正規化済み)。
	// TransformComponent::GetForward()のような「符号の逆転」は無い。
	virtual Math::Vector3 GetViewDirection() const = 0;

	// 移動入力(ローカル軸)をワールドへ変換するときの基準yaw。
	// イベントカメラ中も「通常カメラ側のyaw」を返し、操作基準がぶれないようにする。
	virtual float GetMovementYaw() const = 0;
};
