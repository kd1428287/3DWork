#pragma once
#include <functional>
#include <string>
#include <vector>
#include "nlohmann/json.hpp"
#include "FeedbackAction.h"

// 演出アクションの種類の登録表。種類名(SE/Effect/...)から、JSONを読んでアクションを生成する。
// 初期値JSONはエディタの入力欄の自動生成に使う(ComponentRegistryと同じ流儀)。
class FeedbackActionRegistry
{
public:
	using Factory = std::function<FeedbackActionPtr(const nlohmann::json& params)>;

	static FeedbackActionRegistry& Instance();

	void Register(const std::string& type, nlohmann::ordered_json defaults, Factory factory);

	// 未登録の種類やJSONの型が不正な場合はnullptr
	FeedbackActionPtr Create(const std::string& type, const nlohmann::json& params) const;

	// 種類ごとの初期値(メンバの宣言順を保持)。未登録ならnullptr
	const nlohmann::ordered_json* FindDefaultParams(const std::string& type) const;

	// 登録順の種類名(エディタの候補表示用)
	std::vector<std::string> GetTypeNames() const;

private:
	FeedbackActionRegistry();

	struct Entry
	{
		std::string				type;
		nlohmann::ordered_json	defaults;
		Factory					factory;
	};

	std::vector<Entry> entries_;
};

// 組み込みの種類(SE/CameraShake/HitStop/Effect/Distortion)を登録する(FeedbackActions.cpp)
void RegisterBuiltinFeedbackActions(FeedbackActionRegistry& registry);
