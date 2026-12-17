#pragma once
#include <functional>
#include "CameraDirector.h"
#include "CameraShot.h"
#include "CameraTargetComponent.h"

// ============================================================
// CameraShot(キーフレーム列)を再生するイベントカメラ用コントローラ。
//
// アンカー: ショットが基準にする点(プレイヤー、ボス、固定点など)。
//   AnchorSourceで毎フレーム取得する。falseを返す(対象が消えた)とショットは終了する。
//   アンカーが不要なショット(World/Rigだけ)では省略できる。
//
// 使い方:
//   director.Push(ShotCameraController::MakeRequest(CameraShots::OrbitIntro(2.8f, 1.5f),
//       ShotCameraController::AnchorFromCameraTarget(target)));
// ============================================================
class ShotCameraController : public ICameraController {
public:
	using AnchorSource = std::function<bool(Math::Vector3& out)>;

	ShotCameraController(CameraShot shot, AnchorSource anchor = nullptr)
		: shot_(std::move(shot)), anchorSource_(std::move(anchor)) {}

	// アンカーの作り方
	static AnchorSource AnchorFromCameraTarget(Handle<CameraTargetComponent> target) {
		return [target](Math::Vector3& out) {
			CameraTargetComponent* t = target.Resolve();
			if (t == nullptr) return false;
			out = t->GetFixationPoint();
			return true;
		};
	}

	static AnchorSource AnchorFromObject(Handle<GameObject> object, const Math::Vector3& offset = Math::Vector3::Zero) {
		return [object, offset](Math::Vector3& out) {
			GameObject* o = object.Resolve();
			TransformComponent* transform = (o != nullptr) ? o->GetComponent<TransformComponent>() : nullptr;
			if (transform == nullptr) return false;
			out = transform->GetPosition() + offset;
			return true;
		};
	}

	// lifetimeOwnerを渡すと、そのGameObjectが破棄されたときに自動で解放する。
	static CameraRequest MakeRequest(CameraShot shot, AnchorSource anchor = nullptr, GameObject* lifetimeOwner = nullptr) {
		CameraRequest request;
		request.priority = shot.priority;
		request.blendIn = shot.blendIn;
		request.blendOut = shot.blendOut;
		request.allowShake = shot.allowShake;
		request.blockCameraInput = shot.blockCameraInput;
		request.inheritAimOnExit = shot.inheritAimOnExit;
		request.controller = std::make_shared<ShotCameraController>(std::move(shot), std::move(anchor));
		if (lifetimeOwner != nullptr) request.BindLifetime(Handle<GameObject>(lifetimeOwner));
		return request;
	}

	void OnEnter(const CameraContext&) override { elapsed_ = 0.0f; }

	bool Evaluate(const CameraContext& ctx, CameraPose& out) override {
		const std::vector<CameraKey>& keys = shot_.keys;
		if (keys.size() < 2) return false;

		Frame frame;
		frame.rig = &ctx.rigPose;
		if (anchorSource_) {
			if (!anchorSource_(frame.anchor)) return false; // アンカーを失ったら終了(通常カメラへ戻る)
			frame.hasAnchor = true;
		}
		PrepareFrame(frame);

		elapsed_ += ctx.dt;
		const float endTime = keys.back().time;
		const bool finished = !shot_.holdLastKey && elapsed_ >= endTime;
		const float time = std::min(elapsed_, endTime);

		// 今いる区間(a→b)
		size_t seg = 0;
		while (seg + 2 < keys.size() && time >= keys[seg + 1].time) ++seg;
		const CameraKey& a = keys[seg];
		const CameraKey& b = keys[seg + 1];

		const float span = b.time - a.time;
		const float local = (span > kMinSpan) ? std::clamp((time - a.time) / span, 0.0f, 1.0f) : 1.0f;
		const float e = CameraMath::Ease(b.ease, local);

		// 位置
		const Math::Vector3 p0 = Resolve(a.position, frame, false);
		const Math::Vector3 p1 = Resolve(b.position, frame, false);
		const Math::Vector3 position = (b.orbitTurns != 0.0f)
			? Orbit(frame.anchor, p0, p1, e, b.orbitTurns)
			: Math::Vector3::Lerp(p0, p1, e);

		// 注視点 → 回転
		const Math::Vector3 look = Math::Vector3::Lerp(Resolve(a.look, frame, true), Resolve(b.look, frame, true), e);
		const Math::Vector3 toLook = look - position;

		out.position = position;
		if (toLook.LengthSquared() > kMinLookLengthSq) {
			const AimState aim = AimFromViewDirection(toLook);
			out.rotation = Math::Quaternion::CreateFromYawPitchRoll(aim.yaw, aim.pitch, 0.0f);
		}
		else {
			out.rotation = ctx.rigPose.rotation;
		}

		const float fovA = (a.fov > 0.0f) ? a.fov : ctx.rigPose.fov;
		const float fovB = (b.fov > 0.0f) ? b.fov : ctx.rigPose.fov;
		out.fov = CameraMath::Lerp(fovA, fovB, e);

		if (finished) {
			// 最後のキーが完全に通常カメラなら、通常カメラそのものを返す(丸め誤差で姿勢がずれないように)
			const CameraKey& last = keys.back();
			if (last.position.ref == ShotRef::Rig && last.look.ref == ShotRef::Rig && last.fov <= 0.0f) {
				out = ctx.rigPose;
			}
			return false;
		}
		return true;
	}

private:
	// 点の解決に使う、今フレームの基準
	struct Frame {
		Math::Vector3 anchor = Math::Vector3::Zero;
		bool hasAnchor = false;
		const CameraPose* rig = nullptr;
		Math::Quaternion rigYaw = Math::Quaternion::Identity; // 通常カメラの向き(yawのみ)
		float focusDistance = kDefaultFocusDistance;          // 「通常カメラが見ている点」までの距離
	};

