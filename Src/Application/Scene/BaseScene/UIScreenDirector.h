#pragma once
#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>
#include "IUIScreenEffect.h"
#include "Application/Core/EventBus/Events/UIScreenEvents.h"

class EventBus;
class ObjectManager;

// UI画面の読み込み・破棄と、表示・非表示の進行を担当する。BaseSceneが1つ持つ。
// 表示の要求はUIScreenRequest(シーンのバス)で受け、完了はUIScreenChangedで通知する
class UIScreenDirector
{
public:
	UIScreenDirector(ObjectManager& objManager, EventBus& bus);
	UIScreenDirector(const UIScreenDirector&) = delete;
	UIScreenDirector& operator=(const UIScreenDirector&) = delete;

	// 画面名で読み込む。読み込み済みなら何もしない。visible=falseなら非表示で読み込む
	bool Load(const std::string& screenName, bool visible);
	void Unload(const std::string& screenName);
	Handle<GameObject> Find(const std::string& screenName, const std::string& elementName) const;

	// 演出を名前で登録する(空・未登録の名前はフェードになる)。同名は登録済みを優先
	bool RegisterEffect(const std::string& name, std::unique_ptr<IUIScreenEffect> effect);

	// 生の経過時間で進める。完了通知は全画面の更新後にまとめて発行する
	void Update(float deltaTime);

private:
	struct Screen
	{
		std::vector<Handle<GameObject>> objects;	// 生成順(描画順・破棄用)
		std::unordered_map<std::string, Handle<GameObject>> byName;
		IUIScreenEffect* effect = nullptr;
		float visibility = 1.0f;	// 現在の度合い(0～1)
		float target = 1.0f;
		float duration = 0.0f;		// 0→1にかかる秒数
		bool dirty = false;			// 次の更新で演出を反映する
		bool notify = false;		// 到達したら完了を通知する
	};

	void OnRequest(const Events::UIScreenRequest& request);
	IUIScreenEffect* FindEffect(const std::string& name);

	ObjectManager& objManager_;
	EventBus& bus_;
	std::unordered_map<std::string, Screen> screens_;
	std::unordered_map<std::string, std::unique_ptr<IUIScreenEffect>> effects_;
	IUIScreenEffect* fade_ = nullptr;
	std::vector<std::pair<std::string, bool>> missing_;	// 未読み込みの画面への要求(画面名, visible)。次の更新で通知
	ScopedSubscriber requestSub_;
};