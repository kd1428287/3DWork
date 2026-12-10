#pragma once

// テクスチャの一部(スプライトシート上の1枚)を表す
struct SpriteFrame
{
	std::shared_ptr<KdTexture>	texture;
	// 切り出し範囲。画像ピクセル座標で左上原点・Y下向き。幅か高さが0ならテクスチャ全体
	Math::Rectangle				src;

	bool IsValid() const { return texture != nullptr; }
	bool HasSrc() const { return src.width > 0 && src.height > 0; }

	// 表示する元の大きさ(px)
	int Width() const { return HasSrc() ? (int)src.width : (texture ? (int)texture->GetWidth() : 0); }
	int Height() const { return HasSrc() ? (int)src.height : (texture ? (int)texture->GetHeight() : 0); }

	// DrawTexのsrcRect引数に渡す。全体ならnullptr
	const Math::Rectangle* SrcRect() const { return HasSrc() ? &src : nullptr; }
};
