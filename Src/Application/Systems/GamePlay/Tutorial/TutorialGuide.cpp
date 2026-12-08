#include "TutorialGuide.h"
#include "Application/main.h"
#include "Application/Core/EventBus/EventBus.h"
#include "Application/Core/EventBus/Events/InputLockEvents.h"
#include "Application/Core/EventBus/Events/TimeScaleEvents.h"
#include "Application/Core/EventBus/Events/UIScreenEvents.h"

namespace
{
	// 説明を閉じる入力
	constexpr const char* kCloseAction = "UIConfirm";

	// 説明ページの表示演出(UIScreenDirectorに登録済みの名前)と、開閉にかける秒数
	constexpr const char* kGuideEffect = "InkSpread";
	constexpr float kGuideDuration = 0.7f;
}

void TutorialGuide::Init(EventBus& bus)
{
	Finalize();
	bus_ = &bus;

	changedSub_ = bus_->SubscribeScoped<Events::UIScreenChanged>(
		[this](const Events::UIScreenChanged& e) {
			if (e.screen != screen_) return;
			if (phase_ == Phase::Showing && e.visible) shown_ = true;
			else if (phase_ == Phase::Hiding && !e.visible) hidden_ = true;
		});
}

void TutorialGuide::Finalize()
{
	Cancel();
	changedSub_.reset();
	bus_ = nullptr;
}

bool TutorialGuide::Start(const std::vector<std::string>& pages)
{
	if (!bus_ || phase_ != Phase::Idle || pages.empty()) return false;

	pages_ = pages;
	pageIndex_ = 0;
	finished_ = false;

	Events::PublishPause(*bus_, pauseId_);
	SetInputLock(true);
	ShowPage();
	return true;
}

void TutorialGuide::ShowPage()
{
	screen_ = pages_[pageIndex_];
	shown_ = false;
	hidden_ = false;
	phase_ = Phase::Showing;
	RequestScreen(true, false);
}

void TutorialGuide::Update(float dt)
{
	switch (phase_) {
	case Phase::Showing:
		if (shown_) {
			shown_ = false;
			phase_ = Phase::Waiting;	// 入力はここから受け付ける
		}
		break;

	case Phase::Waiting:
		if (KdInputManager::Instance().IsPress(kCloseAction)) {
			hidden_ = false;
			phase_ = Phase::Hiding;
			RequestScreen(false, false);
		}
		break;

	case Phase::Hiding:
		if (!hidden_) break;
		// Idleを経由せず、停止とロックを維持したまま次のページへ
		if (++pageIndex_ < pages_.size()) ShowPage();
		else Finish();
		break;

	case Phase::Idle:
		break;
	}
}

void TutorialGuide::Cancel()
{
	if (phase_ == Phase::Idle) return;

	RequestScreen(false, true);
	Release();
	phase_ = Phase::Idle;
	screen_.clear();
	pages_.clear();
}

void TutorialGuide::RequestScreen(bool visible, bool instant)
{
	if (!bus_) return;

	Events::UIScreenRequest e;
	e.screen = screen_;
	e.visible = visible;
	e.effect = kGuideEffect;
	e.duration = instant ? 0.0f : kGuideDuration;
	bus_->Publish(e);
}

void TutorialGuide::SetInputLock(bool locked)
{
	// ロックは回数を数えないので、他のロックと重なると先に解除される
	Events::InputLockChanged e;
	e.locked = locked;
	GLOBALEVENT->Publish(e);
	locked_ = locked;
}

void TutorialGuide::Release()
{
	if (pauseId_ != 0 && bus_) Events::PublishPauseCancel(*bus_, pauseId_);
	pauseId_ = 0;

	if (locked_) SetInputLock(false);
}

void TutorialGuide::Finish()
{
	Release();
	phase_ = Phase::Idle;
	screen_.clear();
	pages_.clear();
	finished_ = true;
}
