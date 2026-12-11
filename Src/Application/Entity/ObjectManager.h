#pragma once
#include "GameObject.h"
#include <array>

class ColliderRegistry;
class SlashTrailDispatcher;
class ShapeEffectDispatcher;
class EffectDispatcher;

// ============================================================
// ObjectManager: GameObjectの集合を管理する。
//
// BaseScene/SceneManagerと同様、各フェーズ(Update/LateUpdate/Flush)は
// 独立したメソッドとして公開し、「いつ・どの順で呼ぶか」の決定権は
// 持たない。呼び出し側(Scene相当)が他のSystemと合わせて順序を
// 組み立てる。
// ============================================================
class ObjectManager {
public:
	// eventBusはSceneが所有するものへの非所有参照。nullptrは不可。
	explicit ObjectManager(EventBus* eventBus) {
		assert(eventBus && "ObjectManager: eventBusが必要です");
		context_.eventBus = eventBus;
		// 自分自身への参照をSceneContextに登録しておく。
		// GameObject側のコンポーネントが「自分自身を破棄予約したい」
		// 場合(死亡演出後の消滅処理等)、GetOwner()->GetContext()->
		// objectManager->Destroy(GetOwner())という形でアクセスできる。
		context_.objectManager = this;
	}

	// 新しいGameObjectを生成してObjectManagerに登録する。
	// 生成と同時にSceneContext(イベントバス・アクティブカメラ等)を紐付ける。
	// (世代番号はGameObject自身のコンストラクタが発行するため、ここでは
	//  何も気にする必要がない)
	GameObject* Instantiate(const std::string& name = "GameObject") {
		auto obj = std::make_unique<GameObject>(name, &context_);
		GameObject* rawPtr = obj.get();
		objects_.push_back(std::move(obj));
		return rawPtr;
	}

	// 更新中(オブジェクトの走査中)にも呼べるInstantiate。実体は即座に作って返すが、
	// objects_への登録はFlush()まで遅らせる(Handleは返した時点から有効)。
	GameObject* InstantiateDeferred(const std::string& name = "GameObject") {
		auto obj = std::make_unique<GameObject>(name, &context_);
		GameObject* rawPtr = obj.get();
		pendingAdd_.push_back(std::move(obj));
		return rawPtr;
	}

	void RequestAwake(ComponentBase* component) {
		pendingAwakeComponents_.push_back(Handle<ComponentBase>(component));
	}

	// 破棄予約。実際の削除は明示的にFlush()を呼んだタイミングで行う。
	// 解放済みのポインタは渡さないこと(Handle版ならResolveで弾かれる)。
	void Destroy(GameObject* target) {
		if (!target) return;
		target->MarkDestroyRequested();
		hasPendingDestroy_ = true;
	}
	void Destroy(Handle<GameObject> target) { Destroy(target.Resolve()); }

	// --- 各フェーズ(それぞれ独立して呼び出し可能) --------------------

	// 追加待ちのコンポーネントにAwake/Startを1回ずつ呼ぶ。処理中に追加された分も同フレーム内で同様に処理する。
	// 待っている間に破棄されたコンポーネントは、Resolveがnullを返すので飛ばされる。
	void UpdateAwake()
	{
		while (!pendingAwakeComponents_.empty())
		{
			std::vector<Handle<ComponentBase>> processingList;
			processingList.swap(pendingAwakeComponents_);

			// 全Awake→全Startの順。Startでは他コンポーネントのAwake済みを前提にできる
			for (const auto& handle : processingList)
			{
				if (ComponentBase* component = handle.Resolve()) { component->Awake(); }
			}
			for (const auto& handle : processingList)
			{
				if (ComponentBase* component = handle.Resolve()) { component->Start(); }
			}
		}
	}

	void PreUpdate(float deltaTime) {
		// フレーム先頭で生の(スケールされていない)経過時間を記録しておく。
		// 各GameObjectのtimeScale_に関わらず、効果の持続時間カウントなどは
		// 常にこの値を参照する。
		context_.unscaledDeltaTime = deltaTime;

		UpdateAwake();

		for (auto& obj : objects_) {
			if ((obj->GetFlags() & currentUpdateMask_) == 0)continue;
			obj->PreUpdate(ScaledDt(*obj, deltaTime));
		}
	}

	void Update(float deltaTime) {
		for (auto& obj : objects_) {
			if ((obj->GetFlags() & currentUpdateMask_) == 0)continue;
			obj->Update(ScaledDt(*obj, deltaTime));
		}
	}

	void PostUpdate(float deltaTime) {
		for (auto& obj : objects_) {
			if ((obj->GetFlags() & currentUpdateMask_) == 0)continue;
			obj->PostUpdate(ScaledDt(*obj, deltaTime));
		}
	}

	// --- 描画パス(それぞれ独立して呼び出し可能) ------------------------
	// 呼ぶ順序はBaseScene::Draw()側が決める。ObjectManagerはただ転送するだけ。

