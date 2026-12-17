
#pragma once
#include <memory>
#include <string>
#include "ICameraView.h"
#include "CameraTypes.h"
#include "LockOnAim.h"
#include "CameraRigConfig.h"
#include "CameraFollowSolver.h"
#include "CameraCollisionSolver.h"
#include "CameraShakeSolver.h"
#include "CameraDirector.h"
#include "CameraTargetComponent.h"
#include "Application/Definitions/Loaders/CameraLoader.h"
#include "Application/Core/EventBus/EventBus.h"
#include "Application/Core/EventBus/Events/CameraEvents.h"
#include "../Character/Enemy/LockOnTargetComponent.h"

// ============================================================
// カメラを表すコンポーネント。カメラのGameObjectに載るのは、
// TransformComponentとこれの2つだけ。
//
// 追従対象(CameraTargetComponent)を探し、
// Follow → Collision → Director → Shake の順に姿勢を作る。
// 対象がない間は直前の姿勢を保つ。
//
// 追従対象は、生成時の全走査と、CameraTargetChangedイベント(シーンバス)で決める。
// 現在の対象がある間、毎フレームの走査はしない。
//
// 時間はunscaled。deltaTimeが0の間はカメラも止める(シェイクは動く)。
// ============================================================
class CameraComponent : public ComponentBase, public ICameraView, public IRenderable {
public:
	explicit CameraComponent(GameObject* owner) : ComponentBase(owner)
	{
		camera_ = std::make_unique<KdCamera>();
		camera_->SetProjectionMatrix(appliedFov_);
	}

	// ---------------------------------------------------------------
	// 構成(生成直後に1度呼ぶ。実行中の再呼び出しも可)
	// ---------------------------------------------------------------
	void Configure(const CameraRigConfig& config)
	{
		config_ = config;

		follow_.SetAimPitchLimits(config.orbit.minPitch, config.orbit.maxPitch);
		collision_.SetParams(config.collision);
		zoomScale_ = std::clamp(zoomScale_, config.zoom.minScale, config.zoom.maxScale);

		// プロファイルを読み込めない場合に使う値(読み込みに成功すれば置き換わる)
		CameraProfile fallback;
		fallback.distance = config.fallbackDistance;
		follow_.SetProfile(fallback);

		if (!config.profilePath.empty()) LoadProfiles(config.profilePath);
		if (!config.shakePresetPath.empty()) LoadShakePresets(config.shakePresetPath);

		needScan_ = true; // cameraIdが変わった可能性があるので、次のPostUpdateで走査し直す
	}

	// camera_profiles.jsonを読み込む。失敗時はfalseを返し、読み込み済みのデータは保たれる。
	bool LoadProfiles(const std::string& path)
	{
		CameraProfileFile loaded;
		if (!CameraLoader::LoadProfiles(path, loaded)) return false;

		profiles_ = std::move(loaded);
		profilesLoaded_ = true;
		profileDirty_ = true; // 内容が変わっている可能性があるので、次のPostUpdateで適用し直す
		return true;
	}

	// マップが指定するプロファイル名。空なら"default"。
	void SetMapProfile(const std::string& name)
	{
		if (mapProfileName_ == name) return;
		mapProfileName_ = name;
		profileDirty_ = true;
	}

	void Awake() override
	{
		transform_ = GetOwner()->GetComponent<TransformComponent>();
		if (transform_ != nullptr) {
			rigPose_ = PoseFromTransform();
			viewPose_ = rigPose_;
		}

		if (auto* ctx = GetOwner()->GetContext()) {
			ctx->objectManager->SetActiveCamera(this);

			// 追従対象の生成・変更を購読する。生成より前に存在する対象は、次のPostUpdateの全走査で拾う。
			if (ctx->eventBus != nullptr) { // ★シーンバスの取得経路(要確認)
				targetSubscriber_ = ctx->eventBus->SubscribeScoped<Events::CameraTargetChanged>(
					[this](const Events::CameraTargetChanged& e) { OnTargetChanged(e.target); });
			}
		}
		needScan_ = true;
	}

