#pragma once
#include "CameraTypes.h"
#include "CameraSmoothing.h"
#include "Application/Definitions/Character/Common/CameraProfile.h"
#include "CameraTargetComponent.h"
#include "CameraOrbitComponent.h"
#include "CameraZoomComponent.h"
#include "LockOnAim.h"
#include "../Character/Enemy/LockOnTargetComponent.h" // ロック注視点の取得元(下のFindLockAimSource参照)
#include "../../Tags/ICameraTarget.h"

// ============================================================
// カメラの追従ロジック(通常カメラ=「リグ」の姿勢を生成する)。
//
// 設計の要点:
//   ・視線の真実はAimState(yaw/pitch)の1つだけ。
//       通常時 : CameraOrbitComponentがマウス入力で更新する
//       ロック時: このコンポーネントが対象方向へ滑らかに向ける(入力は無効)
//     どちらもOrbit側のAimStateを書き換えるだけなので、ロックON/OFFで
//     角度のコピーや同期処理は要らない(姿勢が連続する)。
//   ・位置は通常時もロック時も同じ式(EvaluateArm)で求める。
//     モードで変わるのはaimとArmParams(距離/アンカー高さ/yaw偏り)の目標値だけで、
//     ArmParamsは毎フレーム目標値へ平滑化する。位置の飛びを吸収する
//     専用のイージング(旧positionEaseOffset_)は不要。
//   ・Transformには触らない。姿勢(CameraPose)を返すだけ(書き込みはCameraComponent)。
//
// 距離の決まり方:
//   距離 = clamp(基準距離 × ズーム倍率 + ボス引き, 最小, 最大)
//   ボス引きはロック中だけ加算される(LockOnAim::framingRadiusから算出)。
// ============================================================
class CameraFollowComponent : public ComponentBase {
public:
	explicit CameraFollowComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override {
		transform_ = GetOwner()->GetComponent<TransformComponent>();

		// 以下は存在する場合のみ使う(いずれも任意)
		orbit_ = GetOwner()->GetComponent<CameraOrbitComponent>();
		zoom_ = GetOwner()->GetComponent<CameraZoomComponent>();
	}

	// ---------------------------------------------------------------
	// プロファイルの一括適用
	//   個別のsetterを並べる代わりに、CameraProfileをまとめて適用する窓口。
	//   角度(度)→ラジアンの変換はここだけで行う。
	//   実行中に呼んでもよい: 距離・高さ・肩越し・注視は、ArmParamsの平滑化で
	//   滑らかに遷移する(プロファイルの切り替えで視点が飛ばない)。
	//   ※ 個別のsetterは互換のため残している。プロファイル適用後に個別に上書きしてもよい。
	// ---------------------------------------------------------------
	void ApplyProfile(const CameraProfile& profile) {
		SetDistance(profile.distance);
		SetDistanceLimits(profile.minDistance, profile.maxDistance);
		SetFov(profile.fov);
		// SetFollowRotationは固定角の再取得を伴うので、値が変わるときだけ呼ぶ
		if (followRotation_ != profile.followRotation) SetFollowRotation(profile.followRotation);

		SetFollowEaseSpeed(profile.followEaseSpeed);
		SetFollowEaseSpeedVertical(profile.followEaseSpeedVertical);
		SetParamSmoothTime(profile.paramSmoothTime);

		const CameraLockOnProfile& lock = profile.lockOn;
		SetLockOnTurnSmoothTime(lock.turnSmoothTime);
		SetLockOnPitchLimits(CameraMath::DegToRad(lock.pitchMinDeg), CameraMath::DegToRad(lock.pitchMaxDeg));
		SetLockOnShoulderOffset(CameraMath::DegToRad(lock.yawBiasDeg), CameraMath::DegToRad(lock.basePitchDeg));
		SetLockOnPitchFollow(lock.pitchFollow);
		SetLockOnAnchorOffsetY(lock.anchorOffsetY);
		SetLockOnShoulder(lock.shoulder);
		SetLockOnFocus(lock.focusHorizontal, lock.focusVertical);
		SetLockOnFocusSmoothTime(lock.focusSmoothTime);
		SetLockOnTargetOffsetY(lock.targetOffsetY);

		SetBossPullback(profile.boss.refRadius, profile.boss.gain, profile.boss.maxPullback);
	}

