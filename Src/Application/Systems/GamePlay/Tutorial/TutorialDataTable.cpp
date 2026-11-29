#include "TutorialDataTable.h"

namespace TutorialDataTable
{
	TutorialConfig Create()
	{
		TutorialConfig config;
		// TODO: 座標、回数は仮の値なので調整する
		const std::string passive = "TutorialPassiveEnemy";   // 攻撃しない敵
		const std::string attacker = "TutorialAttackerEnemy"; // 攻撃する敵
		const std::string reachTrigger = "TutorialReachTrigger";

		// TODO: passiveは専用Prefabを作るまでGruntで代用する
		config.prefabPaths = {
			{ passive,  "Asset/Data/Game/Character/Mutant_.json" },
			{ attacker, "Asset/Data/Game/Character/Mutant.json" },
			// TODO: 到達トリガーのPrefabを作成したらここへ登録する
		};

		// 移動は無効(トリガーPrefab未作成)。画面を作ったら名前を入れる
		config.move.triggerPrefabId = reachTrigger;
		config.move.targetPosition = Math::Vector3(0.0f, 0.0f, 10.0f);

		config.attack.guideScreen = "TutorialAttackGuide";
		config.attack.goalScreen = "TutorialAttackGoal";
		config.attack.enemies = { { passive, Math::Vector3(0.0f, 2.5f, 10.0f) } };

		config.parry.guideScreen = "TutorialParryGuide";
		config.parry.goalScreen = "TutorialParryGoal";
		config.parry.promptScreen = "TutorialParryPrompt"; // TODO: UIエディタで作成する
		config.parry.enemy = { attacker, Math::Vector3(0.0f, 2.5f, 10.0f) };
		config.parry.requiredCount = 1;
		config.parry.pauseOnPrompt = true;
		config.parry.promptLeadTime = 0.00f; // 判定発生のほぼ直前(0だと発生と同フレームで止まる)

		config.finalBattle.guideScreen = "TutorialFinalGuide";
		config.finalBattle.goalScreen = "TutorialFinalGoal";
		config.finalBattle.enemies = {
			{ attacker, Math::Vector3(-4.0f, 0.0f, 10.0f) },
			{ attacker, Math::Vector3(0.0f, 0.0f, 7.0f) },
			{ attacker, Math::Vector3(4.0f, 0.0f, 10.0f) },
		};

		return config;
	}
}