	void OnDestroy() override
	{
		targetSubscriber_.reset();
		if (auto* ctx = GetOwner()->GetContext()) {
			if (ctx->activeCamera == this) {
				ctx->objectManager->SetActiveCamera(nullptr);
			}
		}
	}

	// ---------------------------------------------------------------
	// 姿勢パイプライン
	// ---------------------------------------------------------------
	void PostUpdate(float deltaTime) override
	{
		if (transform_ == nullptr) return;

		const SceneContext* ctx = GetOwner()->GetContext();
		const float unscaledDt = ctx ? ctx->unscaledDeltaTime : deltaTime;
		const float cameraDt = (deltaTime > 0.0f) ? unscaledDt : 0.0f;

		ResolveTargetIfNeeded(ctx);

		// 1. 通常カメラの姿勢(Follow → Collision)。対象が無ければ直前の姿勢を保つ。
		CameraPose pose = rigPose_;
		if (CameraTargetComponent* target = target_.Resolve()) {
			// 入力は常に取り出す。停止中/ブロック中は捨てる(解除時にまとめて反映されないように)
			const CameraTargetInput cameraInput = target->ConsumeCameraInput();
			const bool inputBlocked = (deltaTime == 0.0f) || director_.IsInputBlocked();

			LockOnAim lockAim;
			const bool locked = TryGetLockAim(ctx, lockAim);

			UpdateProfile();
			if (!inputBlocked) {
				AddZoomInput(cameraInput.zoomDelta); // ズームはロック中も有効
				if (!locked) IntegrateLookInput(cameraInput.lookDelta);
			}

			CameraFollowSolver::Input input;
			input.targetPoint = target->GetFixationPoint();
			input.lock = locked ? &lockAim : nullptr;
			input.zoomScale = zoomScale_;
			pose = follow_.Solve(input, aim_, cameraDt);

			const ColliderRegistry* registry = ctx ? ctx->colliderRegistry : nullptr;
			collision_.Apply(pose, input.targetPoint, target->GetOwner(), registry, cameraDt);
			follow_.ApplyLookAt(pose); // 補正後の位置から注視点を向ける
		}
		rigPose_ = pose;
		UpdateMovementYaw();

		// 2. イベントカメラ等による上書き(リクエストが無ければ素通し)
		const CameraContext cameraContext{ rigPose_, cameraDt, unscaledDt, deltaTime, ctx };
		director_.Resolve(pose, cameraContext);
		const float shakeWeight = director_.GetShakeWeight();

		CameraPose adoptPose;
		if (director_.TryConsumeAdoptPose(adoptPose)) {
			AdoptAim(adoptPose.rotation);
		}
		viewPose_ = pose; // シェイク前

		// 3. シェイク(最終姿勢にだけ載せる。viewPose_/rigPose_には載せない)
		shake_.Apply(pose, unscaledDt, shakeWeight);

		// 4. 書き込み(1フレームに1回)
		ApplyToTransform(pose);
	}

	// ---------------------------------------------------------------
	// 描画前にカメラ情報をシェーダーに転送する。
	// アクティブカメラ(SceneContext::activeCamera)の場合のみ転送する。
	// ---------------------------------------------------------------
	void PreDraw() override
	{
		if (transform_ == nullptr) return;

		if (const SceneContext* ctx = GetOwner()->GetContext()) {
			if (ctx->activeCamera != nullptr && ctx->activeCamera != this) return;
		}

		camera_->SetCameraMatrix(transform_->GetWorldMatrix());
		camera_->SetToShader();
	}

	// ---------------------------------------------------------------
	// ICameraView
	// ---------------------------------------------------------------
	Math::Vector3 GetViewPosition() const override { return viewPose_.position; }

	Math::Vector3 GetViewDirection() const override {
		Math::Vector3 direction = ViewDirectionFromRotation(viewPose_.rotation);
		direction.Normalize();
		return direction;
	}

