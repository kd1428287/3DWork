#pragma once
#include "CameraTypes.h"
#include "CameraSmoothing.h"
#include "LockOnAim.h"
#include "Application/Definitions/Camera/CameraProfile.h"

// ============================================================
// カメラの追従ロジック(通常カメラ=「リグ」の姿勢を生成する)。
// コンポーネントではなく、CameraComponentが所有する部品。GameObjectには依存しない。
//
// 旧CameraFollowComponentからの変更点:
//   ・設定はCameraProfileをそのまま保持する(旧: ApplyProfile→約17個のsetter→約25個のメンバ)。
//   ・視線(AimState)の保持者はCameraComponent。Solve()に参照で渡し、
//     ロック中だけここで書き換える(旧: Orbitを直接書き換え、入力抑制フラグも立てていた)。
//   ・ズーム倍率・ロック注視点・追従対象の座標は、すべてInputで受け取る
//     (旧: GetComponentで兄弟/対象のコンポーネントを探していた)。
//   ・固定角カメラ(followRotation=false)は廃止(使用されていなかった)。
//
// 設計の要点(旧から変更なし):
//   ・視線の真実はAimState(yaw/pitch)の1つだけ。ロックON/OFFで角度のコピーは不要。
//   ・位置は通常時もロック時も同じ式(EvaluateArm)で求める。
//     モードで変わるのはaimとArmParamsの目標値だけで、ArmParamsは毎フレーム平滑化する。
//   ・距離 = clamp(基準距離 × ズーム倍率 + ボス引き, 最小, 最大)。ボス引きはロック中のみ。
// ============================================================
class CameraFollowSolver {
public:
	struct Input {
		Math::Vector3 targetPoint = Math::Vector3::Zero; // 追従対象の注視点(ワールド)
		const LockOnAim* lock = nullptr;                  // ロック中のみ非null
		float zoomScale = 1.0f;
	};

	// プロファイルを適用する。実行中に呼んでよい(距離・高さ・肩越し・注視・FOVは
	// ArmParamsの平滑化で滑らかに遷移するので、切り替えで視点が飛ばない)。
	void SetProfile(const CameraProfile& profile) {
		profile_ = profile;

		minDistance_ = std::min(profile.minDistance, profile.maxDistance);
		maxDistance_ = std::max(profile.minDistance, profile.maxDistance);

		const CameraLockOnProfile& lock = profile.lockOn;
		const float pitchA = CameraMath::DegToRad(lock.pitchMinDeg);
		const float pitchB = CameraMath::DegToRad(lock.pitchMaxDeg);
		lockPitchMin_ = std::min(pitchA, pitchB);
		lockPitchMax_ = std::max(pitchA, pitchB);
		lockYawBias_ = CameraMath::DegToRad(lock.yawBiasDeg);
		lockBasePitch_ = CameraMath::DegToRad(lock.basePitchDeg);
		lockPitchFollow_ = std::clamp(lock.pitchFollow, 0.0f, 1.0f);
		focusHorizontal_ = std::clamp(lock.focusHorizontal, 0.0f, 1.0f);
		focusVertical_ = std::clamp(lock.focusVertical, 0.0f, 1.0f);
		bossMaxPullback_ = std::max(0.0f, profile.boss.maxPullback);
	}

	const CameraProfile& GetProfile() const { return profile_; }

	// 視線のpitchの限界(ロック中の書き戻しで使う。入力による視点操作の限界と同じ値を渡す)
	void SetAimPitchLimits(float minPitch, float maxPitch) {
		aimMinPitch_ = std::min(minPitch, maxPitch);
		aimMaxPitch_ = std::max(minPitch, maxPitch);
	}

	// 次のSolveでアンカーを対象へ即座に合わせる(初回取得時など、遠くから飛んでくるのを防ぐ)
	void SnapAnchor() { anchorInitialized_ = false; }

	// 視線を外部から書き換えた(AdoptAim等)ときに、ロック旋回の速度を捨てる
	void ResetAimVelocity() {
		yawVelocity_ = 0.0f;
		pitchVelocity_ = 0.0f;
	}

	// 直近のSolveでロック中だったか(CameraComponentが入力の可否を決めるのに使う)
	bool IsLocked() const { return locked_; }

	// ロック対象がILockOnAimSourceを持たない場合の注視点Yずらし量(フォールバック用)
	float GetLockFallbackOffsetY() const { return profile_.lockOn.targetOffsetY; }

