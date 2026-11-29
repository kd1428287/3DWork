#pragma once

#include <cstdint>
#include "Event.h"

namespace Events
{
	// ロック中でも通す入力の種類(ビット。allowedInputsへ組み合わせて渡す)
	namespace InputKind
	{
		inline constexpr uint32_t None   = 0;
		inline constexpr uint32_t Move   = 1u << 0;
		inline constexpr uint32_t Attack = 1u << 1;
		inline constexpr uint32_t Charge = 1u << 2;
		inline constexpr uint32_t Evade  = 1u << 3;
		inline constexpr uint32_t Guard  = 1u << 4;
		inline constexpr uint32_t Camera = 1u << 5;
		inline constexpr uint32_t All    = 0xFFFFFFFFu;
	}

	// 操作・視点入力のロック切り替え(リザルト演出中など)。解除はlocked=falseを流す
	struct InputLockChanged : public Event
	{
		bool locked = true;
		// locked時に通す入力(InputKindの組み合わせ)。Noneなら全ロック。解除時は無視
		uint32_t allowedInputs = InputKind::None;

		// この入力が今回のロックで止められるか(購読側が自分の入力種別で判定する用)
		bool IsBlocked(uint32_t kind) const { return locked && (allowedInputs & kind) == 0; }
	};
}
