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

		// TODO: 敵は専用Prefabを作るまでWarrockで代用する
		config.prefabPaths = {
			{ passive,  "Asset/Data/Game/Character/Warrock.json" },
			{ attacker, "Asset/Data/Game/Character/Warrock.json" },
			// TODO: 到達トリガーのPrefabを作成したらここへ登録する
		};

		// 移動は無効(トリガーPrefab未作成)。画面を作ったら名前を入れる
		config.move.triggerPrefabId = reachTrigger;
		config.move.targetPosition = Math::Vector3(0.0f, 0.0f, 10.0f);

		config.attack.guideScreen = "TutorialAttackGuide";
		config.attack.goalScreen = "TutorialAttackGoal";
		config.attack.enemies = { { passive, Math::Vector3(0.0f, 0.0f, 15.0f) } };

		config.parry.guideScreen = "TutorialParryGuide";
		config.parry.goalScreen = "TutorialParryGoal";
		config.parry.promptScreen = "TutorialParryPrompt"; // TODO: UIエディタで作成する
		config.parry.enemy = { attacker, Math::Vector3(0.0f, 0.0f, 15.0f) };
		config.parry.requiredCount = 3;
		config.parry.pauseOnPrompt = true;

		config.finalBattle.guideScreen = "TutorialFinalGuide";
		config.finalBattle.goalScreen = "TutorialFinalGoal";
		config.finalBattle.enemies = {
			{ attacker, Math::Vector3(-4.0f, 0.0f, 15.0f) },
			{ attacker, Math::Vector3(0.0f, 0.0f, 18.0f) },
			{ attacker, Math::Vector3(4.0f, 0.0f, 15.0f) },
		};

		return config;
	}
}