	// ---------------------------------------------------------------
	// 設定
	// ---------------------------------------------------------------

	// 別オブジェクトのためHandleで受け取る
	void SetTarget(Handle<CameraTargetComponent> target) { target_ = target; }

	// 基準距離(ズーム倍率1.0、ボス引き無しのときの距離)
	void SetDistance(const float& distance) { cameraDistance_ = distance; }

	// ズーム/ボス引きを含めた最終距離の限界
	void SetDistanceLimits(float minDistance, float maxDistance) {
		minDistance_ = std::min(minDistance, maxDistance);
		maxDistance_ = std::max(minDistance, maxDistance);
	}

	// 通常カメラのFOV(度)
	void SetFov(float fov) { baseFov_ = fov; }

	// 追従対象の向きにもカメラを合わせたい場合はtrue(三人称カメラ等)。
	// falseの場合、位置だけ追従し、向きは最初に取得した固定の向きを保つ。
	void SetFollowRotation(bool follow) {
		followRotation_ = follow;
		fixedRotationCaptured_ = false;
	}

	// ターゲット自体の水平方向(XZ)移動に対する追従イージング速度(オービット操作には影響しない)
	void SetFollowEaseSpeed(float speed) { followEaseSpeed_ = speed; }

	// ターゲット自体の垂直方向(Y)移動に対する追従イージング速度。デフォルト0=イージングなしで即座に追従(浮遊感対策)
	void SetFollowEaseSpeedVertical(float speed) { followEaseSpeedVertical_ = speed; }

	// 距離/アンカー高さ/yaw偏り/FOVの目標値への追従の速さ(秒、小さいほど素早い)。
	// ズーム操作・ロックON/OFF・ボスへのロック切り替えの遷移の滑らかさを決める。
	void SetParamSmoothTime(float seconds) { paramSmoothTime_ = seconds; }

	// 【互換】旧イージング秒数API。ArmParamsの平滑化時間に換算して使う
	// (旧: EaseOutCubicの全体時間 / 新: 臨界減衰の収束目安時間)。
	void SetPositionEaseDuration(float duration) { paramSmoothTime_ = duration * 0.4f; }

	// --- ロック中 ---

	// ロック中、対象方向へ向き直る速さ(秒、小さいほど素早い)
	void SetLockOnTurnSmoothTime(float seconds) { lockTurnSmoothTime_ = seconds; }

	// 【互換】旧API(rad/s)。1/speedを平滑化時間として使う。
	void SetLockOnTurnSpeed(float speed) { lockTurnSmoothTime_ = (speed > 0.0f) ? (1.0f / speed) : 0.0f; }

	// ロック中の見上げ/見下ろしの限界
	void SetLockOnPitchLimits(float minPitch, float maxPitch) {
		lockPitchMin_ = std::min(minPitch, maxPitch);
		lockPitchMax_ = std::max(minPitch, maxPitch);
	}

	// ロック中の構え。yawBias: 左右の偏り(肩越し)、basePitch: 基準の見下ろし角。
	void SetLockOnShoulderOffset(float yawBias, float basePitch) {
		lockOnYawBias_ = yawBias;
		lockBasePitch_ = basePitch;
	}

	// ロック中の肩越し構え。カメラをプレイヤーの横(右が正)へmetersだけずらす。
	// これだけだとプレイヤーは画面の左へ寄り、注視はそのまま(アンカー基準)になる。
	// 「対象を画面中央付近に置いてプレイヤーを横にずらす」構図にするには、
	// SetLockOnFocusと併用する。
	void SetLockOnShoulder(float meters) { lockOnShoulder_ = meters; }

