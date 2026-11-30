#pragma once
#include <optional>
#include "GaugeBar.h"
#include "GaugeBinding.h"
#include "../UITransformComponent.h"

// ゲージの監視対象(シーン内の役割で指定する)
enum class GaugeRole { Player, Boss };

// 画面固定のゲージ1本。位置と大きさは同じオブジェクトのUITransformで指定する(必須)
// 対象がいない間は非表示で待つ。ボスは死亡後も非表示にする
class GaugeComponent : public ComponentBase, public IRenderable
{
public:
	explicit GaugeComponent(GameObject* owner) : ComponentBase(owner) {}

	// AddComponent直後(Startより前)に呼ぶこと。colorを省略するとプリセットの色
	void Configure(GaugeBarType type, GaugeRole role, const std::optional<Math::Color>& color = std::nullopt)
	{
		type_ = type;
		role_ = role;
		bar_.emplace(type);
		if (color) bar_->Preset().fillColor = *color;
	}

	void Start() override
	{
		ui_ = GetOwner()->GetComponent<UITransformComponent>();
		if (!ui_) OutputDebugStringA("GaugeComponent: UITransformComponent is required\n");
		if (!bar_) bar_.emplace(type_);

		bar_->Load();
		binding_.Init(GetOwner()->GetSceneEventBus());
	}

	void Update(float) override
	{
		if (!bar_) return;

		const auto* ctx = GetOwner()->GetContext();
		if (binding_.SetTarget(role_ == GaugeRole::Player ? ctx->player : ctx->boss)) bar_->Reset();

		GameObject* target = binding_.Resolve();
		const bool alive = target && (role_ == GaugeRole::Player || !binding_.IsDied());
		const std::optional<float> ratio = alive ? ReadGaugeRatio(*target, type_) : std::nullopt;

		// UIの演出はヒットストップ等に影響されないよう、スケールなしの経過時間で進める
		visible_ = ratio.has_value();
		if (visible_) bar_->Update(ctx->unscaledDeltaTime, *ratio);
	}

	void DrawSprite() override
	{
		Math::Vector2 min, size;
		if (!visible_ || !ui_ || !ui_->ResolveRect(min, size)) return;

		// 画面演出のフェードを反映する(alpha 0なら描かない)
		const float alpha = ui_->GetAlpha();
		if (alpha <= 0.0f) return;

		bar_->Draw(KdShaderManager::Instance().m_spriteShader, min, size, { 0.0f, 0.0f },
			Math::Color(1.0f, 1.0f, 1.0f, alpha));
	}

private:
	UITransformComponent* ui_ = nullptr;
	GaugeBinding binding_;
	std::optional<GaugeBar> bar_;
	GaugeBarType type_ = GaugeBarType::Health;
	GaugeRole role_ = GaugeRole::Player;
	bool visible_ = false;
};