	static void PrepareFrame(Frame& frame) {
		Math::Vector3 view = ViewDirectionFromRotation(frame.rig->rotation);

		// yawは、アンカー→通常カメラ(アーム)の向きから求める(肩越し等で視線とずれるため)。
		// アンカーが無い/ほぼ真上のときは、視線のyawを使う。
		if (frame.hasAnchor) {
			const Math::Vector3 arm = frame.rig->position - frame.anchor;
			if (arm.x * arm.x + arm.z * arm.z > kMinLookLengthSq) view = Math::Vector3(-arm.x, 0.0f, -arm.z);
			frame.focusDistance = std::max(arm.Length(), kMinFocusDistance);
		}
		const AimState aim = AimFromViewDirection(view);
		frame.rigYaw = Math::Quaternion::CreateFromYawPitchRoll(aim.yaw, 0.0f, 0.0f);
	}

	static Math::Vector3 Resolve(const ShotPoint& point, const Frame& frame, bool isLook) {
		switch (point.ref) {
		case ShotRef::World:
			return point.value;
		case ShotRef::Anchor:
			return frame.anchor + point.value;
		case ShotRef::AnchorRig: {
			// EvaluateArmと同じ規約: Transform(Forward, yaw回転)が「アンカー→通常カメラ」の向き
			const Math::Vector3 right = Math::Vector3::Transform(Math::Vector3::Right, frame.rigYaw);
			const Math::Vector3 back = Math::Vector3::Transform(Math::Vector3::Forward, frame.rigYaw);
			return frame.anchor + right * point.value.x + Math::Vector3::Up * point.value.y + back * point.value.z;
		}
		case ShotRef::Rig:
		default:
			if (!isLook) return frame.rig->position;
			{
				Math::Vector3 view = ViewDirectionFromRotation(frame.rig->rotation);
				view.Normalize();
				return frame.rig->position + view * frame.focusDistance;
			}
		}
	}

	// アンカーの周りの円運動(yawは最短経路ではなく、指定の周数ぶん回す)。
	// 終点に正確に着くよう、端数だけ補正する。半径と高さは線形補間。
	static Math::Vector3 Orbit(const Math::Vector3& anchor, const Math::Vector3& p0, const Math::Vector3& p1, float e, float turns) {
		const Math::Vector3 r0 = p0 - anchor;
		const Math::Vector3 r1 = p1 - anchor;

		const float yaw0 = std::atan2(r0.x, r0.z);
		const float yaw1 = std::atan2(r1.x, r1.z);
		float total = turns * CameraMath::kTwoPi;
		total += CameraMath::DeltaAngle(yaw0 + total, yaw1);

		const float radius0 = std::sqrt(r0.x * r0.x + r0.z * r0.z);
		const float radius1 = std::sqrt(r1.x * r1.x + r1.z * r1.z);

		const float yaw = yaw0 + total * e;
		const float radius = CameraMath::Lerp(radius0, radius1, e);
		const float height = CameraMath::Lerp(r0.y, r1.y, e);
		return anchor + Math::Vector3(std::sin(yaw) * radius, height, std::cos(yaw) * radius);
	}

	CameraShot shot_;
	AnchorSource anchorSource_;
	float elapsed_ = 0.0f;

	static constexpr float kMinSpan = 1e-4f;
	static constexpr float kMinLookLengthSq = 1e-6f;
	static constexpr float kMinFocusDistance = 1.0f;
	static constexpr float kDefaultFocusDistance = 5.0f; // アンカーが無いときの「通常カメラが見ている点」までの距離(m)
};
