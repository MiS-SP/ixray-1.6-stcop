#include "stdafx.h"

#include "discord.h"

XRCORE_API DiscordShared g_Discord;

DiscordShared::DiscordShared()
{
#ifdef IXR_ENABLE_DISCORD
	Activity = {};
#endif
}

DiscordShared::~DiscordShared()
{
#ifdef IXR_ENABLE_DISCORD
	xr_delete(Core);
#endif
}

// Called when the game starts or when spawned
void DiscordShared::Init() noexcept 
{
#ifdef IXR_ENABLE_DISCORD
	constexpr discord::ClientId ApplicationId = 1586702796118425682;
	constexpr char ApplicationName[] = "SGM 2.2.1 REVIVE";
	discord::Core::Create(ApplicationId, DiscordCreateFlags_NoRequireDiscord, &Core);

	if (Core == nullptr)
		return;

	Core->SetLogHook
	(
		discord::LogLevel::Error,
		[](discord::LogLevel MsgLvl, char const* msg)
		{
			const char* Mark = nullptr;

			switch (MsgLvl)
			{
				case discord::LogLevel::Info: Mark = "(Info)"; break;
				case discord::LogLevel::Warn: Mark = "(Warning)"; break;
				case discord::LogLevel::Error: Mark = "(Error)"; break;
				case discord::LogLevel::Debug: Mark = "(Dbg)"; break;
			}

			Msg("! [Discord] %s: %s", Mark, msg);
		}
	);

	Activity.SetName(ApplicationName);
	Activity.GetAssets().SetLargeImage("https://cdn.discordapp.com/app-icons/1586702796118425682/dfa0cc337b03c03d386867f116683c3c.png?size=512");
	Activity.GetAssets().SetLargeText(ApplicationName);
	Activity.SetInstance(true);
	Activity.SetType(discord::ActivityType::Playing);

	xr_time_t start_time = xr_chrono_to_time_t(std::chrono::system_clock::now());
	Activity.GetTimestamps().SetStart(start_time);
#endif
}

// Called every frame
void DiscordShared::Update() noexcept 
{
#ifdef IXR_ENABLE_DISCORD
	if (Core == nullptr)
		return;

	if (NeedSync.load(std::memory_order_relaxed))
	{
		SyncActivity();
	}

	Core->RunCallbacks();
#endif
}

bool DiscordShared::IsActive() const noexcept
{
#ifdef IXR_ENABLE_DISCORD
	return Core != nullptr;
#else
	return false;
#endif
}

void DiscordShared::SetStatus(const xr_string& Details, const xr_string& State) noexcept
{
	xrCriticalSectionGuard Guard(StatusLock);
	if (Status == Details && Phase == State)
	{
		return;
	}

	Status = Details;
	Phase = State;
	NeedSync.store(true, std::memory_order_relaxed);
}

void DiscordShared::SetPhase(const xr_string& State) noexcept
{
	xrCriticalSectionGuard Guard(StatusLock);
	if (Phase != State)
	{
		Phase = State;
		NeedSync.store(true, std::memory_order_relaxed);
	}
}

void DiscordShared::SyncActivity() noexcept 
{
	[[maybe_unused]] static bool isCorrect = true;
#ifdef IXR_ENABLE_DISCORD

	// The game thread publishes both lines together for the pre-render worker.
	{
		xrCriticalSectionGuard Guard(StatusLock);
		Activity.SetDetails(Platform::ANSI_TO_UTF8(Status).c_str());
		Activity.SetState(Platform::ANSI_TO_UTF8(Phase).c_str());
		NeedSync.store(false, std::memory_order_relaxed);
	}

	Core->ActivityManager().UpdateActivity
	(
		Activity, 
		[](discord::Result result) 
		{
			if (isCorrect && result != discord::Result::Ok)
			{
				Msg("! [ERROR] Discord API: Invalid request");
				isCorrect = false;
			}
		}
	);
#endif
}
