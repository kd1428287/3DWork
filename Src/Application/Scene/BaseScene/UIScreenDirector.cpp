#include "UIScreenDirector.h"
#include <algorithm>
#include "Application/main.h"
#include "Application/Definitions/UI/UIData.h"
#include "Application/Factories/Prefab/PrefabFactory.h"
#include "UIFadeEffect.h"
#include "UIInkSpreadEffect.h"

namespace
{
	// 長いフレームで演出が飛ばないよう、経過時間の上限にする
	constexpr float kMaxDeltaTime = 1.0f / 30.0f;
	constexpr const char* kDefaultEffect = "Fade";
}

UIScreenDirector::UIScreenDirector(ObjectManager& objManager, EventBus& bus)
	: objManager_(objManager), bus_(bus)
{
	fade_ = effects_.emplace(kDefaultEffect, std::make_unique<UIFadeEffect>()).first->second.get();
	effects_.emplace("InkSpread", std::make_unique<UIInkSpreadEffect>());

	requestSub_ = bus_.SubscribeScoped<Events::UIScreenRequest>(
		[this](const Events::UIScreenRequest& e) { OnRequest(e); });
}

bool UIScreenDirector::Load(const std::string& screenName, bool visible)
{
	if (screens_.count(screenName) > 0) return true;

	const auto fail = [&screenName](const char* reason)
		{
			KdDebugGUI::Instance().AddLog("LoadUI(%s): %s\n", screenName.c_str(), reason);
			return false;
		};

	UIManifest manifest;
	if (!LoadUIManifest(kUIManifestPath, manifest)) return fail("画面一覧を読み込めません");

	const int index = manifest.Find(screenName);
	if (index < 0) return fail("画面一覧に未登録です");

	UIFile file;
	if (!LoadUIFile(manifest.screens[index].path, file)) return fail("画面のJSONを読み込めません");

	// 生成順がそのまま描画順になる。visibleはエディタ専用なので全要素を生成する
	std::vector<const UIElement*> order;
	CollectUIDrawOrder(file.elements, false, order);
	if (order.empty()) return fail("要素がありません");

	Screen screen;
	for (const UIElement* element : order)
	{
		GameObject* obj = PrefabFactory::Create(objManager_, *element);
		if (!obj) { fail("要素の生成に失敗しました"); continue; }

		const Handle<GameObject> handle(obj);
		screen.objects.push_back(handle);

		// 名前の重複は先のものを優先する
		if (!screen.byName.emplace(element->name, handle).second) fail("要素名が重複しています");
	}
	if (screen.objects.empty()) return false;

	screen.effect = fade_;
	screen.visibility = screen.target = visible ? 1.0f : 0.0f;

	// 描画される前に初期状態を反映する
	Screen& loaded = screens_.emplace(screenName, std::move(screen)).first->second;
	loaded.effect->Apply(loaded.objects, loaded.visibility);
	return true;
}

void UIScreenDirector::Unload(const std::string& screenName)
{
	const auto it = screens_.find(screenName);
	if (it == screens_.end()) return;

	for (const auto& handle : it->second.objects) { objManager_.Destroy(handle); }
	screens_.erase(it);
}

Handle<GameObject> UIScreenDirector::Find(const std::string& screenName, const std::string& elementName) const
{
	const auto screen = screens_.find(screenName);
	if (screen == screens_.end()) return Handle<GameObject>{};

	const auto element = screen->second.byName.find(elementName);
	return element != screen->second.byName.end() ? element->second : Handle<GameObject>{};
}

bool UIScreenDirector::RegisterEffect(const std::string& name, std::unique_ptr<IUIScreenEffect> effect)
{
	if (!effect || name.empty()) return false;
	return effects_.emplace(name, std::move(effect)).second;
}

IUIScreenEffect* UIScreenDirector::FindEffect(const std::string& name)
{
	if (name.empty()) return fade_;

	const auto it = effects_.find(name);
	if (it != effects_.end()) return it->second.get();

	KdDebugGUI::Instance().AddLog("UIScreen: 未登録の演出です(%s)。フェードで代用します\n", name.c_str());
	return fade_;
}

void UIScreenDirector::OnRequest(const Events::UIScreenRequest& request)
{
	const auto it = screens_.find(request.screen);
	if (it == screens_.end())
	{
		// 待ち続けて進行が止まらないよう、完了だけは通知する
		KdDebugGUI::Instance().AddLog("UIScreen: 未読み込みの画面です(%s)\n", request.screen.c_str());
		missing_.emplace_back(request.screen, request.visible);
		return;
	}

	// 逆の要求は、現在の度合いから折り返す。すでに到達済みでも次の更新で通知する
	Screen& screen = it->second;
	screen.target = request.visible ? 1.0f : 0.0f;
	screen.duration = (std::max)(request.duration, 0.0f);
	screen.effect = FindEffect(request.effect);
	screen.notify = true;
	screen.dirty = true;
}

void UIScreenDirector::Update(float deltaTime)
{
	const float dt = (std::min)(deltaTime, kMaxDeltaTime);

	std::vector<std::pair<std::string, bool>> done;
	done.swap(missing_);

	for (auto& [name, screen] : screens_)
	{
		if (screen.visibility != screen.target)
		{
			const float step = screen.duration > 0.0f ? dt / screen.duration : 1.0f;
			screen.visibility = screen.visibility < screen.target
				? (std::min)(screen.visibility + step, screen.target)
				: (std::max)(screen.visibility - step, screen.target);
			screen.dirty = true;
		}

		if (screen.dirty)
		{
			screen.effect->Apply(screen.objects, screen.visibility);
			screen.dirty = false;
		}

		if (screen.notify && screen.visibility == screen.target)
		{
			screen.notify = false;
			done.emplace_back(name, screen.target >= 1.0f);
		}
	}

	// 通知先が画面の読み込み・要求を行っても安全なよう、走査の後で発行する
	for (const auto& [screenName, visible] : done)
	{
		Events::UIScreenChanged e;
		e.screen = screenName;
		e.visible = visible;
		bus_.Publish(e);
	}
}
