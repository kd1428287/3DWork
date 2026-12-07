#include "PlayerFatalityComponent.h"
#include "../Common/ISyncroAnimation.h"
#include "../Common/FeedbackActionRegistry.h"
#include "../Common/HitResolution.h"
#include "Application/Definitions/Character/Common/FatalityData.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "../../../Core/TransformComponent.h"
#include "../../../Graphics/Animation/ModelAnimatorComponent.h"
#include "../../../Graphics/Animation/SkeletonComponent.h"
#include "../../../Physics/Collision/ColliderComponent.h"
#include <algorithm>
#include <cstdarg>
#include <cstdio>
#include <iostream>

// 位置ずれ調査用のログ。不要になったら0にする。
#define KD_FATALITY_DEBUG_LOG 1

#if KD_FATALITY_DEBUG_LOG
namespace
{
	// 向き(ヨー)を度で返す。前方は-Zで、敵の向き制御と同じ式。
	float YawDeg(const Math::Quaternion& rotation)
	{
		const Math::Vector3 forward = Math::Vector3::Transform(Math::Vector3::Forward, rotation);
		return std::atan2(-forward.x, -forward.z) * 180.0f / static_cast<float>(M_PI);
	}

	float WrapDeg(float degrees)
	{
		while (degrees > 180.0f) degrees -= 360.0f;
		while (degrees < -180.0f) degrees += 360.0f;
		return degrees;
	}

	// 敵のローカル空間でのプレイヤー位置
	Math::Vector3 ToEnemyLocal(const Math::Vector3& playerPos, const Math::Vector3& enemyPos, const Math::Quaternion& enemyRot)
	{
		Math::Quaternion inverse;
		enemyRot.Inverse(inverse);
		return Math::Vector3::Transform(playerPos - enemyPos, inverse);
	}

	void LogF(const char* format, ...)
	{
		char buffer[512];
		va_list args;
		va_start(args, format);
		vsnprintf(buffer, sizeof(buffer), format, args);
		va_end(args);
		OutputDebugStringA(buffer);
		OutputDebugStringA("\n");
	}
}
#endif

namespace
{
	// 崩れ中で致命データを持つ実装を探す。
	ISyncroAnimation* FindFatalizable(GameObject* target)
	{
		if (target == nullptr) return nullptr;
		for (ISyncroAnimation* candidate : target->GetTagged<ISyncroAnimation>()) {
			if (candidate->CanBeFatalized() && candidate->GetFatalityData() != nullptr) return candidate;
		}
		return nullptr;
	}
}

void PlayerFatalityComponent::Awake()
{
	transform_ = GetOwner()->GetComponent<TransformComponent>();
	animator_ = GetOwner()->GetComponent<ModelAnimatorComponent>();
}

bool PlayerFatalityComponent::CanBegin(GameObject* target) const
{
	if (IsRunning() || transform_ == nullptr || animator_ == nullptr) return false;
	return FindFatalizable(target) != nullptr && target->GetComponent<TransformComponent>() != nullptr;
}

bool PlayerFatalityComponent::Begin(GameObject* target)
{
	if (!CanBegin(target)) return false;

	syncro_ = FindFatalizable(target);
	TransformComponent* targetTransform = target->GetComponent<TransformComponent>();
	const FatalityData* data = syncro_->GetFatalityData();

	target_ = Handle<GameObject>(target);
	targetRaw_ = target;

	// 敵のローカル空間で決めた開始位置・向きへ寄せる
	const Math::Quaternion enemyRotation = targetTransform->GetRotation();
	alignPosition_ = targetTransform->GetPosition()
		+ Math::Vector3::Transform(data->placement.localOffset, enemyRotation);
	alignPosition_.y = transform_->GetPosition().y;	// 高さは接地側に任せる
	startPosition_ = transform_->GetPosition();

	startRotation_ = transform_->GetRotation();
	targetRotation_ = enemyRotation * Math::Quaternion::CreateFromAxisAngle(Math::Vector3::Up, data->placement.relativeYaw);
	alignDuration_ = std::max(data->alignDuration, 0.01f);

	SetIgnoreTarget(true);

	phase_ = Phase::Align;
	elapsed_ = 0.0f;

#if KD_FATALITY_DEBUG_LOG
	enemyPosAtBegin_ = targetTransform->GetPosition();
	enemyYawAtBegin_ = YawDeg(targetTransform->GetRotation());
	debugLogTimer_ = 0.0f;
	DebugLog("Begin");
#endif

	PublishStarted();
	return true;
}

