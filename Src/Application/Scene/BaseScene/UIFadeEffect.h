#pragma once
#include "IUIScreenEffect.h"
#include "Application/Components/Graphics/UI/UITransformComponent.h"

// 各要素のUITransformのalphaをvisibilityにするフェード
class UIFadeEffect : public IUIScreenEffect
{
public:
	void Apply(const std::vector<Handle<GameObject>>& elements, float visibility) override
	{
		for (const auto& handle : elements)
		{
			GameObject* obj = handle.Resolve();
			if (!obj) continue;

			if (auto* ui = obj->GetComponent<UITransformComponent>()) ui->SetAlpha(visibility);
		}
	}
};
