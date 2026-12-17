#pragma once
#include <string>

// 効果音ID(論理IDまたはファイルパス)。空なら鳴らさない。
// 被弾/ブロックのSEは攻撃側のAttackVisualData(SEName)で指定する。
struct EnemySoundData
{
	std::string attackSwing;	// 攻撃判定の発生時
	std::string roar = "Asset/Sounds/Game/Roar.wav";	// 咆哮(Behaviorから使う)
	std::string death;
};