void PlayerFatalityComponent::Update(float deltaTime)
{
	if (phase_ == Phase::Idle) return;

	// 敵が消えたら中断する
	if (!target_.IsValid()) {
		Finish(false);
		return;
	}

	elapsed_ += deltaTime;

	if (phase_ == Phase::Align) {
		// 位置合わせは直接書く(終端で目標位置に確実に着く)
		const float t = std::clamp(elapsed_ / alignDuration_, 0.0f, 1.0f);
		const float eased = 1.0f - std::pow(1.0f - t, 3.0f);
		transform_->SetPosition(Math::Vector3::Lerp(startPosition_, alignPosition_, eased));
		transform_->SetRotation(Math::Quaternion::Slerp(startRotation_, targetRotation_, t));
		if (t >= 1.0f) BeginPlay();
		return;
	}

#if KD_FATALITY_DEBUG_LOG
	debugLogTimer_ += deltaTime;
	if (debugLogTimer_ >= 0.25f) {
		debugLogTimer_ = 0.0f;
		DebugLog("Play");
	}
#endif

	// 最終フレームのキューも出すため、完了判定より先に発火する
	const float cuePhase = std::clamp(elapsed_ / playDuration_, 0.0f, 1.0f);
	FireCues(lastCuePhase_, cuePhase);
	lastCuePhase_ = cuePhase;

	if (elapsed_ >= playDuration_) Finish(true);
}

void PlayerFatalityComponent::BeginPlay()
{
	const FatalityData* data = syncro_->GetFatalityData();

	// 位置合わせ中に敵が崩れから復帰した場合などは中断する
	if (!syncro_->CanBeFatalized() || data == nullptr || syncro_->GetFatalityDuration() <= 0.0f) {
		Finish(false);
		return;
	}

	phase_ = Phase::Play;
	elapsed_ = 0.0f;
	playDuration_ = syncro_->GetFatalityDuration();

	BuildCues(data->cues);
	lastCuePhase_ = -1.0f;

	// 長さは敵側を基準にし、両者の再生を同じフレームで始める
	MotionClipData clip = data->playerClip;
	clip.duration = playDuration_;
	animator_->Play(clip);
	syncro_->NotifyLethalAnimation();

#if KD_FATALITY_DEBUG_LOG
	DebugLog("PlayStart");
#endif
}

void PlayerFatalityComponent::Abort()
{
	if (phase_ == Phase::Idle) return;
	Finish(false);
}

void PlayerFatalityComponent::Finish(bool completed)
{
#if KD_FATALITY_DEBUG_LOG
	DebugLog(completed ? "Finish" : "Abort");
#endif

	SetIgnoreTarget(false);

	// 完了しなかった場合は、被致命側へ中断を伝える(敵が既に消えていれば何もしない)
	if (!completed && syncro_ != nullptr && target_.IsValid()) {
		syncro_->NotifyFatalityInterrupted();
	}

	// 通知中に再入しても二重にならないよう、先に状態を戻す
	const Handle<GameObject> victim = target_;
	phase_ = Phase::Idle;
	syncro_ = nullptr;
	target_ = Handle<GameObject>();
	targetRaw_ = nullptr;
	activeCues_.clear();

	if (completed) PublishFinished(victim);
}

// 致命中は敵との押し出しや当たり判定を無効にする。
void PlayerFatalityComponent::SetIgnoreTarget(bool ignore)
{
	if (targetRaw_ == nullptr) return;

	if (ColliderComponent* selfCollider = GetOwner()->GetComponent<ColliderComponent>()) {
		if (ignore) selfCollider->IgnoreCollisionWith(targetRaw_);
		else selfCollider->StopIgnoringCollisionWith(targetRaw_);
	}

	// 敵が既に消えている場合は触らない
	if (GameObject* target = target_.Resolve()) {
		if (ColliderComponent* targetCollider = target->GetComponent<ColliderComponent>()) {
			if (ignore) targetCollider->IgnoreCollisionWith(GetOwner());
			else targetCollider->StopIgnoringCollisionWith(GetOwner());
		}
	}
}

// 開始の事実通知。シーンバス(カメラ/UI等)と自分のローカルバスへ出す。
void PlayerFatalityComponent::PublishStarted() const
{
	Events::FatalityStarted e;
	e.attacker = Handle<GameObject>(GetOwner());
	e.victim = target_;
	GetOwner()->GetSceneEventBus().Publish(e);
	GetOwner()->GetLocalEventBus().Publish(e);
}

// 完了の事実通知。被致命側のローカルバスへはLifeComponentが受けてLifeを消費する。
void PlayerFatalityComponent::PublishFinished(Handle<GameObject> victim) const
{
	Events::FatalityFinished e;
	e.attacker = Handle<GameObject>(GetOwner());
	e.victim = victim;
	if (GameObject* victimObject = victim.Resolve()) {
		victimObject->GetLocalEventBus().Publish(e);
	}
	GetOwner()->GetSceneEventBus().Publish(e);
	GetOwner()->GetLocalEventBus().Publish(e);
}

