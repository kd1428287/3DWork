#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

class EventBus;

// チュートリアルの説明1回分の進行。各フェーズで使い回す。
// 表示 → 入力待ち → 非表示の間、ゲームを止めて入力をロックする。
// 複数ページは先頭から順に表示し、停止とロックは最後のページが閉じるまで維持する。
// 最初の説明は、各コンポーネントのAwake(購読)が済む初回のOnUpdate以降に始めること
class TutorialGuide
{
public:
	// busはシーンのバス(画面の表示要求・完了通知と、時間停止の発行に使う)
	void Init(EventBus& bus);
	// 実行中なら停止とロックを解除し、購読をやめる。シーンの依存が破棄される前に呼ぶ
	void Finalize();

	// 画面名の配列を先頭から順に表示する。実行中・空は無視してfalse
	bool Start(const std::vector<std::string>& pages);
	// 毎フレーム呼ぶ。入力待ちと進行を行う
	void Update(float dt);
	// 実行中のものを打ち切る。停止とロックを解除し、画面は即時に隠す
	void Cancel();

	bool IsRunning() const { return phase_ != Phase::Idle; }
	// 直近のStartが最後まで終わっている(次のStartでfalseに戻る)
	bool IsFinished() const { return finished_; }

private:
	enum class Phase { Idle, Showing, Waiting, Hiding };

	void RequestScreen(bool visible, bool instant);
	// pageIndex_のページを表示する(停止とロックは触らない)
	void ShowPage();
	void SetInputLock(bool locked);
	// 停止とロックを解除する(重ねて呼んでも安全)
	void Release();
	void Finish();

	EventBus* bus_ = nullptr;
	Phase phase_ = Phase::Idle;
	std::vector<std::string> pages_;
	std::size_t pageIndex_ = 0;
	std::string screen_;	// 表示中のページ
	bool finished_ = false;

	uint64_t pauseId_ = 0;	// 時間停止の要求id(0なら停止していない)
	bool locked_ = false;

	// コールバックはフラグを立てるだけにし、処理はUpdateで行う
	bool shown_ = false;
	bool hidden_ = false;

	ScopedSubscriber changedSub_;	// UIScreenChanged(自分の画面名だけ受け取る)
};
