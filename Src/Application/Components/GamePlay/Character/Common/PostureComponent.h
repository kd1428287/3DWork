#pragma once
#include "Application/Core/EventBus/Events/CombatEvents.h"
#include "HealthComponent.h"

// 初期設定(Prefab/JSONから渡す値)。
struct PostureConfig
{
	float max = 100.0f;
	float maxLowerLimit = 0.0f;		  // (体力が減った際)回復できる下限
	float lowerHealthRatio = 0.0f;	  // 下限に到達するHP割合
	float regenPerSecond = 3.0f;      // 1秒あたりの自然回復量
	float regenDelaySeconds = 1.0f;   // 被弾してから回復を再開するまでの秒数
};

// 体幹を管理
class PostureComponent : public ComponentBase {
public:
	using Config = PostureConfig;

	explicit PostureComponent(GameObject* owner, float maxPosture = PostureConfig{}.max)
		: ComponentBase(owner), max_(maxPosture), current_(0.0f) {
	}

	void Awake()
	{
		health_ = GetOwner()->GetComponent<HealthComponent>();
		assert(health_ && "Not Find Health");
	}

	void SetConfig(const Config& config) 
	{
		max_ = config.max;
		maxLowerLimit_ = config.maxLowerLimit;
		lowerHealthRatio_ = config.lowerHealthRatio;
		regenPerSecond_ = config.regenPerSecond;
		regenDelaySeconds_ = config.regenDelaySeconds;
	}

	void Update(float deltaTime) override {
		// 崩れ中などで回復をロックされている間は何もしない
		if (regenLocked_ || !IsEnabled()) return;

		lowerLimit_ = std::min(health_->GetRatio() * lowerHealthRatio_ * maxLowerLimit_, max_);
		
		// 被弾直後はしばらく回復を止める
		if (regenDelayTimer_ > 0.0f) {
			regenDelayTimer_ = std::max(0.0f, regenDelayTimer_ - deltaTime);
			return;
		}

		if (current_ <= lowerLimit_) return;

		current_ = std::max(lowerLimit_, current_ - regenPerSecond_ * deltaTime);
		PublishChanged();
	}

	// ダメージ無しの怯みを実現するために amount < 0.0f
	void AddPostureDamage(float amount) {
		if (amount < 0.0f) return;
		current_ = std::min(max_, current_ + amount);	
		DelayRegenPosture(regenDelaySeconds_);
		PublishChanged();
	}

	void DelayRegenPosture(float amount)
	{
		regenDelayTimer_ = std::max(amount, regenDelaySeconds_);
	}

	// 自然回復をロックする(崩れ中など)。被弾(AddPostureDamage)では解除されない。
	void StopRegenPosture()
	{
		regenLocked_ = true;
	}

	// ロックを解除して自然回復を再開する。
	void ResumeRegenPosture()
	{
		regenLocked_ = false;
	}

	// 最大まで溜まっているか(=崩し発生条件)。
	bool IsBroken() const { return current_ >= max_; }

	// 崩し状態を演出し終えた後、体幹をリセットして次の削り合いに備える。
	void Reset() {
		current_ = lowerLimit_;
		regenDelayTimer_ = 0.0f;
		PublishChanged();
	}

	float GetCurrent() const { return current_; }
	float GetMax() const { return max_; }
	float GetRatio() const { return max_ > 0.0f ? current_ / max_ : 0.0f; }

	void SetLowerLimit(float lowerLimit) { lowerLimit_ = lowerLimit; }
	void SetRegenPerSecond(float regenPerSecond) { regenPerSecond_ = regenPerSecond; }
	void SetRegenDelaySeconds(float regenDelaySeconds) { regenDelaySeconds_ = regenDelaySeconds; }

private:
	void PublishChanged() {
		Events::PostureChanged e;
		e.source = Handle<GameObject>(GetOwner());
		e.ratio = GetRatio();
		GetOwner()->GetContext()->eventBus->Publish(e);
	}

	HealthComponent* health_ = nullptr;

	float max_;
	float current_;

	// trueの間は自然回復しない(StopRegenPosture/ResumeRegenPostureで切り替える)
	bool regenLocked_ = false;

	// 回復できる下限
	float lowerLimit_ = 0;
	float maxLowerLimit_ = PostureConfig{}.maxLowerLimit;
	float lowerHealthRatio_ = PostureConfig{}.lowerHealthRatio;

	// 1秒あたりの自然回復量
	float regenPerSecond_ = PostureConfig{}.regenPerSecond;

	// AddPostureDamage()を受けてから回復を再開するまでの秒数
	float regenDelaySeconds_ = PostureConfig{}.regenDelaySeconds;
	float regenDelayTimer_ = 0.0f;
};