	float GetMovementYaw() const override { return movementYaw_; }

	// ---------------------------------------------------------------
	// 外部操作
	// ---------------------------------------------------------------

	// イベントカメラ等のリクエストを積む窓口
	CameraDirector& GetDirector() { return director_; }

	// シェイク。目安: 0.3(小さい被弾) 〜1.0(大技のヒット/大爆発)
	// presetIdはCameraShakeId("名前")。同じ揺れ方はtraumaへ加算され、違う揺れ方は並行して揺れる。
	void AddTrauma(float amount, uint32_t presetId = 0) { shake_.AddTrauma(presetId, amount); }

	// camera_shake_presets.jsonを読み込む。失敗時はfalseを返し、読み込み済みの設定は保たれる。
	bool LoadShakePresets(const std::string& path)
	{
		CameraShakePresetFile loaded;
		if (!CameraLoader::LoadShakePresets(path, loaded)) return false;
		shake_.SetPresets(std::move(loaded));
		return true;
	}

	// ズーム倍率(1.0=標準、小さいほど寄る)。補間はFollowSolver側で行う。
	void SetZoomScale(float scale) { zoomScale_ = std::clamp(scale, config_.zoom.minScale, config_.zoom.maxScale); }
	void ResetZoom() { zoomScale_ = 1.0f; }
	float GetZoomScale() const { return zoomScale_; }

	// 入力量(正で寄る)を指数で倍率に反映する。
	void AddZoomInput(float delta) {
		if (delta == 0.0f) return;
		SetZoomScale(zoomScale_ * std::exp(-delta * config_.zoom.inputSensitivity));
	}

	// 走査・イベントを使わず、追従対象を明示指定する(テスト/カットシーン用)。
	// 空のHandleを渡すと自動決定へ戻る。
	void SetExplicitTarget(Handle<CameraTargetComponent> target) {
		explicit_ = target;
		hasExplicit_ = (target.Resolve() != nullptr);
		needScan_ = true; // 次のPostUpdateで必ず反映
	}

	// 現在の追従対象(未決定ならnullptr)
	CameraTargetComponent* GetCurrentTarget() const { return target_.Resolve(); }

	// イベントカメラ等によって通常カメラが上書きされ得る状態か
	bool IsOverridden() const { return director_.IsOverridden(); }

	// シェイク込みの現在位置(Transformの値)。
	// ロック選定など「見え方の基準」には使わず、GetViewPosition()を使うこと。
	Math::Vector3 GetPosition() const { return transform_ ? transform_->GetPosition() : Math::Vector3{}; }

	// プレイヤーの移動入力(ローカル軸)をワールド空間へ変換するための、
	// カメラ基準のyaw回転を返す。シェイク・イベントカメラの影響を受けない。
	Math::Quaternion GetMovementYawRotation() const {
		return Math::Quaternion::CreateFromAxisAngle(Math::Vector3::Up, movementYaw_);
	}

	KdCamera& GetCamera() { return *camera_; }

private:
	// ---------------------------------------------------------------
	// 追従対象の決定
	//   cameraIdが一致する中でpriorityが最大のもの。同じなら現在の対象を維持。
	//   決定のきっかけは次の3つだけ(現在の対象がある間は毎フレームの走査をしない)。
	//     1. 全走査: 生成時/Configure時/明示指定の変更/現在の対象を失ったとき
	//     2. CameraTargetChangedイベント: 新しい候補だけを現在の対象と比べる
	//     3. 現在の対象自身の変更通知: 降格やcameraId変更があり得るので、全走査を予約する
	// ---------------------------------------------------------------
	void OnTargetChanged(CameraTargetComponent* changed)
	{
		if (changed == nullptr || hasExplicit_) return;

		CameraTargetComponent* current = target_.Resolve();
		if (changed == current) {
			needScan_ = true; // 登録順に依存しないよう、全走査は次のPostUpdateへ回す
			return;
		}
		if (changed->GetCameraId() != config_.cameraId) return;

		if (current == nullptr || changed->GetPriority() > current->GetPriority()) {
			SetTarget(changed);
		}
	}

