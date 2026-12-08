#pragma once
#include <algorithm>
#include "IUIScreenEffect.h"
#include "Application/Components/Graphics/UI/UITransformComponent.h"
#include "Application/Components/Graphics/UI/Ink/InkBlotComponent.h"

// 染みの要素は進行度へ、それ以外は染みが広がってから現れる(閉じる時は逆順)
class UIInkSpreadEffect : public IUIScreenEffect
{
public:
	void Apply(const std::vector<Handle<GameObject>>& elements, float visibility) override
	{
		const float textAlpha = std::clamp((visibility - kTextStart) / (1.0f - kTextStart), 0.0f, 1.0f);

		for (const auto& handle : elements)
		{
			GameObject* obj = handle.Resolve();
			if (!obj) continue;

			auto* ui = obj->GetComponent<UITransformComponent>();
			if (auto* blot = obj->GetComponent<InkBlotComponent>())
			{
				blot->SetProgress(visibility);
				if (ui) ui->SetAlpha(1.0f);
			}
			else if (ui)
			{
				ui->SetAlpha(textAlpha);
			}
		}
	}

private:
	static constexpr float kTextStart = 0.5f;	// 文字が現れ始める進行度
};
