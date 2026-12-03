#pragma once

struct FatalityData;

class ISyncroAnimation {
public:
	virtual ~ISyncroAnimation() = default;

	// 致命(被致命)アニメーションを開始する。CanBeFatalized()がtrueの時だけ有効。
	virtual void NotifyLethalAnimation() = 0;

	// 致命を受け付けられる状態か(崩れ中か)。既定は不可(他の実装クラスを壊さないため非純粋)。
	virtual bool CanBeFatalized() const { return false; }

	// 致命の範囲・位置合わせ・プレイヤー側クリップ。致命できない相手はnullptr。
	virtual const FatalityData* GetFatalityData() const { return nullptr; }

	// 被致命クリップの長さ(秒)。2者の同期はこの長さを基準にする。
	virtual float GetFatalityDuration() const { return 0.0f; }

	// 致命が途中で中断された。被致命側は崩れ状態へ戻る。
	virtual void NotifyFatalityInterrupted() {}
};
