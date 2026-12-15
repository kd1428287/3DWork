#pragma once

#include "Application/Definitions/Prefab/Prefab.h"
#include <unordered_map>

// PrefabDefinitionのJSON入出力。実行時(PrefabFactory)とエディタが同じ関数を使う

// 保存形式のJSON。空のchildren配列と空のparamsは省いて差分を小さく保つ
nlohmann::json PrefabToJson(const PrefabDefinition& def);

// 失敗時はfalseを返し、outは変更しない
bool LoadPrefabFile(const std::string& path, PrefabDefinition& out);
// { id: Prefab } 形式の1ファイルをoutへ読む。壊れた定義はログに出して飛ばす
bool LoadPrefabLibrary(const std::string& path, std::unordered_map<std::string, PrefabDefinition>& out);
bool SavePrefabFile(const std::string& path, const PrefabDefinition& def);