	// ---------------------------------------------------------------
	// 毎フレームの姿勢生成。deltaTimeはカメラ用の時間(0なら停止)。
	// aimは入出力: ロック中だけ対象方向へ書き換える。通常時は読むだけ。
	// ---------------------------------------------------------------
	CameraPose Solve(const Input& input, AimState& aim, float deltaTime) {
		UpdateAnchor(input.targetPoint, deltaTime);

		locked_ = (input.lock != nullptr);
		if (locked_) {
			DriveLockAim(aim, *input.lock, deltaTime);
			aim.yaw = std::remainder(aim.yaw, CameraMath::kTwoPi);
			aim.pitch = std::clamp(aim.pitch, aimMinPitch_, aimMaxPitch_);
			UpdateFocusPoint(input.lock->point, deltaTime);
		}
		else {
			lockYawValid_ = false;
			yawVelocity_ = 0.0f;
			pitchVelocity_ = 0.0f;
			focusValid_ = false; // 値(focusPoint_)は、解除後の振り戻しのため残す
		}

		UpdateParams(input.lock, input.zoomScale, deltaTime);

		CameraPose pose = EvaluateArm(easedAnchor_, aim, params_);

		// 注視点を向く補正(ロック中のみ。解除時はlookAtBlendが0へ戻り、腕と平行な視線に滑らかに戻る)
		if (params_.lookAtBlend > kLookAtEpsilon) {
			ApplyLookAt(pose);
		}
		return pose;
	}

private:
	// ---------------------------------------------------------------
	// アンカー(オービット操作の影響を受けない、ターゲット自体の移動だけをイージングした基準点)
	// ---------------------------------------------------------------
	void UpdateAnchor(const Math::Vector3& targetPoint, float deltaTime) {
		if (!anchorInitialized_) {
			easedAnchor_ = targetPoint;
			anchorInitialized_ = true;
			return;
		}

		const float horizontalT = (profile_.followEaseSpeed > 0.0f) ? (1.0f - std::exp(-profile_.followEaseSpeed * deltaTime)) : 1.0f;
		const float verticalT = (profile_.followEaseSpeedVertical > 0.0f) ? (1.0f - std::exp(-profile_.followEaseSpeedVertical * deltaTime)) : 1.0f;

		easedAnchor_.x += (targetPoint.x - easedAnchor_.x) * horizontalT;
		easedAnchor_.y += (targetPoint.y - easedAnchor_.y) * verticalT;
		easedAnchor_.z += (targetPoint.z - easedAnchor_.z) * horizontalT;
	}

	// ---------------------------------------------------------------
	// ロック中の視線の駆動
	//   yaw  : アンカー→対象の水平方向へ向ける
	//   pitch: 基準の見下ろし角 − 対象の高低差の角度×lockPitchFollow_
	// 対象との水平距離が近すぎるときは、yawを更新せず直前の値を保つ
	// (足元に潜られたときに向きが激しく反転しないように)。
	// ---------------------------------------------------------------
	void DriveLockAim(AimState& aim, const LockOnAim& lockAim, float deltaTime) {
		const Math::Vector3 toTarget = lockAim.point - easedAnchor_;
		const float horizontalLen = std::sqrt(toTarget.x * toTarget.x + toTarget.z * toTarget.z);

		if (horizontalLen > kMinLockHorizontalDistance) {
			lockYaw_ = std::atan2(toTarget.x, toTarget.z);
			lockYawValid_ = true;
		}
		else if (!lockYawValid_) {
			lockYaw_ = aim.yaw; // ロック開始時点から近すぎる: 今の向きを保つ
			lockYawValid_ = true;
		}

		const float angleToTarget = std::atan2(toTarget.y, std::max(horizontalLen, kMinLockHorizontalDistance));
		const float desiredPitch = std::clamp(lockBasePitch_ - angleToTarget * lockPitchFollow_, lockPitchMin_, lockPitchMax_);

		const float turnTime = profile_.lockOn.turnSmoothTime;
		aim.yaw = CameraMath::SmoothDampAngle(aim.yaw, lockYaw_, yawVelocity_, turnTime, deltaTime);
		aim.pitch = CameraMath::SmoothDamp(aim.pitch, desiredPitch, pitchVelocity_, turnTime, deltaTime);
	}

	// ---------------------------------------------------------------
	// 腕のパラメータ(距離/アンカー高さ/yaw偏り/肩/注視/FOV)を目標値へ平滑化する
	// ---------------------------------------------------------------
	void UpdateParams(const LockOnAim* lockAim, float zoomScale, float deltaTime) {
		const bool locked = (lockAim != nullptr);
		const CameraLockOnProfile& lock = profile_.lockOn;

		float distance = profile_.distance * zoomScale;
		if (locked) distance += ComputeBossPullback(lockAim->framingRadius);
		distance = std::clamp(distance, minDistance_, maxDistance_);

		ArmParams goal;
		goal.distance = distance;
		goal.anchorOffsetY = locked ? lock.anchorOffsetY : 0.0f;
		goal.yawBias = locked ? lockYawBias_ : 0.0f;
		goal.shoulder = locked ? lock.shoulder : 0.0f;
		goal.lookAtBlend = (locked && (focusHorizontal_ > 0.0f || focusVertical_ > 0.0f)) ? 1.0f : 0.0f;
		goal.fov = profile_.fov;

		if (!paramsInitialized_) {
			params_ = goal;
			paramsInitialized_ = true;
			return;
		}

		const float t = profile_.paramSmoothTime;
		params_.distance = CameraMath::SmoothDamp(params_.distance, goal.distance, velocity_.distance, t, deltaTime);
		params_.anchorOffsetY = CameraMath::SmoothDamp(params_.anchorOffsetY, goal.anchorOffsetY, velocity_.anchorOffsetY, t, deltaTime);
		params_.yawBias = CameraMath::SmoothDamp(params_.yawBias, goal.yawBias, velocity_.yawBias, t, deltaTime);
		params_.shoulder = CameraMath::SmoothDamp(params_.shoulder, goal.shoulder, velocity_.shoulder, t, deltaTime);
		params_.lookAtBlend = CameraMath::SmoothDamp(params_.lookAtBlend, goal.lookAtBlend, velocity_.lookAtBlend, t, deltaTime);
		params_.fov = CameraMath::SmoothDamp(params_.fov, goal.fov, velocity_.fov, t, deltaTime);
	}