// データのキューから、再生用の演出を生成する。不明な種類は警告して無視する。
void PlayerFatalityComponent::BuildCues(const std::vector<FatalityCue>& cues)
{
	activeCues_.clear();

	for (const FatalityCue& cue : cues) {
		ActiveCue active;
		active.phase = cue.phase;
		active.anchor = cue.anchor;
		active.bone = cue.bone;
		active.offset = cue.offset;
		active.direction = cue.direction;

		if (cue.actions.is_array()) {
			for (const auto& item : cue.actions) {
				const std::string type = item.is_object() ? item.value("type", std::string()) : std::string();
				FeedbackActionPtr action = FeedbackActionRegistry::Instance().Create(type, item);
				if (action) {
					active.actions.push_back(std::move(action));
				}
				else {
					std::cerr << "[Fatality] 不明な種類のcueアクションを無視しました: " << type << std::endl;
				}
			}
		}

		// 同一キュー内は固定順(SE→カメラ→…)。Replaceの後勝ち合成はしない
		std::stable_sort(active.actions.begin(), active.actions.end(),
			[](const FeedbackActionPtr& a, const FeedbackActionPtr& b) { return a->Order() < b->Order(); });

		if (!active.actions.empty()) activeCues_.push_back(std::move(active));
	}
}

// previousPhase < cue.phase <= currentPhase を通過したキューを発火する。
void PlayerFatalityComponent::FireCues(float previousPhase, float currentPhase)
{
	for (const ActiveCue& cue : activeCues_) {
		if (previousPhase < cue.phase && cue.phase <= currentPhase) PlayCue(cue);
	}
}

// 基準(ボーン)の現在姿勢から位置と向きを解決し、既存のFeedbackActionへ渡す。
void PlayerFatalityComponent::PlayCue(const ActiveCue& cue)
{
	GameObject* object = (cue.anchor == FatalityCueAnchor::Player) ? GetOwner() : target_.Resolve();
	if (object == nullptr) return;

	Math::Matrix world = Math::Matrix::Identity;
	if (!cue.bone.empty()) {
		SkeletonComponent* skeleton = object->GetComponent<SkeletonComponent>();
		if (skeleton == nullptr || !skeleton->TryGetBoneWorldMatrix(cue.bone, world)) {
			std::cerr << "[Fatality] cueのボーンが見つかりません: " << cue.bone << std::endl;
			return;
		}
	}
	else if (TransformComponent* objectTransform = object->GetComponent<TransformComponent>()) {
		world = objectTransform->GetUnscaledMatrix();
	}

	const Math::Vector3 position = Math::Vector3::Transform(cue.offset, world);
	Math::Vector3 direction = Math::Vector3::TransformNormal(cue.direction, world);
	if (direction.LengthSquared() < 1e-6f) direction = Math::Vector3::Up;
	direction.Normalize();

	// 被弾が無いので、位置と向きだけ入れた被弾データを渡す(Effect/Distortion等が読む)
	HitResolved hit;
	hit.hitPos = position;
	hit.clashPos = position;
	hit.hitNormal = direction;
	hit.bodyNormal = direction;
	hit.clashNormal = direction;
	hit.incomingDir = -direction;
	hit.attacker = Handle<GameObject>(GetOwner());

	const FeedbackContext ctx{ hit, GetOwner()->GetSceneEventBus(), *GetOwner()->GetContext()->eventBus };
	for (const FeedbackActionPtr& action : cue.actions) {
		action->Play(ctx);
	}
}

// 敵のローカル空間でのプレイヤー位置などを出力する(位置ずれ調査用)。
// rel: 敵のローカル空間でのプレイヤー位置。致命中は、位置合わせ後に配置情報(localOffset)と一致するはず。
// relYaw: 敵の向きに対するプレイヤーの向き。向き合いなら約180。
// enemyShift/enemyYawShift: 致命の開始時から、敵が動いた量。
void PlayerFatalityComponent::DebugLog(const char* label) const
{
#if KD_FATALITY_DEBUG_LOG
	GameObject* target = target_.Resolve();
	TransformComponent* targetTransform = (target != nullptr) ? target->GetComponent<TransformComponent>() : nullptr;
	if (targetTransform == nullptr || transform_ == nullptr) return;

	const Math::Vector3 enemyPos = targetTransform->GetPosition();
	const Math::Quaternion enemyRot = targetTransform->GetRotation();
	const Math::Vector3 playerPos = transform_->GetPosition();
	const Math::Vector3 local = ToEnemyLocal(playerPos, enemyPos, enemyRot);
	const float enemyYaw = YawDeg(enemyRot);
	const float relYaw = WrapDeg(YawDeg(transform_->GetRotation()) - enemyYaw);

	LogF("[Fatality] %-9s t=%.2f rel=(%.3f,%.3f,%.3f) relYaw=%.1f | enemyShift=(%.3f,%.3f) enemyYawShift=%.1f | player=(%.3f,%.3f,%.3f) enemy=(%.3f,%.3f,%.3f) enemyYaw=%.1f",
		label, elapsed_, local.x, local.y, local.z, relYaw,
		enemyPos.x - enemyPosAtBegin_.x, enemyPos.z - enemyPosAtBegin_.z, WrapDeg(enemyYaw - enemyYawAtBegin_),
		playerPos.x, playerPos.y, playerPos.z, enemyPos.x, enemyPos.y, enemyPos.z, enemyYaw);
#else
	(void)label;
#endif
}
