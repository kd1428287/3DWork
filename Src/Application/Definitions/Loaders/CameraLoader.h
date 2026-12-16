#pragma once

#include <string>
#include <unordered_map>

#include "nlohmann/json.hpp"
#include "../Camera/CameraProfile.h"
#include "../Camera/CameraShakePresetFile.h"

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// カメラプロファイルJSON全体(1ファイル分)のデータ
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// Profiles：名前 → 解決済みプロファイル。JSON上の"extends"(継承)は
//	ロード時にすべて展開済みで、ここにある値は全項目が確定している。
//	実行時は継承や部分指定を一切意識せず、名前で引いてApplyProfile()へ渡すだけでよい。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
struct CameraProfileFile
{
	// 何も指定されなかった/未知の名前のときに使うプロファイル名
	static constexpr const char* kDefaultName = "default";

	std::unordered_map<std::string, CameraProfile>	Profiles;

	// 名前で探す。無ければnullptr
	const CameraProfile* Find(const std::string& name) const;

	// 名前で引く。フォールバックの順序:
	//   空文字         → "default"(警告なし。「指定なし」を意味する)
	//   未知の名前     → "default"(警告あり)
	//   "default"も無い → 組み込みの既定値(CameraProfile{}。従来どおりの挙動)
	const CameraProfile& GetOrDefault(const std::string& name) const;
};

// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
// カメラ関係のJSON(プロファイル/シェイクプリセット)の読み込み専用ラッパー
// ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== ===== =====
// 汎用のJsonLoaderでファイルI/Oを行い、JSON⇔カメラ設定の
// スキーマ変換(このファイル固有の知識)だけをここに閉じ込める。
// 手書きで編集するデータなので、書き出し(Save)は用意していない
// (解決済みの値を書き出すと"extends"の構造が失われてしまうため)。
//
// 【プロファイルJSONの形】 { "profiles": { "名前": { ...プロファイル... }, ... } }
//   ・キー名はCameraProfileのメンバー名と同じ(camelCase)。角度は度。
//   ・"extends": "親の名前" で親プロファイルを継承し、書いたキーだけを上書きする。
//     "extends"が無いプロファイルは、組み込みの既定値(CameraProfile{})が土台になる。
//   ・"lockOn" / "boss" は入れ子のまま部分上書きできる(書いたキーだけ変わる)。
//   ・"_"で始まるキーはコメント扱い(無視される)。JSONにコメント構文が無いための逃げ道。
//
// 【シェイクプリセットJSONの形】 { "presets": { "名前": { traumaDecayPerSecond, noiseFrequency, posAmplitude, rotAmplitude }, ... } }
//   ・省略したキーはCameraShakeParamsの既定値になる。"_"で始まる名前はコメント扱い。
//
// 【堅牢性について】(EffectDataLoaderと同じ方針)
//   ・1件(プロファイル/プリセット)が壊れていても、その1件だけスキップして残りは読む。
//   ・型の違う値・未知のキー(綴り間違い)・範囲外の値・"extends"の循環/参照切れは、
//     警告を出して無視/補正し、読み込み自体は続ける。
//   ・想定外の例外はLoad系の外へ伝播させず、失敗時はfalseを返す(outは変更しない)。
// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// ///// /////
class CameraLoader
{
public:

	// pathからプロファイル一式を読み込む。ファイルが無い/JSONが壊れている/"profiles"が無い場合は
	// falseを返しoutは変更しない(ホットリロードで壊れたファイルを読んでも、直前の正常なデータが残る)
	static bool LoadProfiles(const std::string& path, CameraProfileFile& out);

	// pathからシェイクのプリセット一式を読み込む。失敗時の扱いはLoadProfilesと同じ
	static bool LoadShakePresets(const std::string& path, CameraShakePresetFile& out);

	// baseに対し、overridesに書かれたキーだけを上書きした結果を返す。
	// マップ側の「プロファイル名＋部分上書き」の部分上書きに使う。
	// overridesがオブジェクトでない(nullを含む)場合は、baseをそのまま返す。
	static CameraProfile ApplyOverrides(const CameraProfile& base, const nlohmann::json& overrides);
};
