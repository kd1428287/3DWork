#pragma once

// ============================================================
// ロック対象が「カメラに見せたい情報」。
// カメラは対象のTransformや内部実装を直接見ず、これだけを使う。
// ============================================================
struct LockOnAim {
	// 注視点(ボーンのワールド位置、またはルート位置+オフセット)
	Math::Vector3 point = Math::Vector3::Zero;

	// 画角に収めたい大きさの目安(メートル、半径)。
	// カメラの引き量の算出に使う。0なら引かない。
	float framingRadius = 0.0f;
};

class ILockOnAimSource {
public:
	virtual ~ILockOnAimSource() = default;
	virtual bool TryGetAim(LockOnAim& out) const = 0;
};
