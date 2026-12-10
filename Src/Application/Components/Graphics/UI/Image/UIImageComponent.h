#pragma once

#include "../SpriteFrame.h"

class UITransformComponent;

// 画像(テクスチャが無ければ単色の矩形)を表示するUIコンポーネント
// 位置・pivot・拡大率・回転は同じオブジェクトのUITransformComponentから取得する(必須)。
// UITransformのsizeが0のときは、画像(切り出し範囲があればその大きさ)で表示する
class UIImageComponent : public ComponentBase, public IRenderable {
public:
	explicit UIImageComponent(GameObject* owner) :ComponentBase(owner) {}

	void Awake() override;
	void DrawSprite() override;

	// テクスチャのパス(Shift-JIS)。空文字なら単色の矩形になる。切り出しは解除される
	void SetTexture(const std::string& path);
	// SpriteAtlasに登録した名前で、スプライトシートの一部を表示する
	void SetFrame(const std::string& name);
	void SetFrame(const SpriteFrame& frame) { m_frame = frame; }
	// 現在のテクスチャの一部だけを表示する(画像ピクセル座標、左上原点)。w,hが0で全体
	void SetSourceRect(int x, int y, int w, int h) { m_frame.src = Math::Rectangle(x, y, w, h); }
	void SetColor(const Math::Color& color) { m_color = color; }

private:
	UITransformComponent* ui_ = nullptr;

	SpriteFrame		m_frame;
	Math::Color		m_color = { 1, 1, 1, 1 };
	bool			m_warned = false;
};
