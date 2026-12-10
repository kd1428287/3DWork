#pragma once

#include "../SpriteFrame.h"

class KdFontSprite;
class UITransformComponent;

// 文字列描画コンポーネント
// 位置・pivot・拡大率は同じオブジェクトのUITransformComponentから取得する(必須)
// 文字列中の (*名前*) は画像に置き換えて表示する。名前にはKdInputManagerのボタン名を書く
// 入力中のデバイスでそのボタンに割り当てられたキーのうち、RegisterKeyIconで登録済みの画像を使う
class TextComponent : public ComponentBase, public IRenderable {
public:
	// 複数行のときの行ごとの揃え。文字ブロック全体の位置はUITransformのpivotで決まる
	enum class Align { Left, Center, Right };

	explicit TextComponent(GameObject* owner) :ComponentBase(owner) {}

	void Awake() override;
	void DrawSprite() override;

	// 文字列(Shift-JIS)。'\n'で改行、(*ボタン名*)でキー画像の挿入ができる
	void SetText(const std::string& text);
	// KdFontManager::AddFontで登録済みのフォント番号(0～9)
	void SetFontNo(int fontNo);
	// アンチエイリアス 0:なし 1:2x 2:4x 3:8x
	void SetAntiAliasing(int level);

	void SetAlign(Align align) { m_align = align; }
	void SetColor(const Math::Color& color) { m_color = color; }
	// アウトライン。widthは基準解像度でのpx(0で無効)。拡大率に連動して太くなる
	void SetOutline(int width, const Math::Color& color) { m_outlineWidth = std::max(0, width); m_outlineColor = color; }
	// アイコンの高さ。行の高さに対する倍率(既定1.0)
	void SetIconScale(float scale) { m_iconScale = std::max(0.0f, scale); m_dirty = true; }

	const std::string& GetText() const { return m_text; }

	// 作り直しを要求する(アイコン登録を変えた後など)
	void Refresh() { m_dirty = true; }

	// キー1つ分の画像登録(全TextComponent共通)。codeはVK_*などの入力コード
	// deviceはKdInputManager::AddDeviceの登録名。ボタンに複数キーが割り当てられている場合は、先に登録したキーの画像を使う
	// frameはSpriteAtlasの切り出し。pathは画像1枚をそのまま使う
	static void RegisterKeyIcon(int code, const SpriteFrame& frame, const std::string& device);
	static void RegisterKeyIcon(int code, const std::string& path, const std::string& device);

	// ボタン名で画像を直接指定する(キー画像より優先。固定で出したいとき用)
	// deviceが空なら全デバイス共通で、キー画像が見つからないときの最後の手段になる
	static void RegisterIcon(const std::string& name, const SpriteFrame& frame, const std::string& device = "");
	static void RegisterIcon(const std::string& name, const std::string& path, const std::string& device = "");
	static void ClearIcons();

private:
	// 1行を構成する要素。文字列かアイコンのどちらか一方が入る
	struct Segment
	{
		std::shared_ptr<KdFontSprite>	text;
		SpriteFrame						icon;
		float							width = 0;	// 拡大率適用前の幅
		float							height = 0;	// アイコンのみ使用
	};
	struct Line
	{
		std::vector<Segment>	segments;
		float					width = 0;	// 拡大率適用前の行の幅
	};

	// 行ごとの要素を作り直す
	void Rebuild();
	// 1行を文字列とアイコンに分解する
	void ParseLine(const std::string& line, Line& out);

	UITransformComponent* ui_ = nullptr;

	std::string			m_text;
	int					m_fontNo = 0;
	int					m_antiAliasing = 3;

	Align				m_align = Align::Left;
	Math::Color			m_color = { 1, 1, 1, 1 };
	int					m_outlineWidth = 0;
	Math::Color			m_outlineColor = { 0, 0, 0, 1 };
	float				m_iconScale = 1.0f;

	std::vector<Line>	m_lines;
	float				m_lineHeight = 0;
	bool				m_dirty = true;
	bool				m_warned = false;

	bool				m_hasIconToken = false;		// (*名前*)を含むか
	uint32_t			m_builtDeviceVersion = 0;	// 作成時の入力デバイス世代
};
