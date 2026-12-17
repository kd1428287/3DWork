
// Enemy専用のコンポーネント登録。

#include "Application/Factories/ComponentRegistry.h"
#include "Application/Factories/Registrations/RegisterFunctions.h"
#include "Application/Factories/Registrations/RegistrationHelpers.h"
#include "Application/Definitions/Json/KdJson.h"
#include "Application/Definitions/Loaders/DefinitionJson.h"
#include "Application/Definitions/Loaders/EnemyAttackTableLoader.h"
#include "Application/Definitions/Character/Enemy/EnemyDefinitionJson.h"

#include "Application/Components/GamePlay/Character/Enemy/EnemyStatusController.h"
#include "Application/Components/GamePlay/Character/Enemy/Warrock/WarrockBehavior.h"
#include "Application/Components/GamePlay/Character/Enemy/Mutant/MutantBehavior.h"
#include "Application/Components/GamePlay/Character/Enemy/LockOnTargetComponent.h"

using namespace Registration;

namespace
{
	// 対応する具象クラスが増えたら、ここに足すこと。
	std::unique_ptr<IEnemyBehavior> CreateEnemyBehavior(const std::string& behavior)
	{
		if (behavior == "Warrock") return std::make_unique<WarrockBehavior>();
		if (behavior == "Mutant") return std::make_unique<MutantBehavior>();
		throw std::runtime_error("EnemyStatusController: unknown behavior \"" + behavior + "\"");
	}

	// コントローラはGameObject*だけで生成し、設定はSetConfig()/SetBehavior()で渡す。
	// 攻撃テーブルの読み込みとbehaviorの生成は、ローダと具象クラスを知るこちら側で行う。
	void BuildEnemyStatusController(BuildContext& ctx, const EnemyStatusControllerConfig& p)
	{
		EnemyStatusControllerConfig config = p;

		if (!config.attackTablePath.empty()) {
			EnemyAttackTable table;
			if (EnemyAttackTableLoader::LoadFromFile(config.attackTablePath, table)) {
				config.data.attacks = std::move(table.attacks);
				config.data.gapCloserAttacks = std::move(table.gapCloserAttacks);
			}
			else {
				OutputDebugStringA(("EnemyStatusController: attack table load failed: " + config.attackTablePath + "\n").c_str());
			}
		}

		// 検証用(一時対応): シードはコンストラクタで使われるため、生成より前に設定する。
		// SetDebugSeedは生成連番も0に戻すので、敵が複数いる場面ではシーンの先頭で1回だけ呼ぶ。
		EnemyStatusController::SetDebugSeed(12345);

		EnemyStatusController* controller = ctx.Add<EnemyStatusController>();
		controller->SetConfig(config);
		controller->SetBehavior(CreateEnemyBehavior(config.behavior));
	}
}  // namespace

void RegisterEnemyComponents(ComponentRegistry& registry)
{
	registry.AddWithParams<EnemyStatusControllerConfig>("EnemyStatusController", BuildEnemyStatusController);
	// 旧名。既存のPrefab JSONの"type"を書き換えたら削除する。
	registry.AddWithParams<EnemyStatusControllerConfig>("EnemyAIController", BuildEnemyStatusController);
	registry.Add<LockOnTargetComponent>("LockOnTarget");
}
