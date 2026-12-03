#include "PlayerFatalityComponent.h"
#include "../Common/ISyncroAnimation.h"
#include "Application/Definitions/Character/Common/FatalityData.h"
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "../../../Core/TransformComponent.h"
#include "../../../Graphics/Animation/ModelAnimatorComponent.h"
#include "../../../Physics/Movement/TweenMoveComponent.h"
#include "../../../Physics/Collision/ColliderComponent.h"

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
	if (GetOwner()->GetComponent<TweenMoveComponent>() == nullptr) return false;
	return FindFatalizable(target) != nullptr && target->GetComponent<TransformComponent>() != nullptr;
}

bool PlayerFatalityComponent::Begin(GameObject* target)
{
	if (!CanBegin(target)) return false;

	tween_ = GetOwner()->GetComponent<TweenMoveComponent>();
	syncro_ = FindFatalizable(target);
	TransformComponent* targetTransform = target->GetComponent<TransformComponent>();
	const FatalityData* data = syncro_->GetFatalityData();

	target_ = Handle<GameObject>(target);
	targetRaw_ = target;

	// 敵のローカル空間で決めた開始位置・向きへ寄せる
	const Math::Quaternion enemyRotation = targetTransform->GetRotation();
	const Math::Vector3 alignPosition = targetTransform->GetPosition()
		+ Math::Vector3::Transform(data->placement.localOffset, enemyRotation);

	startRotation_ = transform_->GetRotation();
	targetRotation_ = enemyRotation * Math::Quaternion::CreateFromAxisAngle(Math::Vector3::Up, data->placement.relativeYaw);
	alignDuration_ = std::max(data->alignDuration, 0.01f);

	tween_->Play(transform_->GetPosition(), alignPosition, alignDuration_);
	SetIgnoreTarget(true);

	phase_ = Phase::Align;
	elapsed_ = 0.0f;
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
		const float t = std::clamp(elapsed_ / alignDuration_, 0.0f, 1.0f);
		transform_->SetRotation(Math::Quaternion::Slerp(startRotation_, targetRotation_, t));

		// 移動が終わるまで待つ(止まらない場合に備えて上限を設ける)
		const bool moveDone = !tween_->IsActive() || elapsed_ >= alignDuration_ * 2.0f;
		if (t >= 1.0f && moveDone) BeginPlay();
		return;
	}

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

	// 長さは敵側を基準にし、両者の再生を同じフレームで始める
	MotionClipData clip = data->playerClip;
	clip.duration = playDuration_;
	animator_->Play(clip);
	syncro_->NotifyLethalAnimation();
}

void PlayerFatalityComponent::Abort()
{
	if (phase_ == Phase::Idle) return;
	Finish(false);
}

void PlayerFatalityComponent::Finish(bool completed)
{
	if (tween_ != nullptr) tween_->SetEnabled(false);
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
