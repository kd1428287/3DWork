#pragma once

#include "SpriteFrame.h"

// スプライトシートの名前付き切り出し範囲を管理する(全体で共通)
class SpriteAtlas {
public:
	static SpriteAtlas& Instance()
	{
		static SpriteAtlas instance;
		return instance;
	}

	// アトラス定義JSONを読み込み、フレームとキー・ボタンとの対応を登録する。失敗でfalse
	bool Load(const std::string& jsonPath);

	// フレームを1つ登録する。同名は上書き。srcを省略するとテクスチャ全体
	void AddFrame(const std::string& name, const std::string& texturePath, const Math::Rectangle& src = Math::Rectangle());
	// 名前からフレームを取得する。無ければfalse
	bool GetFrame(const std::string& name, SpriteFrame& out) const;

	void Clear() { m_frames.clear(); }

private:
	SpriteAtlas() = default;

	std::unordered_map<std::string, SpriteFrame> m_frames;
};
