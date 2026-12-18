
#pragma once

// 向きの制御。MovementはPlayerMovementDriverが移動方向/ロック状況に合わせて調整する。
enum class PlayerFacingMode { Off, Movement, AttackTarget };

// Stateごとの静的な性質。遷移のたびにPlayerStatusControllerが適用する(実行中の状態では変えない)。
// 既定値は行動中の拘束状態(移動/向き不可、コンボは切断)。
struct PlayerStateTraits
{
	bool movementEnabled = false;	// 通常移動を許可する
	PlayerFacingMode facing = PlayerFacingMode::Off;
	bool startsCombo = false;	// 入った時点で新しい攻撃の開始として扱う
	bool opensComboWindowOnReturn = false;	// Noneへ戻った時にコンボ猶予を開く
};
