#pragma once
#include "Application/Definitions/Character/Player/PlayerCombatTypes.h"

class ISyncroAnimation;
class ModelAnimatorComponent;
class TweenMoveComponent;
class TransformComponent;

// 致命演出の進行役。位置合わせ→敵と同時再生→完了通知を受け持つ。
// 成否が要る開始はBegin()の直接呼び、開始・完了の事実はイベントで通知する。
class PlayerFatalityComponent : public ComponentBase
{
public:
	explicit PlayerFatalityComponent(GameObject* owner) : ComponentBase(owner) {}

	void Awake() override;
	void Update(float deltaTime) override;

	// 致命を始められる対象か。
	bool CanBegin(GameObject* target) const;

	// 致命を開始する。始められなければfalse(何も起きない)。
	bool Begin(GameObject* target);

	// 中断する。完了通知は出さない。
	void Abort();

	bool IsRunning() const { return phase_ != Phase::Idle; }

private:
	enum class Phase { Idle, Align, Play };

	void BeginPlay();
	void Finish(bool completed);
	void SetIgnoreTarget(bool ignore);
	void PublishStarted() const;
	void PublishFinished(Handle<GameObject> victim) const;

	TransformComponent* transform_ = nullptr;
	ModelAnimatorComponent* animator_ = nullptr;
	TweenMoveComponent* tween_ = nullptr;

	Handle<GameObject> target_;
	GameObject* targetRaw_ = nullptr; // 衝突無視の解除専用。参照はしない
	ISyncroAnimation* syncro_ = nullptr;

	Phase phase_ = Phase::Idle;
	float elapsed_ = 0.0f;
	float alignDuration_ = 0.0f;
	float playDuration_ = 0.0f;

	Math::Quaternion startRotation_;
	Math::Quaternion targetRotation_;
};
