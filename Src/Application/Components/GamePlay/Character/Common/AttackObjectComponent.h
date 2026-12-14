#pragma once
#include "WeaponComponent.h"

struct AttackObjectConfig
{
	float lifetime = 0.1f;	// 判定が残る秒数
};

// 独立した攻撃判定の判定開始と寿命を管理する
class AttackObjectComponent : public ComponentBase
{
public:
	using Config = AttackObjectConfig;

	explicit AttackObjectComponent(GameObject* owner) : ComponentBase(owner) {}

	void SetConfig(const Config& config) { config_ = config; }

	// WeaponComponent::Awakeが判定を閉じるため、Startで開く
	void Start() override
	{
		if (WeaponComponent* weapon = GetOwner()->GetComponent<WeaponComponent>()) {
			weapon->SetHitBoxEnabled(true);
		}
	}

	void Update(float deltaTime) override
	{
		elapsed_ += deltaTime;
		if (elapsed_ >= config_.lifetime) GetOwner()->GetContext()->objectManager->Destroy(GetOwner());
	}

private:
	Config config_;
	float elapsed_ = 0.0f;
};