	// ---------------------------------------------------------------
	// 注視点(対象のレティクル)を滑らかに追う。ロック開始の最初の1フレームは即座に合わせる。
	// ---------------------------------------------------------------
	void UpdateFocusPoint(const Math::Vector3& point, float deltaTime) {
		if (!focusValid_) {
			focusPoint_ = point;
			focusVelocity_[0] = focusVelocity_[1] = focusVelocity_[2] = 0.0f;
			focusValid_ = true;
			return;
		}
		const float t = profile_.lockOn.focusSmoothTime;
		focusPoint_.x = CameraMath::SmoothDamp(focusPoint_.x, point.x, focusVelocity_[0], t, deltaTime);
		focusPoint_.y = CameraMath::SmoothDamp(focusPoint_.y, point.y, focusVelocity_[1], t, deltaTime);
		focusPoint_.z = CameraMath::SmoothDamp(focusPoint_.z, point.z, focusVelocity_[2], t, deltaTime);
	}

	// カメラの視線を、プレイヤー(アンカー)と注視点の間の点へ向ける。
	// 位置(腕+肩越し)は変えず、回転だけをlookAtBlendの割合で差し替える。
	// AimState(視線の保持形式)は変えないので、解除後の視点操作にも影響しない。
	void ApplyLookAt(CameraPose& pose) const {
		const Math::Vector3 base(easedAnchor_.x, easedAnchor_.y + params_.anchorOffsetY, easedAnchor_.z);
		const Math::Vector3 focus(
			CameraMath::Lerp(base.x, focusPoint_.x, focusHorizontal_),
			CameraMath::Lerp(base.y, focusPoint_.y, focusVertical_),
			CameraMath::Lerp(base.z, focusPoint_.z, focusHorizontal_));

		const Math::Vector3 toFocus = focus - pose.position;
		if (toFocus.LengthSquared() <= 1e-6f) return;

		const AimState look = AimFromViewDirection(toFocus);
		const Math::Quaternion lookRotation = Math::Quaternion::CreateFromYawPitchRoll(look.yaw, look.pitch, 0.0f);
		pose.rotation = Math::Quaternion::Slerp(pose.rotation, lookRotation, std::clamp(params_.lookAtBlend, 0.0f, 1.0f));
	}

	// ボス引き: framingRadiusが基準を超えた分だけgain倍して距離に足す(最大maxPullback)。
	float ComputeBossPullback(float framingRadius) const {
		return std::clamp((framingRadius - profile_.boss.refRadius) * profile_.boss.gain, 0.0f, bossMaxPullback_);
	}

	// 各ArmParamsの平滑化速度(0初期化のため、ArmParamsとは別型にしている)
	struct ArmVelocity {
		float distance = 0.0f;
		float anchorOffsetY = 0.0f;
		float yawBias = 0.0f;
		float shoulder = 0.0f;
		float lookAtBlend = 0.0f;
		float fov = 0.0f;
	};

	static constexpr float kMinLockHorizontalDistance = 0.5f; // これ未満ではロックのyawを更新しない(m)
	static constexpr float kLookAtEpsilon = 0.001f;

	// 設定(SetProfileで計算済みの派生値を含む)
	CameraProfile profile_;
	float minDistance_ = 1.5f;
	float maxDistance_ = 30.0f;
	float lockPitchMin_ = -1.2f;
	float lockPitchMax_ = 1.2f;
	float lockYawBias_ = 0.0f;
	float lockBasePitch_ = 0.15f;
	float lockPitchFollow_ = 0.5f;
	float focusHorizontal_ = 0.0f;
	float focusVertical_ = 0.0f;
	float bossMaxPullback_ = 6.0f;
	float aimMinPitch_ = -1.2f;
	float aimMaxPitch_ = 1.2f;

	// 状態
	Math::Vector3 easedAnchor_ = Math::Vector3::Zero;
	bool anchorInitialized_ = false;

	float lockYaw_ = 0.0f;
	bool lockYawValid_ = false;
	float yawVelocity_ = 0.0f;
	float pitchVelocity_ = 0.0f;

	ArmParams params_;
	ArmVelocity velocity_;
	bool paramsInitialized_ = false;
	bool locked_ = false;

	Math::Vector3 focusPoint_ = Math::Vector3::Zero; // 平滑化済みの注視点(ワールド)
	float focusVelocity_[3] = { 0.0f, 0.0f, 0.0f };
	bool focusValid_ = false;
};