	void ResolveTargetIfNeeded(const SceneContext* ctx)
	{
		if (ctx == nullptr || ctx->objectManager == nullptr) return;

		CameraTargetComponent* current = target_.Resolve();
		if (!needScan_ && current != nullptr) return; // 対象を失った(破棄された)間は、毎フレーム探す
		needScan_ = false;

		CameraTargetComponent* best = hasExplicit_
			? explicit_.Resolve()
			: FindBestTarget(*ctx->objectManager, current);
		if (best != current) SetTarget(best);
	}

	void SetTarget(CameraTargetComponent* best)
	{
		const bool wasEmpty = (target_.Resolve() == nullptr);
		target_ = (best != nullptr) ? Handle<CameraTargetComponent>(best) : Handle<CameraTargetComponent>();

		// 初回取得(または破棄後の再取得)だけ、遠くから飛んでこないよう即座に合わせる。
		// 対象を乗り換えるときは、アンカーがFollowSolverのイージングで滑らかに移動する。
		if (best != nullptr && wasEmpty) {
			follow_.SnapAnchor();
			collision_.Reset();
			if (config_.alignAimOnAcquire) AdoptAim(best->GetTargetRotation());
		}
	}

	CameraTargetComponent* FindBestTarget(ObjectManager& objectManager, CameraTargetComponent* current) const
	{
		CameraTargetComponent* best = nullptr;
		float bestPriority = 0.0f;

		for (CameraTargetComponent* candidate : objectManager.FindComponents<CameraTargetComponent>()) {
			if (candidate->GetCameraId() != config_.cameraId) continue;

			const float priority = candidate->GetPriority();
			if (best == nullptr || priority > bestPriority) {
				best = candidate;
				bestPriority = priority;
			}
			else if (priority == bestPriority && candidate == current) {
				best = candidate; // 同priorityなら現在の対象を維持
			}
		}
		return best;
	}

	// ---------------------------------------------------------------
	// ロック注視点の取得
	//   ロック対象が変わったときだけ、必要なコンポーネントを探してキャッシュする。
	// ---------------------------------------------------------------
	bool TryGetLockAim(const SceneContext* ctx, LockOnAim& out)
	{
		GameObject* lockedTarget = (ctx != nullptr) ? ctx->lockedTarget.Resolve() : nullptr;
		if (lockedTarget != lockedObject_) {
			lockedObject_ = lockedTarget;
			lockSource_ = nullptr;
			lockTransform_ = nullptr;
			if (lockedTarget != nullptr) {
				// ここだけがLockOnTargetComponentという具象型を知っている。
				lockSource_ = lockedTarget->GetComponent<LockOnTargetComponent>();
				lockTransform_ = lockedTarget->GetComponent<TransformComponent>();
			}
		}
		if (lockedTarget == nullptr) return false;

		if (lockSource_ != nullptr) return lockSource_->TryGetAim(out);

		// フォールバック: LockOnTargetComponentが無い対象(ルート位置+固定オフセット)
		if (lockTransform_ == nullptr) return false;
		out.point = lockTransform_->GetPosition() + Math::Vector3(0.0f, follow_.GetLockFallbackOffsetY(), 0.0f);
		out.framingRadius = 0.0f;
		return true;
	}

	// ---------------------------------------------------------------
	// プロファイルの選択
	//   優先順位: マップ指定(SetMapProfile) > "default"。補間はFollowSolver側。
	// ---------------------------------------------------------------
	void UpdateProfile()
	{
		if (!profilesLoaded_ || !profileDirty_) return;
		follow_.SetProfile(profiles_.GetOrDefault(mapProfileName_));
		profileDirty_ = false;
	}

