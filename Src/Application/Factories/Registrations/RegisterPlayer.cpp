// Player専用のコンポーネント登録。

#include "Application/Factories/ComponentRegistry.h"
#include "Application/Factories/Registrations/RegisterFunctions.h"
#include "Application/Factories/Registrations/RegistrationHelpers.h"
#include "Application/Definitions/Json/KdJson.h"
#include "Application/Definitions/Loaders/DefinitionJson.h"
#include "Application/Factories/Json/PlayerConfigJson.h"
#include "Application/Definitions/Loaders/PlayerAttackTableLoader.h"
#include "Application/Definitions/Character/Player/PlayerDefinitionJson.h"

#include "Application/Components/GamePlay/Character/Player/PlayerComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerAttackSelector.h"
#include "Application/Components/GamePlay/Character/Player/PlayerCombatMovementComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerFacingComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerInputComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerLockOnComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerMovementAnimationComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerStatusController.h"
#include "Application/Components/GamePlay/Character/Player/PlayerInkGaugeComponent.h"
#include "Application/Components/GamePlay/Character/Player/PlayerFatalityComponent.h"
#include "Application/Components/GamePlay/Character/Player/ScriptedPlayerInputDevice.h"

#include <memory>

using namespace Registration;

// 接続を伴う型のparams。ODR違反を避けるため、マクロも含めて無名名前空間に入れる。
namespace
{
	struct PlayerAttackSelectorParams
	{
		std::string attackTablePath;
	};
	COMPONENT_PARAMS_DEFINE_TYPE(PlayerAttackSelectorParams, attackTablePath)

		// コンボ木は専用ファイルから読む。読み込みに失敗しても、空のテーブルでコンポーネントは追加する。
		void BuildPlayerAttackSelector(BuildContext& ctx, const PlayerAttackSelectorParams& p)
	{
		PlayerAttackTable table;
		if (!PlayerAttackTableLoader::LoadFromFile(p.attackTablePath, table)) {
			OutputDebugStringA(("PlayerAttackSelector: attack table load failed: " + p.attackTablePath + "\n").c_str());
		}
		ctx.Add<PlayerAttackSelector>()->SetAttackTable(table);
	}

	// --- 検証用(一時対応) ---
	// Prefab生成後にPlayerInputへ触る手段がないため、生成時に入力デバイスを台本へ差し替える。
	// 検証が終わったらkVerifyScenarioをNoneに戻す(または本ブロックごと削除する)。
	enum class VerifyScenario { None, Full, Combo, EvadeCancel, Charge, GuardRelease, LockToggle, EvadeAttackSameFrame, Engage };
	constexpr VerifyScenario kVerifyScenario = VerifyScenario::Full;

	using Script = ScriptedPlayerInputDevice;

	// 各区間は末尾で無入力のまま待ち、Noneへ戻ってから次の区間へ進む。フレーム数は仮の値。
	void AddCombo(Script& s) { s.Hold(1, Script::Attack()).Idle(25).Hold(1, Script::Attack()).Idle(25).Hold(1, Script::Attack()).Idle(90); }
	void AddEvadeCancel(Script& s) { s.Hold(1, Script::Attack()).Idle(30).Hold(1, Script::Evade(0.0f, 1.0f)).Idle(90); }
	void AddCharge(Script& s) { s.Hold(60, Script::Chord()).Idle(90); }
	void AddGuardRelease(Script& s) { s.Hold(40, Script::Guard()).Idle(90); }
	void AddLockToggle(Script& s) { s.Hold(1, Script::LockToggle()).Idle(60).Hold(1, Script::LockToggle()).Idle(60); }
	void AddEvadeAttackSameFrame(Script& s)
	{
		PlayerRawInput both = Script::Attack();
		both.evadePressed = true;
		s.Hold(1, both).Idle(90);
	}

