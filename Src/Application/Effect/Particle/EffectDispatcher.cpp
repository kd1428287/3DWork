#include "EffectDispatcher.h"
#include "Application/Components/Tags/IRenderable.h"
#include "Framework/Shader/KdShaderManager.h"

std::vector<EffectDispatcher*> EffectDispatcher::s_instances;
std::mutex EffectDispatcher::s_instancesMutex;

namespace
{
	size_t QueueIndex(ParticleDrawPass pass) { return (pass == ParticleDrawPass::Bright) ? 1 : 0; }
}

// 初期化：JSONからのエフェクトデータ読み込み
bool EffectDispatcher::Init(const std::string& effectDataPath)
{
	effectDataPath_ = effectDataPath;

	LoadData(effectDataPath_);

	std::lock_guard<std::mutex> lock(s_instancesMutex);
	s_instances.push_back(this);

	return true;
}

bool EffectDispatcher::LoadData(const std::string& effectDataPath)
{
	EffectDataFile data;
	if (!EffectDataLoader::Load(effectDataPath, data)) { return false; }

	// 墨の質感はファイルに記載があれば全体設定として反映する(ホットリロード時も同様)
	if (data.LiquidInk) { EffectDataLoader::ApplyLiquidInk(*data.LiquidInk); }

	return LoadEffectData(data) && LoadGroupsData(data);
}

// effectDataPathをEffectDataLoaderで読み込み、simpleEffects_を構築する
bool EffectDispatcher::LoadEffectData(const EffectDataFile& data)
{
	simpleEffects_.clear();
	instancePool_.clear();	// パラメータが変わりうるので使い回しは破棄

	for (auto& def : data.Effects)
	{
		if (def.Name.empty()) { continue; }

		EffectInstance instance;
		if (!instance.Init(def.Params, &textureProvider_)) { continue; }

		simpleEffects_[def.Name] = std::move(instance);
	}

	return true;
}

bool EffectDispatcher::LoadGroupsData(const EffectDataFile& data)
{
	groups_.clear();

	for (const auto& [key, members] : data.Groups)
	{
		std::vector<std::string> validMembers;
		validMembers.reserve(members.size());

		for (const auto& member : members)
		{
			if (simpleEffects_.find(member) != simpleEffects_.end()) { validMembers.push_back(member); }
			// TODO:エラーログ
		}

		groups_.emplace(key, std::move(validMembers));
	}

	return true;
}

void EffectDispatcher::Release()
{
	{
		std::lock_guard<std::mutex> lock(s_instancesMutex);
		s_instances.erase(std::remove(s_instances.begin(), s_instances.end(), this), s_instances.end());
	}

	for (auto& q : drawQueues_) { q.clear(); }
	liquidQueue_.clear();

	simpleEffects_.clear();
	groups_.clear();
	instancePool_.clear();
}

void EffectDispatcher::NotifyDataSaved(const std::string& path)
{
	std::lock_guard<std::mutex> lock(s_instancesMutex);

	for (EffectDispatcher* dispatcher : s_instances)
	{
		if (dispatcher->effectDataPath_ == path)
		{
			dispatcher->reloadRequested_.store(true, std::memory_order_release);
		}
	}
}

void EffectDispatcher::Update(float deltaTime)
{
	if (reloadRequested_.exchange(false, std::memory_order_acq_rel)) { LoadData(effectDataPath_); }

	for (auto& pair : simpleEffects_) { pair.second.Update(deltaTime); }
}

bool EffectDispatcher::HasEffect(const std::string& name) const
{
	return simpleEffects_.find(name) != simpleEffects_.end() || groups_.find(name) != groups_.end();
}

void EffectDispatcher::EmitOneShot(const std::string& name, const Math::Vector3& position, const Math::Vector3& direction)
{
	auto it = simpleEffects_.find(name);
	if (it != simpleEffects_.end())
	{
		it->second.Emit(position, direction);
		return;
	}

	auto git = groups_.find(name);
	if (git == groups_.end()) { return; }

	for (const auto& memberName : git->second)
	{
		auto mit = simpleEffects_.find(memberName);
		if (mit != simpleEffects_.end()) { mit->second.Emit(position, direction); }
	}
}