	// ロック中の注視。視線を、プレイヤー(0)と対象(1)の間の点へ向ける。
	//   horizontal: 左右方向の重み。1に近いほど対象が画面の中央に寄り、プレイヤーは横にずれる。
	//   vertical  : 上下方向の重み。大きいほど視線が対象の高さへ向く(巨大な敵の上部が入る)が、
	//               プレイヤーの足元が画面下へずれる。
	// 両方0(既定)なら従来どおり、プレイヤーが画面中央に固定される。
	void SetLockOnFocus(float horizontal, float vertical) {
		lockFocusHorizontal_ = std::clamp(horizontal, 0.0f, 1.0f);
		lockFocusVertical_ = std::clamp(vertical, 0.0f, 1.0f);
	}

	// 注視点(対象のレティクル)の追従の滑らかさ(秒)。アニメーションによる注視点の揺れを抑える。
	void SetLockOnFocusSmoothTime(float seconds) { lockFocusSmoothTime_ = seconds; }

	// 対象の高低差を視線に反映する度合い(0=反映しない、1=対象の高さへ完全に向ける)
	void SetLockOnPitchFollow(float follow) { lockPitchFollow_ = std::clamp(follow, 0.0f, 1.0f); }

	// ロック中のみ、追従の中心を上下にずらす量(負で下げる)
	void SetLockOnAnchorOffsetY(float offsetY) { lockOnAnchorOffsetY_ = offsetY; }

	// ロック対象がLockOnTargetComponentを持たない場合の注視点のYずらし量(フォールバック専用)
	void SetLockOnTargetOffsetY(float offsetY) { lockOnTargetOffsetY_ = offsetY; }

	// ボス引き: ロック中、framingRadiusがrefRadiusを超えた分だけgain倍して距離に足す(最大maxPullback)。
	void SetBossPullback(float refRadius, float gain, float maxPullback) {
		bossRefRadius_ = refRadius;
		bossPullbackGain_ = gain;
		bossMaxPullback_ = std::max(0.0f, maxPullback);
	}

	// イベントカメラ終了時などに、通常カメラの向きを指定姿勢の向きへ合わせる。
	void AdoptAim(const CameraPose& pose) {
		const AimState aim = AimFromViewDirection(ViewDirectionFromRotation(pose.rotation));
		WriteAim(aim);
		yawVelocity_ = 0.0f;
		pitchVelocity_ = 0.0f;
	}

