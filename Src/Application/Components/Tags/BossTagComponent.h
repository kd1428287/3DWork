#pragma once

// 付けたオブジェクトをシーンのボス(SceneContext::boss)として登録する
class BossTagComponent : public ComponentBase
{
public:
	explicit BossTagComponent(GameObject* owner) : ComponentBase(owner) {}

	void Start() override
	{
		GetOwner()->GetContext()->objectManager->SetBoss(Handle<GameObject>(GetOwner()));
	}
};