// 使い回しプールにあればそれを使い、無ければ新規に作る(GPUバッファの確保を避ける)
bool EffectDispatcher::Acquire(const std::string& name, std::vector<EffectInstance>& instances, std::vector<std::string>& names)
{
	auto addFrom = [&](const std::string& effectName)
		{
			auto it = simpleEffects_.find(effectName);
			if (it == simpleEffects_.end()) { return; }

			auto& pool = instancePool_[effectName];
			if (!pool.empty())
			{
				instances.push_back(std::move(pool.back()));
				pool.pop_back();
			}
			else
			{
				instances.emplace_back();
				if (!instances.back().Init(it->second.GetParams(), &textureProvider_))
				{
					instances.pop_back();
					return;
				}
			}
			names.push_back(effectName);
		};

	if (simpleEffects_.find(name) != simpleEffects_.end())
	{
		addFrom(name);
	}
	else
	{
		auto git = groups_.find(name);
		if (git != groups_.end())
		{
			for (const auto& memberName : git->second) { addFrom(memberName); }
		}
	}

	return !instances.empty();
}

// 後始末して使い回しプールへ返す(上限を超える分は破棄)
void EffectDispatcher::Return(std::vector<EffectInstance>& instances, std::vector<std::string>& names)
{
	for (size_t i = 0; i < instances.size() && i < names.size(); ++i)
	{
		auto& pool = instancePool_[names[i]];
		if (pool.size() >= kMaxPooledPerEffect) { continue; }

		instances[i].Recycle();
		pool.push_back(std::move(instances[i]));
	}
	instances.clear();
	names.clear();
}

void EffectDispatcher::Submit(ParticleDrawPass pass, const EffectInstance& instance)
{
	drawQueues_[QueueIndex(pass)].push_back(&instance);
}

void EffectDispatcher::SubmitLiquid(const EffectInstance& instance)
{
	liquidQueue_.push_back(&instance);
}

// 描画：共有インスタンスと、Submit済みのうちpassと一致するものを描く
void EffectDispatcher::Draw(ParticleDrawPass pass)
{
	// Defaultパスはエフェクト層へ描く(カラーグレードの対象外)。Brightパスは従来どおり光源用RTへ
	KdPostProcessShader& postProcess = KdShaderManager::Instance().m_postProcessShader;
	const bool useEffectLayer = (pass == ParticleDrawPass::Default);
	if (useEffectLayer) { postProcess.BeginEffectLayer(); }

	for (auto& pair : simpleEffects_) { pair.second.Draw(pass); }

	std::vector<const EffectInstance*>& queue = drawQueues_[QueueIndex(pass)];
	for (const EffectInstance* instance : queue) { instance->Draw(pass); }
	queue.clear();

	if (useEffectLayer) { postProcess.EndEffectLayer(); }
}

// 液体描画：液体を1つの密度RTへまとめて描き、ブラー+しきい値合成を1回だけ行う
void EffectDispatcher::DrawLiquid()
{
	bool hasLiquid = !liquidQueue_.empty();
	for (auto& pair : simpleEffects_) { hasLiquid |= (pair.second.IsLiquid() && pair.second.IsActive()); }
	if (!hasLiquid) { return; }

	KdPostProcessShader& postProcess = KdShaderManager::Instance().m_postProcessShader;

	// 液体もエフェクト層へ合成する(カラーグレードの対象外)
	postProcess.BeginEffectLayer();
	postProcess.BeginLiquid();

	for (auto& pair : simpleEffects_) { pair.second.DrawLiquid(); }
	for (const EffectInstance* instance : liquidQueue_) { instance->DrawLiquid(); }
	liquidQueue_.clear();

	postProcess.EndLiquid(LiquidStyle::Ink);
	postProcess.EndEffectLayer();
}