	// ---------------------------------------------------------------
	// 毎フレームの姿勢生成。ターゲットが無ければfalse(outPoseは変更しない)。
	// deltaTimeはカメラ用の時間(0なら停止)。
	// ---------------------------------------------------------------
	bool Resolve(float deltaTime, CameraPose& outPose) {
		CameraTargetComponent* target = target_.Resolve();
		if (target == nullptr) return false;

		UpdateAnchor(target->GetFixationPoint(), deltaTime);

		// --- 視線 ---
		LockOnAim lockAim;
		const bool locked = TryGetLockAim(lockAim);

		AimState aim = ReadAim(target, locked);
		if (locked) {
			DriveLockAim(aim, lockAim, deltaTime);
			WriteAim(aim);
			if (orbit_ != nullptr) aim = orbit_->GetAim(); // Orbit側のクランプ後の値を使う
		}
		else {
			lockYawValid_ = false;
			yawVelocity_ = 0.0f;
			pitchVelocity_ = 0.0f;
		}
		if (orbit_ != nullptr) orbit_->SetInputSuppressed(locked);

		if (locked) UpdateFocusPoint(lockAim.point, deltaTime);
		else focusValid_ = false; // 値(focusPoint_)は、解除後の振り戻しのため残す

		// --- 腕のパラメータ ---
		UpdateParams(locked ? &lockAim : nullptr, deltaTime);

		// --- 姿勢 ---
		CameraPose pose = EvaluateArm(easedAnchor_, aim, params_);

		// 注視点を向く補正(ロック中のみ。解除時はlookAtBlendが0へ戻り、腕と平行な視線に滑らかに戻る)
		if (followRotation_ && params_.lookAtBlend > kLookAtEpsilon) {
			ApplyLookAt(pose);
		}

		if (!followRotation_) {
			// 向きを一切追従させない固定角カメラ: 位置だけ追従する
			if (!fixedRotationCaptured_ && transform_ != nullptr) {
				fixedRotation_ = transform_->GetRotation();
				fixedRotationCaptured_ = true;
			}
			pose.rotation = fixedRotation_;
		}

		outPose = pose;
		return true;
	}

private:
	// ---------------------------------------------------------------
	// アンカー(オービット操作の影響を受けない、ターゲット自体の移動だけを
	// イージングした基準点)
	// ---------------------------------------------------------------
	void UpdateAnchor(const Math::Vector3& targetPoint, float deltaTime) {
		if (!anchorInitialized_) {
			easedAnchor_ = targetPoint;
			anchorInitialized_ = true;
			return;
		}

		const float horizontalT = (followEaseSpeed_ > 0.0f) ? (1.0f - std::exp(-followEaseSpeed_ * deltaTime)) : 1.0f;
		const float verticalT = (followEaseSpeedVertical_ > 0.0f) ? (1.0f - std::exp(-followEaseSpeedVertical_ * deltaTime)) : 1.0f;

		easedAnchor_.x += (targetPoint.x - easedAnchor_.x) * horizontalT;
		easedAnchor_.y += (targetPoint.y - easedAnchor_.y) * verticalT;
		easedAnchor_.z += (targetPoint.z - easedAnchor_.z) * horizontalT;
	}

	// ---------------------------------------------------------------
	// 視線(AimState)の入出力
	// ---------------------------------------------------------------
	AimState ReadAim(CameraTargetComponent* target, bool locked) {
		if (orbit_ != nullptr) return orbit_->GetAim();

		// Orbitが無い構成: 通常時は追従対象の向きの背後から見る(旧挙動)
		if (!locked) {
			fallbackAim_ = AimFromViewDirection(ViewDirectionFromRotation(target->GetTargetRotation()));
		}
		return fallbackAim_;
	}

	void WriteAim(const AimState& aim) {
		if (orbit_ != nullptr) orbit_->SetAim(aim);
		else fallbackAim_ = aim;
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

		aim.yaw = CameraMath::SmoothDampAngle(aim.yaw, lockYaw_, yawVelocity_, lockTurnSmoothTime_, deltaTime);
		aim.pitch = CameraMath::SmoothDamp(aim.pitch, desiredPitch, pitchVelocity_, lockTurnSmoothTime_, deltaTime);
	}

