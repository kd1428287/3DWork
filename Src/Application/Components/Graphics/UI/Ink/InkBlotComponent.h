#pragma once
#include "../UITransformComponent.h"

// Prefab/JSONから受け取る設定(paramsのキー名はメンバ名と同じ)
struct InkBlotConfig
{
	Math::Vector3	color = { 0.0f, 0.0f, 0.0f };
	float			opacity = 0.85f;
	float			noiseScale = 1.2f;
	float			roughness = 0.25f;	// 縁の凹凸
	float			tendril = 0.15f;	// にじみ(触手)
	float			tendrilFreq = 2.5f;
	float			softness = 0.08f;
	float			shapePower = 3.0f;	// 最終形。2=楕円、大きいほど角丸矩形
	float			seed = 0.0f;
};

// UITransformの矩形へ、進行度(0〜1)に応じて広がるインクの染みを描く
// 進行度はUIScreenの演出(UIInkSpreadEffect)が設定する
class InkBlotComponent : public ComponentBase, public IRenderable
{
public:
	using Config = InkBlotConfig;

	explicit InkBlotComponent(GameObject* owner) : ComponentBase(owner) {}

	// 進行度→広がりのカーブ。勢いよく広がり、ゆっくり止まる(UIEditorのプレビューと共用)
	static float EaseProgress(float progress)
	{
		const float inv = 1.0f - std::clamp(progress, 0.0f, 1.0f);
		return 1.0f - inv * inv * inv;
	}

	void SetConfig(const Config& config) { config_ = config; }
	void SetProgress(float progress) { progress_ = std::clamp(progress, 0.0f, 1.0f); }

	void Awake() override { ui_ = GetOwner()->GetComponent<UITransformComponent>(); }

	// ゆらぎはヒットストップ等に影響されない時間で進める
	void Update(float) override { time_ += GetOwner()->GetContext()->unscaledDeltaTime; }

	void DrawSprite() override
	{
		if (!ui_) ui_ = GetOwner()->GetComponent<UITransformComponent>();
		if (!ui_ || progress_ <= 0.0f) return;

		const float alpha = ui_->GetAlpha();
		Math::Vector2 min, size;
		if (alpha <= 0.0f || !ui_->ResolveRect(min, size) || size.x <= 0.0f || size.y <= 0.0f) return;

		KdSpriteShader::InkBlotParams p;
		p.Progress = EaseProgress(progress_);
		p.Aspect = size.x / size.y;
		p.NoiseScale = config_.noiseScale;
		p.Roughness = config_.roughness;
		p.Tendril = config_.tendril;
		p.TendrilFreq = config_.tendrilFreq;
		p.Softness = config_.softness;
		p.ShapePower = config_.shapePower;
		p.Seed = config_.seed;
		p.Time = time_;

		const Math::Color color(config_.color.x, config_.color.y, config_.color.z, config_.opacity * alpha);
		KdShaderManager::Instance().m_spriteShader.DrawInkBlot((int)min.x, (int)min.y, (int)size.x, (int)size.y, p, &color);
	}

private:
	UITransformComponent* ui_ = nullptr;
	Config config_;
	float progress_ = 1.0f;
	float time_ = 0.0f;
};