	// --- Engage: Full台本の前半(敵に接近するまで)に、敵の攻撃へのガードを足したもの ---
	// 敵の技の発生は、Full実行時の記録(EnemyActionRecord_1.txt / 敵行動タイムライン_Full.txt)に基づく。
	// F=385まではFullと同じ入力なので、敵もそこまで記録と同じ動きになる。
	// Punch_combo(REQ F=377)は決定済みの連続技で、1段目の判定はF=425-460、2段目はF=502-525。
	// プレイヤーが何をしても、この区間の敵の動きは変わらない。以降の技の選択は位置で変わるので、
	// 実行後のログを見て続きを台本にする。
	constexpr int kHit1Start = 425; // Punch_combo 1段目の判定開始
	constexpr int kHit2End = 525;   // Punch_combo 2段目の判定終了
	// 8: ガードを早めに上げてブロックにする(敵の行動は記録のまま)。
	// 0: 判定開始に合わせてパリィを狙う(成功すると敵が崩れ、以降は記録から変わる)。
	constexpr int kEngageLead = 8;
	constexpr int kEngageTail = 6;  // 最後の判定が終わってから、ガードを保持する長さ

	// 2段分を1回のガードで保持する(パリィ判定になるのは、ガードの開始直後だけのため)。
	void AddEngage(Script& s)
	{
		AddCombo(s);
		AddEvadeCancel(s);
		const int begin = kHit1Start - kEngageLead;
		s.At(begin).Hold(kHit2End + kEngageTail - begin, Script::Guard());
		s.Idle(240);
	}

	std::unique_ptr<IPlayerInputDevice> MakeVerifyScript(VerifyScenario scenario)
	{
		auto script = std::make_unique<Script>();
		script->Idle(120); // 読み込み直後の安定待ち

		switch (scenario) {
		case VerifyScenario::Full: // 全区間を順に実行する通し
			AddCombo(*script);
			AddEvadeCancel(*script);
			AddCharge(*script);
			AddGuardRelease(*script);
			AddLockToggle(*script);
			AddEvadeAttackSameFrame(*script);
			break;
		case VerifyScenario::Combo:                AddCombo(*script); break;
		case VerifyScenario::EvadeCancel:          AddEvadeCancel(*script); break;
		case VerifyScenario::Charge:               AddCharge(*script); break;
		case VerifyScenario::GuardRelease:         AddGuardRelease(*script); break;
		case VerifyScenario::LockToggle:           AddLockToggle(*script); break;
		case VerifyScenario::EvadeAttackSameFrame: AddEvadeAttackSameFrame(*script); break;
		case VerifyScenario::Engage:               AddEngage(*script); break;
		case VerifyScenario::None: break;
		}
		return script;
	}
}  // namespace

void RegisterPlayerComponents(ComponentRegistry& registry)
{
	registry.Add<PlayerComponent>("Player");
	registry.Add<PlayerInputComponent>("PlayerInput");

	//registry.AddRaw("PlayerInput", [](BuildContext& ctx, const nlohmann::json&) {
	//	PlayerInputComponent* input = ctx.Add<PlayerInputComponent>();
	//	if (kVerifyScenario != VerifyScenario::None) {
	//		input->SetInputDevice(MakeVerifyScript(kVerifyScenario));
	//		// どのシナリオで動いているかを出力ウィンドウに出す(0=None 1=Full ... 8=Engage)。
	//		OutputDebugStringA(("PlayerInput: verify scenario = " + std::to_string(static_cast<int>(kVerifyScenario)) + "\n").c_str());
	//	}
	//	});

	registry.Add<PlayerLockOnComponent>("PlayerLockOn");
	registry.Add<PlayerFacingComponent>("PlayerFacing");
	registry.Add<PlayerInkGaugeComponent>("PlayerInkGauge");
	registry.Add<PlayerMovementAnimationComponent>("PlayerMovementAnimation");
	registry.Add<PlayerStatusController>("PlayerStatusController");
	registry.Add<PlayerFatalityComponent>("PlayerFatality");
	registry.AddWithParams<PlayerCombatMovementConfig>("PlayerCombatMovement", [](BuildContext& ctx, const PlayerCombatMovementConfig& config) {
		// 速度と、踏み込み距離など実行時に渡される距離の両方をモデルの拡大率に合わせる。
		const float scale = HorizontalScale(ctx);
		PlayerCombatMovementConfig scaled = config;
		scaled.walkSpeed *= scale;
		scaled.runSpeed *= scale;
		scaled.lengthScale = scale;
		ctx.Add<PlayerCombatMovementComponent>()->SetConfig(scaled);
		});
	registry.AddWithParams<PlayerAttackSelectorParams>("PlayerAttackSelector", BuildPlayerAttackSelector);
}