	// ---------------------------------------------------------------
	// 腕のパラメータ(距離/アンカー高さ/yaw偏り/FOV)を目標値へ平滑化する
	// ---------------------------------------------------------------
	void UpdateParams(const LockOnAim* lockAim, float deltaTime) {
		const bool locked = (lockAim != nullptr);

		const float zoom = (zoom_ != nullptr) ? zoom_->GetZoomScale() : 1.0f;
		float distance = cameraDistance_ * zoom;
		if (locked) distance += ComputeBossPullback(lockAim->framingRadius);
		distance = std::clamp(distance, minDistance_, maxDistance_);

		ArmParams goal;
		goal.distance = distance;
		goal.anchorOffsetY = locked ? lockOnAnchorOffsetY_ : 0.0f;
		goal.yawBias = locked ? lockOnYawBias_ : 0.0f;
		goal.shoulder = locked ? lockOnShoulder_ : 0.0f;
		goal.lookAtBlend = (locked && (lockFocusHorizontal_ > 0.0f || lockFocusVertical_ > 0.0f)) ? 1.0f : 0.0f;
		goal.fov = baseFov_;

		if (!paramsInitialized_) {
			params_ = goal;
			paramsInitialized_ = true;
			return;
		}

		params_.distance = CameraMath::SmoothDamp(params_.distance, goal.distance, distanceVelocity_, paramSmoothTime_, deltaTime);
		params_.anchorOffsetY = CameraMath::SmoothDamp(params_.anchorOffsetY, goal.anchorOffsetY, anchorOffsetVelocity_, paramSmoothTime_, deltaTime);
		params_.yawBias = CameraMath::SmoothDamp(params_.yawBias, goal.yawBias, yawBiasVelocity_, paramSmoothTime_, deltaTime);
		params_.shoulder = CameraMath::SmoothDamp(params_.shoulder, goal.shoulder, shoulderVelocity_, paramSmoothTime_, deltaTime);
		params_.lookAtBlend = CameraMath::SmoothDamp(params_.lookAtBlend, goal.lookAtBlend, lookAtVelocity_, paramSmoothTime_, deltaTime);
		params_.fov = CameraMath::SmoothDamp(params_.fov, goal.fov, fovVelocity_, paramSmoothTime_, deltaTime);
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
		focusPoint_.x = CameraMath::SmoothDamp(focusPoint_.x, point.x, focusVelocity_[0], lockFocusSmoothTime_, deltaTime);
		focusPoint_.y = CameraMath::SmoothDamp(focusPoint_.y, point.y, focusVelocity_[1], lockFocusSmoothTime_, deltaTime);
		focusPoint_.z = CameraMath::SmoothDamp(focusPoint_.z, point.z, focusVelocity_[2], lockFocusSmoothTime_, deltaTime);
	}

	// カメラの視線を、プレイヤー(アンカー)と注視点の間の点へ向ける。
	// 位置(腕+肩越し)は変えず、回転だけをlookAtBlendの割合で差し替える。
	// AimState(視線の保持形式)は変えないので、解除後の視点操作にも影響しない。
	void ApplyLookAt(CameraPose& pose) const {
		const Math::Vector3 base(easedAnchor_.x, easedAnchor_.y + params_.anchorOffsetY, easedAnchor_.z);
		const Math::Vector3 focus(
			CameraMath::Lerp(base.x, focusPoint_.x, lockFocusHorizontal_),
			CameraMath::Lerp(base.y, focusPoint_.y, lockFocusVertical_),
			CameraMath::Lerp(base.z, focusPoint_.z, lockFocusHorizontal_));

		const Math::Vector3 toFocus = focus - pose.position;
		if (toFocus.LengthSquared() <= 1e-6f) return;

		const AimState look = AimFromViewDirection(toFocus);
		const Math::Quaternion lookRotation = Math::Quaternion::CreateFromYawPitchRoll(look.yaw, look.pitch, 0.0f);
		pose.rotation = Math::Quaternion::Slerp(pose.rotation, lookRotation, std::clamp(params_.lookAtBlend, 0.0f, 1.0f));
	}

	float ComputeBossPullback(float framingRadius) const {
		return std::clamp((framingRadius - bossRefRadius_) * bossPullbackGain_, 0.0f, bossMaxPullback_);
	}

	// ---------------------------------------------------------------
	// ロック注視点の取得
	// ---------------------------------------------------------------

	// 注視点を提供するソースを探す。
	// ここだけがLockOnTargetComponentという具象型を知っている。
	// GetComponent<インターフェース型>が使えるエンジン側の対応が入ったら、
	// この関数だけをILockOnAimSource検索に置き換えればよい。
	const ILockOnAimSource* FindLockAimSource(GameObject* lockedTarget) const {
		return lockedTarget->GetComponent<LockOnTargetComponent>();
	}

	bool TryGetLockAim(LockOnAim& out) {
		const SceneContext* context = GetOwner()->GetContext();
		if (context == nullptr) return false;

		GameObject* lockedTarget = context->lockedTarget.Resolve();
		if (lockedTarget == nullptr) return false;

		if (const ILockOnAimSource* source = FindLockAimSource(lockedTarget)) {
			return source->TryGetAim(out);
		}

		// フォールバック: LockOnTargetComponentが無い対象(ルート位置+固定オフセット)
		TransformComponent* targetTransform = lockedTarget->GetComponent<TransformComponent>();
		if (targetTransform == nullptr) return false;
		out.point = targetTransform->GetPosition() + Math::Vector3(0.0f, lockOnTargetOffsetY_, 0.0f);
		out.framingRadius = 0.0f;
		return true;
	}