	// ---------------------------------------------------------------
	// 視線(AimState)
	// ---------------------------------------------------------------
	void IntegrateLookInput(const Math::Vector2& lookDelta)
	{
		aim_.yaw += lookDelta.x * config_.orbit.sensitivity;
		aim_.pitch += lookDelta.y * config_.orbit.sensitivity * (config_.orbit.invertPitch ? -1.0f : 1.0f);
		WriteAim(aim_);
	}

	// yawは-PI..PIへ正規化し(角度が積み上がって精度が落ちるのを防ぐ)、pitchは限界へ収める。
	void WriteAim(const AimState& aim)
	{
		aim_.yaw = std::remainder(aim.yaw, CameraMath::kTwoPi);
		aim_.pitch = std::clamp(aim.pitch, config_.orbit.minPitch, config_.orbit.maxPitch);
	}

	// 通常カメラの向きを、指定回転の向き(背後)へ合わせる。
	// 対象の初回取得時と、イベントカメラ終了時(inheritAimOnExit)に使う。
	void AdoptAim(const Math::Quaternion& rotation)
	{
		WriteAim(AimFromViewDirection(ViewDirectionFromRotation(rotation)));
		follow_.ResetAimVelocity();
	}

	// ---------------------------------------------------------------
	// 姿勢の入出力
	// ---------------------------------------------------------------
	CameraPose PoseFromTransform() const
	{
		CameraPose pose;
		pose.position = transform_->GetPosition();
		pose.rotation = transform_->GetRotation();
		pose.fov = appliedFov_;
		return pose;
	}

	void ApplyToTransform(const CameraPose& pose)
	{
		transform_->SetPosition(pose.position);
		transform_->SetRotation(pose.rotation);

		if (std::abs(pose.fov - appliedFov_) > kFovEpsilon) {
			appliedFov_ = pose.fov;
			camera_->SetProjectionMatrix(appliedFov_);
		}
	}

	// 通常カメラ(シェイク前)の視線の水平成分からyawを更新する。
	// ほぼ真上/真下を向いて水平成分が取れないときは、直前の値を保つ。
	void UpdateMovementYaw()
	{
		Math::Vector3 view = ViewDirectionFromRotation(rigPose_.rotation);
		view.y = 0.0f;
		if (view.LengthSquared() > kMinForwardLengthSq) {
			movementYaw_ = std::atan2(view.x, view.z);
		}
	}

	// --- 構成・部品 ---
	CameraRigConfig config_;
	CameraFollowSolver follow_;
	CameraCollisionSolver collision_;
	CameraShakeSolver shake_;
	CameraDirector director_;

	TransformComponent* transform_ = nullptr;
	std::unique_ptr<KdCamera> camera_ = nullptr;

	// --- 追従対象 ---
	Handle<CameraTargetComponent> target_;
	Handle<CameraTargetComponent> explicit_;
	bool hasExplicit_ = false;
	bool needScan_ = true; // 次のPostUpdateで全走査する
	ScopedSubscriber targetSubscriber_;

	// --- ロック(対象が変わったときだけ更新するキャッシュ) ---
	GameObject* lockedObject_ = nullptr;
	const ILockOnAimSource* lockSource_ = nullptr;
	TransformComponent* lockTransform_ = nullptr;

	// --- プロファイル ---
	CameraProfileFile profiles_;
	bool profilesLoaded_ = false;
	bool profileDirty_ = false;
	std::string mapProfileName_;

	// --- 視線・ズーム ---
	AimState aim_;
	float zoomScale_ = 1.0f;

	// --- 姿勢 ---
	CameraPose rigPose_;            // 通常カメラの姿勢(Follow+Collision後、Director/Shake前)
	CameraPose viewPose_;           // 実際に見える姿勢(Director後、Shake前)
	float movementYaw_ = 0.0f;
	float appliedFov_ = 60.0f;      // KdCameraへ反映済みのFOV(度)

	static constexpr float kMinForwardLengthSq = 1e-6f;
	static constexpr float kFovEpsilon = 0.01f;
};
