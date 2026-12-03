#pragma once

#include <functional>
#include <string>
#include <vector>

#include "nlohmann/json_fwd.hpp"
#include "Application/Definitions/Map/MapData.h"	// ComponentEntryの定義

// ComponentEntryの配列(=オブジェクトが持つコンポーネント構成)を編集する汎用Inspector UI。
class ComponentInspector
{
public:

	using RequestUndoFn = std::function<void()>;
	using OnEditedFn = std::function<void(const std::string& componentType)>;

	// コンポーネント一覧(追加/削除ボタン + 各コンポーネントのparams編集UI)を描画する
	static void DrawList(
		std::vector<ComponentEntry>& components,
		const RequestUndoFn& requestUndoCheckpoint,
		const OnEditedFn& onComponentEdited = nullptr);

	// 演出アクションの配列(各要素は { [trigger], type, 種類ごとの項目 })を編集する。
	// showTriggerがfalseなら、攻撃側のhitFeedback用にtriggerの列と区画を出さない。編集されたらtrue
	static bool DrawFeedbackActions(nlohmann::json& actions, bool showTrigger, const RequestUndoFn& requestUndoCheckpoint);
};