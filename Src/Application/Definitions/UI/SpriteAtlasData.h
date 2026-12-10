#pragma once

#include <string>
#include <vector>

// スプライトシート1枚分の定義(JSONと1対1)。JSONの読み込みはSpriteAtlasData.cppに集約する
struct SpriteFrameDef
{
	std::string	name;
	int			x = 0, y = 0, w = 0, h = 0;	// 画像ピクセル座標、左上原点
};

struct SpriteKeyDef
{
	int			code = 0;	// VK_*などの入力コード
	std::string	frame;
};

// デバイス1つ分のキー画像。並びが表示の優先順位
struct SpriteKeyList
{
	std::string					device;	// KdInputManager::AddDeviceの登録名
	std::vector<SpriteKeyDef>	keys;
};

// ボタン名でフレームを直接指定する(キー画像より優先)
struct SpriteActionDef
{
	std::string	device;
	std::string	action;
	std::string	frame;
};

struct SpriteAtlasFile
{
	std::string					texture;
	std::vector<SpriteFrameDef>	frames;
	std::vector<SpriteKeyList>	keys;
	std::vector<SpriteActionDef>	actions;
};

// pathから読み込む。ファイルが無い/JSONとして壊れている場合はfalse(outは変更しない)
// 壊れた要素はスキップして続行する
bool LoadSpriteAtlasFile(const std::string& path, SpriteAtlasFile& out);

// キー名を入力コードに変換する。"VK_"は省略可、1文字は文字キー、数字2桁以上は数値
bool ParseKeyCode(const std::string& str, int& out);
