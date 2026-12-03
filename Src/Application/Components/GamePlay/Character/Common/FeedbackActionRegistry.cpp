#include "FeedbackActionRegistry.h"
#include <iostream>

FeedbackActionRegistry& FeedbackActionRegistry::Instance()
{
	static FeedbackActionRegistry instance;
	return instance;
}

FeedbackActionRegistry::FeedbackActionRegistry()
{
	RegisterBuiltinFeedbackActions(*this);
}

void FeedbackActionRegistry::Register(const std::string& type, nlohmann::ordered_json defaults, Factory factory)
{
	for (Entry& e : entries_) {
		if (e.type == type) {
			e.defaults = std::move(defaults);
			e.factory = std::move(factory);
			return;
		}
	}
	entries_.push_back({ type, std::move(defaults), std::move(factory) });
}

FeedbackActionPtr FeedbackActionRegistry::Create(const std::string& type, const nlohmann::json& params) const
{
	for (const Entry& e : entries_) {
		if (e.type != type) continue;

		try {
			return e.factory(params);
		}
		catch (const nlohmann::json::exception& ex) {
			std::cerr << "[Feedback] " << type << " のparamsが不正です: " << ex.what() << std::endl;
			return nullptr;
		}
	}
	return nullptr;
}

const nlohmann::ordered_json* FeedbackActionRegistry::FindDefaultParams(const std::string& type) const
{
	for (const Entry& e : entries_) {
		if (e.type == type) return &e.defaults;
	}
	return nullptr;
}

std::vector<std::string> FeedbackActionRegistry::GetTypeNames() const
{
	std::vector<std::string> names;
	for (const Entry& e : entries_) names.push_back(e.type);
	return names;
}
