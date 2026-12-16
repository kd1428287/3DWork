#include "Application/main.h"
#include "CameraLoader.h"

#include <algorithm>
#include <initializer_list>
#include <vector>

#include "Application/Definitions/Json/KdJson.h"
#include "Application/Definitions/Camera/CameraShakeId.h"
#include "JsonLoader.h"

// シェイクのプリセット1件分のJSON変換。未指定キーはstructの既定値になる(Vector3はCoreJson.hで変換済み)
COMPONENT_PARAMS_DEFINE_TYPE(CameraShakeParams, traumaDecayPerSecond, noiseFrequency, posAmplitude, rotAmplitude)

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 警告の報告先を1箇所に集約しておく(EffectDataLoaderと同じ方針)
// TODO: プロジェクト側にロガーがあれば、ここをそちらの呼び出しに差し替える
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
static void ReportWarning(const std::string& message)
{
#ifdef _DEBUG
	std::string msg = "[CameraLoader] " + message + "\n";
	OutputDebugStringA(msg.c_str());
#else
	(void)message;
#endif
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 読み取りヘルパー
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// キーが無ければ何もしない(呼び出し側の値=継承元の値がそのまま残る)。
// キーはあるのに型が違う場合は、手編集の誤りの可能性が高いので警告して無視する。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
static void ReadFloat(const nlohmann::json& j, const char* key, float& out, const std::string& context)
{
	if (!j.contains(key)) { return; }

	const nlohmann::json& v = j.at(key);
	if (!v.is_number())
	{
		ReportWarning(context + "." + key + " is not a number, ignored");
		return;
	}
	out = v.get<float>();
}

static void ReadBool(const nlohmann::json& j, const char* key, bool& out, const std::string& context)
{
	if (!j.contains(key)) { return; }

	const nlohmann::json& v = j.at(key);
	if (!v.is_boolean())
	{
		ReportWarning(context + "." + key + " is not a boolean, ignored");
		return;
	}
	out = v.get<bool>();
}

// 入れ子の設定(lockOn/boss)を取り出す。キーが無ければnullptr。オブジェクトでなければ警告してnullptr
static const nlohmann::json* GetSection(const nlohmann::json& j, const char* key, const std::string& context)
{
	if (!j.contains(key)) { return nullptr; }

	const nlohmann::json& v = j.at(key);
	if (!v.is_object())
	{
		ReportWarning(context + "." + key + " is not an object, ignored");
		return nullptr;
	}
	return &v;
}

// 綴り間違い(例: "distnace")が黙って無視されるのを防ぐ。"_"始まりのキーはコメント扱いで許可する
static void WarnUnknownKeys(const nlohmann::json& j, std::initializer_list<const char*> known, const std::string& context)
{
	for (auto it = j.begin(); it != j.end(); ++it)
	{
		const std::string& key = it.key();
		if (!key.empty() && key[0] == '_') { continue; }

		bool found = false;
		for (const char* k : known)
		{
			if (key == k) { found = true; break; }
		}
		if (!found) { ReportWarning(context + ": unknown key '" + key + "', ignored"); }
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 値の妥当性チェック
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// 実行時に不具合(距離0での0除算、FOV不正、ピッチが真上/真下で視線が反転する等)を
// 起こす値を、読み込み時点で範囲内へ補正する。補正した場合は警告する。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
static void ClampField(float& v, float lo, float hi, const std::string& context, const char* name)
{
	const float clamped = std::clamp(v, lo, hi);
	if (clamped != v)
	{
		ReportWarning(context + "." + name + " = " + std::to_string(v) + " is out of range, clamped to " + std::to_string(clamped));
		v = clamped;
	}
}

static void Sanitize(CameraProfile& p, const std::string& context)
{
	constexpr float kMaxPitchDeg = 89.0f;	// 90度に達すると、視線が真上/真下で向きが定まらない
	constexpr float kHuge = 100000.0f;

	ClampField(p.distance, 0.1f, kHuge, context, "distance");
	ClampField(p.minDistance, 0.1f, kHuge, context, "minDistance");
	ClampField(p.maxDistance, p.minDistance, kHuge, context, "maxDistance");
	ClampField(p.fov, 10.0f, 120.0f, context, "fov");
	ClampField(p.followEaseSpeed, 0.0f, kHuge, context, "followEaseSpeed");
	ClampField(p.followEaseSpeedVertical, 0.0f, kHuge, context, "followEaseSpeedVertical");
	ClampField(p.paramSmoothTime, 0.0f, kHuge, context, "paramSmoothTime");

	const std::string lockCtx = context + ".lockOn";
	CameraLockOnProfile& l = p.lockOn;
	ClampField(l.turnSmoothTime, 0.0f, kHuge, lockCtx, "turnSmoothTime");
	ClampField(l.basePitchDeg, -kMaxPitchDeg, kMaxPitchDeg, lockCtx, "basePitchDeg");
	ClampField(l.pitchFollow, 0.0f, 1.0f, lockCtx, "pitchFollow");
	ClampField(l.pitchMinDeg, -kMaxPitchDeg, kMaxPitchDeg, lockCtx, "pitchMinDeg");
	ClampField(l.pitchMaxDeg, -kMaxPitchDeg, kMaxPitchDeg, lockCtx, "pitchMaxDeg");
	if (l.pitchMinDeg > l.pitchMaxDeg)
	{
		ReportWarning(lockCtx + ": pitchMinDeg > pitchMaxDeg, swapped");
		std::swap(l.pitchMinDeg, l.pitchMaxDeg);
	}
	ClampField(l.focusHorizontal, 0.0f, 1.0f, lockCtx, "focusHorizontal");
	ClampField(l.focusVertical, 0.0f, 1.0f, lockCtx, "focusVertical");
	ClampField(l.focusSmoothTime, 0.0f, kHuge, lockCtx, "focusSmoothTime");

	const std::string bossCtx = context + ".boss";
	CameraBossPullbackProfile& b = p.boss;
	ClampField(b.refRadius, 0.0f, kHuge, bossCtx, "refRadius");
	ClampField(b.gain, 0.0f, kHuge, bossCtx, "gain");
	ClampField(b.maxPullback, 0.0f, kHuge, bossCtx, "maxPullback");
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// 1プロファイル分のJSON → CameraProfile
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// baseを土台に、JSONに書かれているキーだけを上書きする。
// "extends"の継承も、マップ側の部分上書きも、この関数1つで表現できる
// (継承 = 親を解決したものをbaseとして渡す)。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
static CameraProfile ProfileFromJson(const nlohmann::json& j, const CameraProfile& base, const std::string& context)
{
	CameraProfile p = base;

	WarnUnknownKeys(j, {
		"extends", "distance", "minDistance", "maxDistance", "fov", "followRotation",
		"followEaseSpeed", "followEaseSpeedVertical", "paramSmoothTime", "lockOn", "boss" }, context);

	ReadFloat(j, "distance", p.distance, context);
	ReadFloat(j, "minDistance", p.minDistance, context);
	ReadFloat(j, "maxDistance", p.maxDistance, context);
	ReadFloat(j, "fov", p.fov, context);
	ReadBool(j, "followRotation", p.followRotation, context);
	ReadFloat(j, "followEaseSpeed", p.followEaseSpeed, context);
	ReadFloat(j, "followEaseSpeedVertical", p.followEaseSpeedVertical, context);
	ReadFloat(j, "paramSmoothTime", p.paramSmoothTime, context);

	if (const nlohmann::json* lock = GetSection(j, "lockOn", context))
	{
		const std::string lockCtx = context + ".lockOn";
		WarnUnknownKeys(*lock, {
			"turnSmoothTime", "basePitchDeg", "pitchFollow", "pitchMinDeg", "pitchMaxDeg", "yawBiasDeg",
			"anchorOffsetY", "shoulder", "focusHorizontal", "focusVertical", "focusSmoothTime", "targetOffsetY" }, lockCtx);

		CameraLockOnProfile& l = p.lockOn;
		ReadFloat(*lock, "turnSmoothTime", l.turnSmoothTime, lockCtx);
		ReadFloat(*lock, "basePitchDeg", l.basePitchDeg, lockCtx);
		ReadFloat(*lock, "pitchFollow", l.pitchFollow, lockCtx);
		ReadFloat(*lock, "pitchMinDeg", l.pitchMinDeg, lockCtx);
		ReadFloat(*lock, "pitchMaxDeg", l.pitchMaxDeg, lockCtx);
		ReadFloat(*lock, "yawBiasDeg", l.yawBiasDeg, lockCtx);
		ReadFloat(*lock, "anchorOffsetY", l.anchorOffsetY, lockCtx);
		ReadFloat(*lock, "shoulder", l.shoulder, lockCtx);
		ReadFloat(*lock, "focusHorizontal", l.focusHorizontal, lockCtx);
		ReadFloat(*lock, "focusVertical", l.focusVertical, lockCtx);
		ReadFloat(*lock, "focusSmoothTime", l.focusSmoothTime, lockCtx);
		ReadFloat(*lock, "targetOffsetY", l.targetOffsetY, lockCtx);
	}

	if (const nlohmann::json* boss = GetSection(j, "boss", context))
	{
		const std::string bossCtx = context + ".boss";
		WarnUnknownKeys(*boss, { "refRadius", "gain", "maxPullback" }, bossCtx);

		ReadFloat(*boss, "refRadius", p.boss.refRadius, bossCtx);
		ReadFloat(*boss, "gain", p.boss.gain, bossCtx);
		ReadFloat(*boss, "maxPullback", p.boss.maxPullback, bossCtx);
	}

	Sanitize(p, context);
	return p;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// "extends"の解決
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// 親を先に解決し、その結果を土台として子のキーを重ねる(再帰)。
//   ・循環(A→B→A)  : 警告し、循環を起こした側は継承なし(組み込みの既定値)として扱う
//   ・親が存在しない : 警告し、継承なし(組み込みの既定値)として扱う
//   ・"extends"が文字列でない: 警告して無視
// いずれの場合も、そのプロファイル自身は読み込みを続ける。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
using RawProfiles = std::unordered_map<std::string, const nlohmann::json*>;

static bool ResolveProfile(
	const std::string& name,
	const RawProfiles& raw,
	std::unordered_map<std::string, CameraProfile>& resolved,
	std::vector<std::string>& stack)
{
	if (resolved.find(name) != resolved.end()) { return true; }

	if (std::find(stack.begin(), stack.end(), name) != stack.end())
	{
		ReportWarning("circular 'extends' detected at profile '" + name + "'");
		return false;
	}

	const nlohmann::json& entry = *raw.at(name);
	const std::string context = "profile '" + name + "'";

	stack.push_back(name);

	CameraProfile base;	// 組み込みの既定値
	if (entry.contains("extends"))
	{
		const nlohmann::json& ext = entry.at("extends");
		if (!ext.is_string())
		{
			ReportWarning(context + ".extends is not a string, ignored");
		}
		else
		{
			const std::string parent = ext.get<std::string>();
			if (raw.find(parent) == raw.end())
			{
				ReportWarning(context + ": parent profile '" + parent + "' not found, using built-in defaults");
			}
			else if (ResolveProfile(parent, raw, resolved, stack))
			{
				base = resolved.at(parent);
			}
			else
			{
				ReportWarning(context + ": could not resolve parent '" + parent + "', using built-in defaults");
			}
		}
	}

	stack.pop_back();

	resolved[name] = ProfileFromJson(entry, base, context);
	return true;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// CameraProfileFile
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
const CameraProfile* CameraProfileFile::Find(const std::string& name) const
{
	auto it = Profiles.find(name);
	return (it != Profiles.end()) ? &it->second : nullptr;
}

const CameraProfile& CameraProfileFile::GetOrDefault(const std::string& name) const
{
	if (const CameraProfile* found = Find(name)) { return *found; }

	// 空文字は「指定なし」なので、警告せずdefaultを使う
	if (!name.empty())
	{
		ReportWarning("unknown camera profile '" + name + "', falling back to '" + kDefaultName + "'");
	}

	if (const CameraProfile* fallback = Find(kDefaultName)) { return *fallback; }

	static const CameraProfile builtIn;
	return builtIn;
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// CameraLoader(プロファイル)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
bool CameraLoader::LoadProfiles(const std::string& path, CameraProfileFile& out)
{
	try
	{
		nlohmann::json j;
		if (!JsonLoader::Load(path, j)) { return false; }

		if (!j.is_object() || !j.contains("profiles") || !j.at("profiles").is_object())
		{
			ReportWarning("'profiles' object not found, aborted: " + path);
			return false;
		}

		// 名前の一覧を先に集める(JSONのオブジェクトはキー順で並ぶので、解決の順序は常に同じになる)
		const nlohmann::json& profilesJson = j.at("profiles");
		RawProfiles raw;
		std::vector<std::string> order;
		for (auto it = profilesJson.begin(); it != profilesJson.end(); ++it)
		{
			const std::string& name = it.key();
			if (!name.empty() && name[0] == '_') { continue; }	// コメント

			if (!it.value().is_object())
			{
				ReportWarning("profile '" + name + "' is not an object, skipped");
				continue;
			}
			raw[name] = &it.value();
			order.push_back(name);
		}

		CameraProfileFile data;
		std::vector<std::string> stack;
		for (const std::string& name : order)
		{
			try
			{
				ResolveProfile(name, raw, data.Profiles, stack);
			}
			catch (const std::exception& e)
			{
				// 1件だけ壊れていても他のプロファイルは読み込みたいので、ここで打ち切らずcontinueする
				stack.clear();
				ReportWarning("failed to parse profile '" + name + "', skipped: " + e.what());
			}
		}

		if (data.Profiles.find(CameraProfileFile::kDefaultName) == data.Profiles.end())
		{
			ReportWarning(std::string("'") + CameraProfileFile::kDefaultName + "' profile is not defined, built-in defaults will be used as fallback");
		}

		out = std::move(data);
		return true;
	}
	catch (const std::exception& e)
	{
		// JsonLoader::Load自体が投げた場合や、想定していない構造による例外の最終防衛ライン。
		// ここに来た場合はファイル全体を信用せず、outには一切触れずfalseを返す
		ReportWarning(std::string("LoadProfiles() failed with an unexpected exception, aborted: ") + path + " : " + e.what());
		return false;
	}
}

CameraProfile CameraLoader::ApplyOverrides(const CameraProfile& base, const nlohmann::json& overrides)
{
	if (!overrides.is_object())
	{
		if (!overrides.is_null()) { ReportWarning("overrides is not an object, ignored"); }
		return base;
	}

	try
	{
		return ProfileFromJson(overrides, base, "overrides");
	}
	catch (const std::exception& e)
	{
		ReportWarning(std::string("failed to apply overrides, ignored: ") + e.what());
		return base;
	}
}

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// CameraLoader(シェイクプリセット)
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
const CameraShakeParams& CameraShakePresetFile::GetOrDefault(uint32_t id) const
{
	auto it = Presets.find(id);
	if (it == Presets.end()) { it = Presets.find(kDefaultShakePresetId); }
	if (it != Presets.end()) { return it->second; }

	static const CameraShakeParams builtIn;
	return builtIn;
}

bool CameraLoader::LoadShakePresets(const std::string& path, CameraShakePresetFile& out)
{
	nlohmann::json j;
	if (!JsonLoader::Load(path, j)) { return false; }

	if (!j.is_object() || !j.contains("presets") || !j.at("presets").is_object())
	{
		ReportWarning("'presets' object not found, aborted: " + path);
		return false;
	}

	CameraShakePresetFile data;
	const nlohmann::json& presetsJson = j.at("presets");
	for (auto it = presetsJson.begin(); it != presetsJson.end(); ++it)
	{
		const std::string& name = it.key();
		if (!name.empty() && name[0] == '_') { continue; }	// コメント

		try
		{
			data.Presets[CameraShakeId(name.c_str())] = it.value().get<CameraShakeParams>();
		}
		catch (const std::exception& e)
		{
			ReportWarning("failed to parse shake preset '" + name + "', skipped: " + e.what());
		}
	}

	if (data.Presets.find(kDefaultShakePresetId) == data.Presets.end())
	{
		ReportWarning("'default' shake preset is not defined, built-in defaults will be used as fallback");
	}

	out = std::move(data);
	return true;
}
