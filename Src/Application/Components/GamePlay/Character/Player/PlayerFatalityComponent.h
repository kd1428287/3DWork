#pragma once
#include "Application/Definitions/Character/Player/PlayerCombatTypes.h"
#include "Application/Definitions/Character/Common/FatalityData.h"
#include "../Common/FeedbackAction.h"

class ISyncroAnimation;
class ModelAnimatorComponent;
class TransformComponent;

// 致命演出の進行役。位置合わせ→敵と同時再生→完了通知を受け持つ。
// 成否が要る開始はBegin()の直接呼び、開始・完了の事実はイベントで通知する。
// 再生中は、FatalityData::cuesの演出を再生位置に合わせて発火する。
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

	// 再生開始時にデータから生成した演出1件。
	struct ActiveCue
	{
		float phase = 0.0f;
		FatalityCueAnchor anchor = FatalityCueAnchor::Victim;
		std::string bone;
		Math::Vector3 offset = Math::Vector3::Zero;
		Math::Vector3 direction = Math::Vector3::Up;
		std::vector<FeedbackActionPtr> actions;
	};

	void BeginPlay();
	void Finish(bool completed);
	void SetIgnoreTarget(bool ignore);
	void PublishStarted() const;
	void PublishFinished(Handle<GameObject> victim) const;
	void DebugLog(const char* label) const;	// 位置ずれ調査用

	void BuildCues(const std::vector<FatalityCue>& cues);
	void FireCues(float previousPhase, float currentPhase);
	void PlayCue(const ActiveCue& cue);

	TransformComponent* transform_ = nullptr;
	ModelAnimatorComponent* animator_ = nullptr;

	Handle<GameObject> target_;
	GameObject* targetRaw_ = nullptr; // 衝突無視の解除専用。参照はしない
	ISyncroAnimation* syncro_ = nullptr;

	Phase phase_ = Phase::Idle;
	float elapsed_ = 0.0f;
	float alignDuration_ = 0.0f;
	float playDuration_ = 0.0f;

	Math::Vector3 startPosition_ = Math::Vector3::Zero;
	Math::Vector3 alignPosition_ = Math::Vector3::Zero;
	Math::Quaternion startRotation_;
	Math::Quaternion targetRotation_;

	std::vector<ActiveCue> activeCues_;
	float lastCuePhase_ = -1.0f;	// 前フレームの再生位置。-1で開始直後のphase 0も拾う

	// 位置ずれ調査用
	Math::Vector3 enemyPosAtBegin_ = Math::Vector3::Zero;
	float enemyYawAtBegin_ = 0.0f;
	float debugLogTimer_ = 0.0f;
};