	void PreDraw() { for (auto& obj : objects_) obj->PreDraw(); }
	void GenerateDepthMapFromLight() { for (auto& obj : objects_) obj->GenerateDepthMapFromLight(); }
	void DrawUnLit() { for (auto& obj : objects_) obj->DrawUnLit(); }
	void DrawLit() { for (auto& obj : objects_) obj->DrawLit(); }
	void DrawEffect() { for (auto& obj : objects_) obj->DrawEffect(); }
	void DrawBright() { for (auto& obj : objects_) obj->DrawBright(); }
	void DrawSprite() { for (auto& obj : objects_) obj->DrawSprite(); }
	void DrawDebug() { for (auto& obj : objects_) obj->DrawDebug(); }
	void DrawCharaShadow() { for (auto& obj : objects_) obj->DrawCharaShadow(); }

	// 破棄予約されたGameObjectをまとめて削除し、続けて生き残った
	// 各GameObjectのコンポーネント付け外し予約も反映する。
	// Scene側が「このフレームの処理は全部終わった」と判断した
	// タイミング(例: PostUpdateの最後)で明示的に呼ぶ。
	void Flush() {
		// 遅延追加分を登録する(破棄予約済みのものは、直後の破棄処理でまとめて消える)
		for (auto& obj : pendingAdd_) { objects_.push_back(std::move(obj)); }
		pendingAdd_.clear();

		if (hasPendingDestroy_) {
			// 削除中のデストラクタがDestroy()を呼んでも次回のFlushで拾えるよう、先に下ろす
			hasPendingDestroy_ = false;
			objects_.erase(
				std::remove_if(objects_.begin(), objects_.end(),
					[](const std::unique_ptr<GameObject>& obj) { return obj->IsDestroyRequested(); }),
				objects_.end());
		}

		// GameObject単位の破棄とは独立して、各GameObject内で予約された
		// コンポーネントの付け外し(RequestAddComponent/RequestRemoveComponent)
		// もここでまとめて反映する。
		for (auto& obj : objects_) {
			obj->FlushComponentChanges();
		}
	}

	std::size_t GetObjectCount() const { return objects_.size(); }

	// Systemがオブジェクト全体を走査したい場合に使う
	template <typename Func>
	void ForEachObject(Func&& func) {
		for (auto& obj : objects_) {
			func(obj.get());
		}
	}

	// 指定した型のコンポーネントを持つオブジェクトを一括取得する。
	template <typename T>
	std::vector<T*> FindComponents() {
		std::vector<T*> result;
		for (auto& obj : objects_) {
			if (T* comp = obj->GetComponent<T>()) {
				result.push_back(comp);
			}
		}
		return result;
	}

	EventBus* GetSceneEventBus() { return context_.eventBus; }
	CameraComponent* GetActiveCamera() { return context_.activeCamera; }

	// maskの各ビットをレイヤーとして、倍率を保持する(オブジェクトへは書き込まない)。
	void SetLayerTimeScale(uint8_t targetMask, float timeScale)
	{
		for (int i = 0; i < 8; ++i) {
			if (targetMask & (1 << i)) layerTimeScales_[i] = std::max(0.0f, timeScale);
		}
	}

	void SetColliderRegistry(ColliderRegistry* colliderRegistry)
	{
		context_.colliderRegistry = colliderRegistry;
	}

	// SceneContextの状態メンバは、書き込みをここに集約する。
	void SetPlayer(Handle<GameObject> player) { context_.player = player; }
	void SetBoss(Handle<GameObject> boss) { context_.boss = boss; }
	void SetLockedTarget(Handle<GameObject> target) { context_.lockedTarget = target; }

	void SetActiveCamera(CameraComponent* camera)
	{
		context_.activeCamera = camera;
	}
	void SetDispatcher(SlashTrailDispatcher* dispatcher) { context_.slashTrailDispatcher = dispatcher; }
	void SetShapeEffectDispatcher(ShapeEffectDispatcher* dispatcher) { context_.shapeEffectDispatcher = dispatcher; }
	void SetEffectDispatcher(EffectDispatcher* dispatcher) { context_.effectDispatcher = dispatcher; }

	void SetMasks(uint8_t masks) { currentUpdateMask_ = masks; }
	void AddMask(uint8_t mask) { currentUpdateMask_ |= mask; }
	void RemoveMask(uint8_t Mask) { currentUpdateMask_ &= ~Mask; }

	void SetTimeScale(float timeScale) { timeScale_ = timeScale; }

private:
	// 所属レイヤーのうち最も遅い倍率を返す。
	float LayerScale(const GameObject& obj) const
	{
		float s = 1.0f;
		const uint8_t f = obj.GetFlags();
		for (int i = 0; i < 8; ++i) {
			if (f & (1 << i)) s = std::min(s, layerTimeScales_[i]);
		}
		return s;
	}

	// 最終速度 = global × layer × object。objectの倍率はGameObject側で掛かる。
	float ScaledDt(const GameObject& obj, float deltaTime) const
	{
		return deltaTime * timeScale_ * LayerScale(obj);
	}

	std::vector<std::unique_ptr<GameObject>> objects_;
	std::vector<std::unique_ptr<GameObject>> pendingAdd_;	// InstantiateDeferred()で作った、登録待ちのオブジェクト
	bool hasPendingDestroy_ = false;
	std::vector<Handle<ComponentBase>> pendingAwakeComponents_;
	SceneContext context_;
	float timeScale_ = 1.0f;
	std::array<float, 8> layerTimeScales_ = { 1,1,1,1,1,1,1,1 };
	uint8_t currentUpdateMask_ =
		ObjectFlags::Gameplay | ObjectFlags::UI | ObjectFlags::AlwaysActive;
};