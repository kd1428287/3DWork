#include "TutorialDataTable.h"

namespace TutorialDataTable
{
	TutorialConfig Create()
	{
		TutorialConfig config;
		const std::string enemy = "TutorialAttackerEnemy";
		const std::string reachTrigger = "TutorialReachTrigger";

		config.prefabPaths = {
			{ enemy, "Asset/Data/Game/Character/Mutant.json" },
			// TODO: 到達トリガーのPrefabを作成したらここへ登録する
		};

		// 移動は無効(トリガーPrefab未作成)。画面を作ったら名前を入れる
		config.move.triggerPrefabId = reachTrigger;
		config.move.targetPosition = Math::Vector3(0.0f, 0.0f, 10.0f);

		config.enemy = { enemy, Math::Vector3(0.0f, 0.0f, 8.0f) };

		config.attack.guideScreens = { "TutorialAttackGuide" };
		config.attack.goalScreen = "TutorialAttackGoal";

		config.parry.guideScreens = { "TutorialParryGuide" };
		config.parry.goalScreen = "TutorialParryGoal";
		config.parry.promptScreen = "TutorialParryPrompt"; // TODO: UIエディタで作成する
		config.parry.attackDelay = 0.5f;
		config.parry.requiredCount = 1;
		config.parry.pauseOnPrompt = true;
		config.parry.promptLeadTime = 0.00f; // 判定発生のほぼ直前(0だと発生と同フレームで止まる)

		config.finalBattle.guideScreens = { "TutorialFinalGuide" };
		config.finalBattle.goalScreen = "TutorialFinalGoal";
		config.finalBattle.attackDelay = 1.5f;
		return config;
	}
}
