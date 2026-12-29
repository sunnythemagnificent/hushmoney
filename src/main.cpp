// Hush Money - pay off the witness before they tell the guards, in Skyrim Special Edition.
// Copyright (C) 2026 evodube. GPL-3.0 (LICENSE.txt).
#include "Config.h"
#include "Menu.h"
#include "Fines.h"
#include "Hush.h"
#include "Justice.h"

namespace
{
	void SetupLog()
	{
		auto path = SKSE::log::log_directory();
		if (!path) {
			return;
		}
		*path /= "Sneakthief.log";
		// each launch starts a fresh log: keep the last one, so a crash or a restart doesn't lose it
		std::error_code ignored;
		auto            previous = *path;
		previous.replace_filename("Sneakthief.previous.log");
		std::filesystem::copy_file(*path, previous, std::filesystem::copy_options::overwrite_existing, ignored);
		auto sink = std::make_shared<spdlog::sinks::basic_file_sink_mt>(path->string(), true);
		auto log = std::make_shared<spdlog::logger>("global log", std::move(sink));
		log->set_level(spdlog::level::info);
		log->flush_on(spdlog::level::info);
		spdlog::set_default_logger(std::move(log));
		spdlog::set_pattern("[%H:%M:%S.%e] [%l] %v");
	}

	void OnMessage(SKSE::MessagingInterface::Message* a_msg)
	{
		switch (a_msg->type) {
		case SKSE::MessagingInterface::kPostLoad:
			Menu::Register();
			break;
		case SKSE::MessagingInterface::kDataLoaded:
			Hush::OnDataLoaded();
			break;
		case SKSE::MessagingInterface::kPostLoadGame:
		case SKSE::MessagingInterface::kNewGame:
			Hush::OnGameLoaded();
			break;
		default:
			break;
		}
	}
}

SKSEPluginLoad(const SKSE::LoadInterface* a_skse)
{
	SKSE::Init(a_skse);
	SetupLog();
	spdlog::info("Sneakthief {} loaded, game {}", SKSE::PluginDeclaration::GetSingleton()->GetVersion().string("."sv),
		REL::Module::get().version().string("."sv));
	Config::Load();
	Hush::Install();
	SKSE::GetPapyrusInterface()->Register(Fines::Register);
	SKSE::GetPapyrusInterface()->Register(Justice::Register);
	if (!SKSE::GetMessagingInterface()->RegisterListener(OnMessage)) {
		spdlog::error("Could not register with the SKSE messaging interface");
		return false;
	}
	return true;
}
