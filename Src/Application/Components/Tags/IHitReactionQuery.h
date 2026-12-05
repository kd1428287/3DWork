#pragma once

class IHitReactionQuery
{
public:
	virtual ~IHitReactionQuery() = default;

	// 今パリィ猶予中か(Guard開始直後の弾き判定ウィンドウ)。
	virtual bool IsInParryWindow() const = 0;

	// 今ガード中か(パリィ猶予を過ぎた通常ブロック状態も含む)。
	virtual bool IsGuarding() const = 0;

	// 今ハイパーアーマー中か(被弾してもスタガーせず、ダメージを軽減して受ける状態)。
	// 能動的なガード(IsGuarding)とは別。ダメージ処理はブロック同様だが、演出上は通常被弾として扱う。
	// 既定はアーマーなし。
	virtual bool IsHyperArmor() const { return false; }

	// 通常被弾によるスタン相当の反応に入ってほしい、という通知。
	// スタン時間は受け取った側のStateが決める(isLargeは体幹崩壊による大スタンか)。
	virtual void EnterStagger(bool isLarge) = 0;

	// パリィが成立した、という通知(自分自身がパリィした側)。
	// 専用の成功モーションを再生してほしい合図として使う。
	virtual void NotifyParrySuccess() = 0;

	// 通常ブロックで被弾した、という通知(自分自身がガードした側)。
	// パリィ成功ほど特別な演出ではないが、被弾の都度ヒットリアクションの
	// アニメーションを再生してほしい合図として使う。
	virtual void NotifyGuardHit() = 0;

	// 体幹崩壊(満タン)の扱いを自前で行うか。trueなら体幹をResetせずEnterStagger(true)だけ通知し、
	// 崩れ状態への遷移とResetは受け取った側が行う。既定は従来どおり(false)。
	virtual bool HandlesPostureBreak() const { return false; }

	// 今無敵か(回避中・致命中など)。trueなら被弾を一切受け付けない。既定は無敵なし。
	virtual bool IsInvincible() const { return false; }
};
