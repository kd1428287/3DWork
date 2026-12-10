#include "Framework/KdFramework.h"

#include "UIImageComponent.h"
#include "../SpriteAtlas.h"
#include "Application/Components/Graphics/UI/UITransformComponent.h"

void UIImageComponent::Awake()
{
	ui_ = GetOwner()->GetComponent<UITransformComponent>();
}

void UIImageComponent::SetTexture(const std::string& path)
{
	m_frame = SpriteFrame();
	if (path.empty()) return;

	if (!KdFileExistence(path))
	{
		OutputDebugStringA(("UIImageComponent: texture not found: " + path + "\n").c_str());
		return;
	}

	m_frame.texture = KdAssets::Instance().m_textures.GetData(path);
}

void UIImageComponent::SetFrame(const std::string& name)
{
	SpriteFrame frame;
	if (!SpriteAtlas::Instance().GetFrame(name, frame))
	{
		OutputDebugStringA(("UIImageComponent: frame not found: " + name + "\n").c_str());
		m_frame = SpriteFrame();
		return;
	}
	m_frame = frame;
}

void UIImageComponent::DrawSprite()
{
	// UITransformがAwake後に追加された場合に備えて、ここでも探す
	if (!ui_) ui_ = GetOwner()->GetComponent<UITransformComponent>();
	if (!ui_)
	{
		if (!m_warned)
		{
			m_warned = true;
			OutputDebugStringA("UIImageComponent: UITransformComponent is required\n");
		}
		return;
	}

	// 透明なら描画しない。alphaは色に掛ける
	const float alpha = ui_->GetAlpha();
	if (alpha <= 0.0f) return;
	Math::Color color = m_color;
	color.w *= alpha;

	Math::Vector2 base;
	if (!ui_->Resolve(base)) return;

	const Math::Vector2 scale = ui_->GetScale();
	const Math::Vector2 pivot = ui_->GetPivot();

	// sizeが0なら画像(切り出し範囲)の大きさで表示する
	Math::Vector2 size(ui_->GetSize().x * scale.x, ui_->GetSize().y * scale.y);
	if (size.x == 0.0f && size.y == 0.0f && m_frame.IsValid())
	{
		size = Math::Vector2(m_frame.Width() * scale.x, m_frame.Height() * scale.y);
	}
	if (size.x <= 0.0f || size.y <= 0.0f) return;

	// 左下の座標(Y上向き)
	const Math::Vector2 min = base - Math::Vector2(size.x * pivot.x, size.y * pivot.y);

	auto& shader = KdShaderManager::Instance().m_spriteShader;

	// 回転は基準点まわり。描画後にIdentityへ戻す
	const bool rotated = ui_->GetRotation() != 0.0f;
	if (rotated) shader.SetMatrix(ui_->GetRotationMatrix(base));

	if (m_frame.IsValid())
	{
		// pivot(0,0)で左下基準になる。srcがあればその範囲だけ表示する
		shader.DrawTex(m_frame.texture.get(), (int)min.x, (int)min.y, (int)(size.x + 0.5f), (int)(size.y + 0.5f), m_frame.SrcRect(), &color, Math::Vector2(0.0f, 0.0f));
	}
	else
	{
		shader.DrawBox((int)(min.x + size.x * 0.5f), (int)(min.y + size.y * 0.5f),
			(int)(size.x * 0.5f), (int)(size.y * 0.5f), &color, true);
	}

	if (rotated) shader.SetMatrix(Math::Matrix::Identity);
}
