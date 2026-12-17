#pragma once
#include <string>
#include "Application/Definitions/Character/Enemy/EnemyAIData.h"

// EnemyStatusControllerの初期設定(Prefab/JSONから渡す値)。PlayerStatusControllerConfigと対になる。
// behaviorは行動ロジックの具象クラスを選ぶキー。attackTablePathを指定すると、
// data.attacks/gapCloserAttacksはそのファイルの内容で上書きされる(未指定ならdataの値を使う)。
// 手順5でdataを役割別(判断用/実行用)に分割する予定。
struct EnemyStatusControllerConfig
{
	std::string behavior;
	std::string attackTablePath;
	EnemyAIData data;
};