	// ---------------------------------------------------------------
	// 参照
	// ---------------------------------------------------------------
	TransformComponent* transform_ = nullptr;
	CameraOrbitComponent* orbit_ = nullptr;        // 同一GameObjectの兄弟コンポーネントなので生ポインタのまま
	CameraZoomComponent* zoom_ = nullptr;          // 同上(任意)
	Handle<CameraTargetComponent> target_;         // 別GameObjectの参照なのでHandle化

	// ---------------------------------------------------------------
	// 設定値
	// ---------------------------------------------------------------
	float cameraDistance_ = 5.0f;
	float minDistance_ = 1.5f;
	float maxDistance_ = 30.0f;
	float baseFov_ = 60.0f;
	bool followRotation_ = true;
	float paramSmoothTime_ = 0.15f;

	// 水平(XZ)方向の追従イージング速度。0以下で瞬間追従
	float followEaseSpeed_ = 8.0f;
	// 垂直(Y)方向の追従イージング速度。デフォルト0=イージングなしで即座に追従(浮遊感対策)
	float followEaseSpeedVertical_ = 0.0f;

	// ロック
	float lockTurnSmoothTime_ = 0.15f;
	float lockPitchMin_ = -1.2f;
	float lockPitchMax_ = 1.2f;
	float lockBasePitch_ = 0.15f;       // ロック中の基準の見下ろし角
	float lockPitchFollow_ = 0.5f;
	float lockOnYawBias_ = 0.0f;
	float lockOnShoulder_ = 0.0f;       // 肩越しの横ずらし(m)。0=従来どおり
	float lockFocusHorizontal_ = 0.0f;  // 注視の重み(左右)。0=従来どおり
	float lockFocusVertical_ = 0.0f;    // 注視の重み(上下)
	float lockFocusSmoothTime_ = 0.12f;
	float lockOnAnchorOffsetY_ = -0.4f;
	float lockOnTargetOffsetY_ = 1.5f;

	// ボス引き(framingRadiusが標準サイズを超える敵だけカメラを引く)
	float bossRefRadius_ = 1.5f;
	float bossPullbackGain_ = 1.0f;
	float bossMaxPullback_ = 6.0f;

	// 対象との水平距離がこれ未満のときは、ロックのyawを更新せず保つ(メートル)
	static constexpr float kMinLockHorizontalDistance = 0.5f;
	static constexpr float kLookAtEpsilon = 0.001f;

	// ---------------------------------------------------------------
	// 状態
	// ---------------------------------------------------------------
	Math::Vector3 easedAnchor_ = Math::Vector3::Zero;
	bool anchorInitialized_ = false;

	AimState fallbackAim_;           // Orbitが無い構成でのAimState
	float lockYaw_ = 0.0f;
	bool lockYawValid_ = false;
	float yawVelocity_ = 0.0f;
	float pitchVelocity_ = 0.0f;

	ArmParams params_;
	bool paramsInitialized_ = false;
	float distanceVelocity_ = 0.0f;
	float anchorOffsetVelocity_ = 0.0f;
	float yawBiasVelocity_ = 0.0f;
	float fovVelocity_ = 0.0f;
	float shoulderVelocity_ = 0.0f;
	float lookAtVelocity_ = 0.0f;

	Math::Vector3 focusPoint_ = Math::Vector3::Zero; // 平滑化済みの注視点(ワールド)
	float focusVelocity_[3] = { 0.0f, 0.0f, 0.0f };
	bool focusValid_ = false;

	Math::Quaternion fixedRotation_ = Math::Quaternion::Identity;
	bool fixedRotationCaptured_ = false;
};
